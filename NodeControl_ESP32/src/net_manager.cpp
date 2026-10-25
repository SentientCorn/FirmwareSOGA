#include "net_manager.h"
#include "config.h"
#include "runtime_config.h"
#include "stm32_bridge.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <time.h>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

struct ActiveVpdNode_t {
    char     node_id[32];
    uint16_t display_idx;
    float    vpd;
    float    temp;
    float    rh;
    uint32_t last_seen_ms;
};

struct ActiveVmcNode_t {
    char     node_id[32];
    uint16_t display_idx;
    float    vmc_avg;
    uint32_t last_seen_ms;
};

static WiFiClient        s_espClient;
static PubSubClient      s_mqtt(s_espClient);
static SemaphoreHandle_t s_mqttMutex = NULL;
static int               s_mqttFailCount = 0;
static int               s_wifiFailRound = 0;

/* Dynamic Cluster Registries di Heap ESP32-C3 (mampu menampung 1..N node tanpa batas) */
static std::vector<ActiveVpdNode_t> s_vpdCluster;
static std::vector<ActiveVmcNode_t> s_vmcCluster;

/* Membuang node yang sudah tidak melapor > NODE_CLUSTER_TIMEOUT_MS (30 detik) */
static void EvictStaleClusterNodes(uint32_t nowMs) {
    for (size_t i = 0; i < s_vpdCluster.size(); ) {
        if ((nowMs - s_vpdCluster[i].last_seen_ms) > NODE_CLUSTER_TIMEOUT_MS) {
            Serial.printf("[CLUSTER] Node VPD '%s' timeout (>30s), dikeluarkan dari agregasi.\n",
                          s_vpdCluster[i].node_id);
            s_vpdCluster.erase(s_vpdCluster.begin() + i);
        } else {
            i++;
        }
    }

    for (size_t i = 0; i < s_vmcCluster.size(); ) {
        if ((nowMs - s_vmcCluster[i].last_seen_ms) > NODE_CLUSTER_TIMEOUT_MS) {
            Serial.printf("[CLUSTER] Node VMC '%s' timeout (>30s), dikeluarkan dari agregasi.\n",
                          s_vmcCluster[i].node_id);
            s_vmcCluster.erase(s_vmcCluster.begin() + i);
        } else {
            i++;
        }
    }
}

/* Update/Tambah Node VPD ke Dynamic Registry & hitung rata-rata klaster */
static void UpdateVpdCluster(const char *nodeId, uint16_t explicitIdx,
                             float vpd, float temp, float rh,
                             float *outAvgVpd, float *outAvgTemp, float *outAvgRh,
                             uint16_t *outOnlineCnt, uint16_t *outAssignedIdx) {
    uint32_t nowMs = millis();
    EvictStaleClusterNodes(nowMs);

    int found = -1;
    for (size_t i = 0; i < s_vpdCluster.size(); i++) {
        if (strcmp(s_vpdCluster[i].node_id, nodeId) == 0) {
            found = (int)i;
            break;
        }
    }

    if (found >= 0) {
        s_vpdCluster[found].vpd          = vpd;
        s_vpdCluster[found].temp         = temp;
        s_vpdCluster[found].rh           = rh;
        s_vpdCluster[found].last_seen_ms = nowMs;
        if (explicitIdx > 0) s_vpdCluster[found].display_idx = explicitIdx;
        *outAssignedIdx = s_vpdCluster[found].display_idx;
    } else {
        ActiveVpdNode_t entry = {0};
        strncpy(entry.node_id, nodeId, sizeof(entry.node_id) - 1);
        entry.display_idx  = (explicitIdx > 0) ? explicitIdx : (uint16_t)(s_vpdCluster.size() + 1U);
        entry.vpd          = vpd;
        entry.temp         = temp;
        entry.rh           = rh;
        entry.last_seen_ms = nowMs;
        s_vpdCluster.push_back(entry);
        *outAssignedIdx = entry.display_idx;
        Serial.printf("[CLUSTER] Auto-Discovered Node VPD baru: '%s' (Idx #%u, Total Online: %u)\n",
                      nodeId, (unsigned int)entry.display_idx, (unsigned int)s_vpdCluster.size());
    }

    float sumVpd = 0.0f, sumTemp = 0.0f, sumRh = 0.0f;
    for (size_t i = 0; i < s_vpdCluster.size(); i++) {
        sumVpd  += s_vpdCluster[i].vpd;
        sumTemp += s_vpdCluster[i].temp;
        sumRh   += s_vpdCluster[i].rh;
    }

    size_t cnt    = s_vpdCluster.size();
    *outOnlineCnt = (uint16_t)cnt;
    *outAvgVpd    = (cnt > 0) ? (sumVpd  / (float)cnt) : vpd;
    *outAvgTemp   = (cnt > 0) ? (sumTemp / (float)cnt) : temp;
    *outAvgRh     = (cnt > 0) ? (sumRh   / (float)cnt) : rh;
}

/* Update/Tambah Node VMC ke Dynamic Registry & hitung rata-rata/minimum klaster */
static void UpdateVmcCluster(const char *nodeId, uint16_t explicitIdx, float nodeAvg,
                             float *outClusterAvg, float *outClusterMin,
                             uint16_t *outOnlineCnt, uint16_t *outAssignedIdx) {
    uint32_t nowMs = millis();
    EvictStaleClusterNodes(nowMs);

    int found = -1;
    for (size_t i = 0; i < s_vmcCluster.size(); i++) {
        if (strcmp(s_vmcCluster[i].node_id, nodeId) == 0) {
            found = (int)i;
            break;
        }
    }

    if (found >= 0) {
        s_vmcCluster[found].vmc_avg      = nodeAvg;
        s_vmcCluster[found].last_seen_ms = nowMs;
        if (explicitIdx > 0) s_vmcCluster[found].display_idx = explicitIdx;
        *outAssignedIdx = s_vmcCluster[found].display_idx;
    } else {
        ActiveVmcNode_t entry = {0};
        strncpy(entry.node_id, nodeId, sizeof(entry.node_id) - 1);
        entry.display_idx  = (explicitIdx > 0) ? explicitIdx : (uint16_t)(s_vmcCluster.size() + 1U);
        entry.vmc_avg      = nodeAvg;
        entry.last_seen_ms = nowMs;
        s_vmcCluster.push_back(entry);
        *outAssignedIdx = entry.display_idx;
        Serial.printf("[CLUSTER] Auto-Discovered Node VMC baru: '%s' (Idx #%u, Total Online: %u)\n",
                      nodeId, (unsigned int)entry.display_idx, (unsigned int)s_vmcCluster.size());
    }

    float sumAvg = 0.0f;
    float minVal = 100.0f;
    for (size_t i = 0; i < s_vmcCluster.size(); i++) {
        float v = s_vmcCluster[i].vmc_avg;
        sumAvg += v;
        if (v < minVal) minVal = v;
    }

    size_t cnt     = s_vmcCluster.size();
    *outOnlineCnt  = (uint16_t)cnt;
    *outClusterAvg = (cnt > 0) ? (sumAvg / (float)cnt) : nodeAvg;
    *outClusterMin = (cnt > 0) ? minVal : nodeAvg;
}

/* Callback saat ada pesan masuk dari Broker MQTT */
static void onMqttCallback(char *topic, byte *payload, unsigned int length) {
    if (strcmp(topic, g_RuntimeCfg.topic_pub_telemetry) == 0) {
        return;
    }

    char msg[MQTT_BUFFER_SIZE];
    size_t copyLen = (length < (sizeof(msg) - 1)) ? length : (sizeof(msg) - 1);
    memcpy(msg, payload, copyLen);
    msg[copyLen] = '\0';

    // 1. Cek apakah pesan masuk pada topik konfigurasi jarak jauh (MQTT Config)
    if (strcmp(topic, g_RuntimeCfg.topic_sub_config) == 0) {
        Serial.printf("\n[MQTT CFG] (%s) -> %s\n", topic, msg);
        RuntimeConfig_ProcessJSON(msg, true);
        return;
    }

    Serial.printf("\n[MQTT SUB] (%s) -> %s\n", topic, msg);

    // 2. Paket Telemetri VMC ("soil_moisture") -> Dynamic Cluster Registry (1..N Node)
    const char *pSoil = strstr(msg, "\"soil_moisture\":");
    if (pSoil != NULL) {
        char senderNode[32] = {0};
        uint16_t explicitIdx = 0;
        if (!RuntimeConfig_AcceptSensorPacket(msg, true, senderNode, sizeof(senderNode), &explicitIdx)) {
            Serial.printf("[CLUSTER] Paket VMC '%s' diabaikan (target_ctrl berbeda).\n", senderNode);
            return;
        }

        /* Jika seluruh probe pada Node VMC tersebut dinonaktifkan (active_cnt == 0), keluarkan dari agregasi */
        const char *pActCnt = strstr(msg, "\"active_cnt\":");
        if (pActCnt != NULL) {
            int actCnt = -1;
            const char *pVal = strchr(pActCnt, ':');
            if (pVal && sscanf(pVal + 1, "%d", &actCnt) == 1 && actCnt == 0) {
                for (size_t i = 0; i < s_vmcCluster.size(); i++) {
                    if (strcmp(s_vmcCluster[i].node_id, senderNode) == 0) {
                        s_vmcCluster.erase(s_vmcCluster.begin() + i);
                        break;
                    }
                }
                Serial.printf("[CLUSTER] Node VMC '%s' memiliki 0 probe aktif, di-skip dari rata-rata.\n", senderNode);
                return;
            }
        }

        /* Utamakan field "vmc_avg" (yang sudah dihitung murni dari slot probe aktif oleh NodeVMC) */
        float nodeAvg = 0.0f;
        bool  gotAvg  = false;
        const char *pVmcAvg = strstr(msg, "\"vmc_avg\":");
        if (pVmcAvg != NULL) {
            const char *pVal = strchr(pVmcAvg, ':');
            if (pVal && sscanf(pVal + 1, "%f", &nodeAvg) == 1) {
                gotAvg = true;
            }
        }

        if (!gotAvg) {
            const char *pArr = strchr(pSoil, '[');
            float v[5] = {0};
            int cnt = pArr ? sscanf(pArr + 1, "%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4]) : 0;

            int act[5] = {1, 1, 1, 1, 1};
            const char *pActArr = strstr(msg, "\"active_probes\":");
            if (pActArr != NULL) {
                const char *pBr = strchr(pActArr, '[');
                if (pBr) {
                    sscanf(pBr + 1, "%d,%d,%d,%d,%d", &act[0], &act[1], &act[2], &act[3], &act[4]);
                }
            }

            float sum = 0.0f;
            int validCnt = 0;
            for (int i = 0; i < cnt && i < 5; i++) {
                if (act[i] != 0) {
                    sum += v[i];
                    validCnt++;
                }
            }
            nodeAvg = (validCnt > 0) ? (sum / (float)validCnt) : 0.0f;
        }

        float cAvg = 0.0f, cMin = 0.0f;
        uint16_t onlineCnt = 0, assignedIdx = 1;
        UpdateVmcCluster(senderNode, explicitIdx, nodeAvg, &cAvg, &cMin, &onlineCnt, &assignedIdx);

        char forwardedMsg[MQTT_BUFFER_SIZE];
        snprintf(forwardedMsg, sizeof(forwardedMsg),
                 "{\"c_vmc_avg\":%.1f,\"c_vmc_min\":%.1f,\"c_vmc_cnt\":%u,\"c_idx\":%u,%s",
                 cAvg, cMin, (unsigned int)onlineCnt, (unsigned int)assignedIdx,
                 (msg[0] == '{') ? (msg + 1) : msg);

        if (STM32Bridge_SendLine(forwardedMsg)) {
            Serial.printf("[FORWARDER] VMC #%u ('%s') -> Cluster Avg: %.1f%% (%u Node Online)\n",
                          (unsigned int)assignedIdx, senderNode, cAvg, (unsigned int)onlineCnt);
        }
        return;
    }

    // 3. Paket Telemetri VPD ("vpd") -> Dynamic Cluster Registry (1..M Node)
    const char *pVpd = strstr(msg, "\"vpd\":");
    if (pVpd != NULL && strstr(msg, "\"type\":\"telemetry\"") != NULL) {
        char senderNode[32] = {0};
        uint16_t explicitIdx = 0;
        if (!RuntimeConfig_AcceptSensorPacket(msg, false, senderNode, sizeof(senderNode), &explicitIdx)) {
            Serial.printf("[CLUSTER] Paket VPD '%s' diabaikan (target_ctrl berbeda).\n", senderNode);
            return;
        }

        float vpd = 1.0f, temp = 28.0f, rh = 70.0f;
        sscanf(pVpd, "\"vpd\":%f", &vpd);
        const char *pTemp = strstr(msg, "\"temp\":");
        const char *pHum  = strstr(msg, "\"humidity\":");
        if (pTemp) sscanf(pTemp, "\"temp\":%f", &temp);
        if (pHum)  sscanf(pHum,  "\"humidity\":%f", &rh);

        float cVpd = 0.0f, cTemp = 0.0f, cRh = 0.0f;
        uint16_t onlineCnt = 0, assignedIdx = 1;
        UpdateVpdCluster(senderNode, explicitIdx, vpd, temp, rh,
                         &cVpd, &cTemp, &cRh, &onlineCnt, &assignedIdx);

        char forwardedMsg[MQTT_BUFFER_SIZE];
        snprintf(forwardedMsg, sizeof(forwardedMsg),
                 "{\"c_vpd\":%.2f,\"c_temp\":%.1f,\"c_rh\":%.1f,\"c_vpd_cnt\":%u,\"c_idx\":%u,%s",
                 cVpd, cTemp, cRh, (unsigned int)onlineCnt, (unsigned int)assignedIdx,
                 (msg[0] == '{') ? (msg + 1) : msg);

        if (STM32Bridge_SendLine(forwardedMsg)) {
            Serial.printf("[FORWARDER] VPD #%u ('%s') -> Cluster VPD: %.2f kPa (%u Node Online)\n",
                          (unsigned int)assignedIdx, senderNode, cVpd, (unsigned int)onlineCnt);
        }
        return;
    }

    // 4. Teruskan paket Command ke STM32
    if (STM32Bridge_SendLine(msg)) {
        Serial.println("[FORWARDER] Command sukses diteruskan ke STM32!");
    } else {
        Serial.println("[FORWARDER] Gagal kirim ke STM32 (UART Sibuk)!");
    }
}

void NetManager_Init(void) {
    s_mqttMutex = xSemaphoreCreateMutex();

    pinMode(LED_STATUS_PIN, OUTPUT);
    digitalWrite(LED_STATUS_PIN, HIGH); // Mati (Active LOW)

    WiFi.mode(WIFI_STA);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    WiFi.setAutoReconnect(true);

    configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER_1, NTP_SERVER_2);

    s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);
    s_mqtt.setBufferSize(MQTT_BUFFER_SIZE);
    s_mqtt.setKeepAlive(MQTT_KEEPALIVE_SEC);
    s_mqtt.setCallback(onMqttCallback);
}

bool NetManager_IsConnected(void) {
    return (WiFi.status() == WL_CONNECTED) && s_mqtt.connected();
}

void NetManager_Step(void) {
    /* 1. CEK KONEKSI WIFI */
    if (WiFi.status() != WL_CONNECTED) {
        Serial.printf("\n[NETWORK] Menghubungkan ke WiFi '%s'...\n", g_RuntimeCfg.wifi_ssid);
        WiFi.disconnect(true);
        vTaskDelay(pdMS_TO_TICKS(500));

        #if USE_BSSID_LOCK
        WiFi.begin(g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.wifi_pass, 0, ROUTER_BSSID);
        #else
        WiFi.begin(g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.wifi_pass);
        #endif

        int retry = 0;
        while (WiFi.status() != WL_CONNECTED && retry < 15) {
            digitalWrite(LED_STATUS_PIN, LOW);
            RuntimeConfig_PollSerial();
            vTaskDelay(pdMS_TO_TICKS(200));
            digitalWrite(LED_STATUS_PIN, HIGH);
            RuntimeConfig_PollSerial();
            vTaskDelay(pdMS_TO_TICKS(500));
            retry++;
        }

        if (WiFi.status() == WL_CONNECTED) {
            Serial.print("\n[NETWORK] WiFi Terhubung! IP: ");
            Serial.println(WiFi.localIP());
            s_mqttFailCount = 0;
            s_wifiFailRound = 0;
        } else {
            s_wifiFailRound++;
            if (s_wifiFailRound >= 3) {
                Serial.println("[NETWORK] Gagal WiFi 3x! Membuka Captive Portal selama 3 menit...");
                RuntimeConfig_RunCaptivePortal(180000UL);
                s_wifiFailRound = 0;
            }
        }
        return;
    }

    /* 2. CEK KONEKSI BROKER MQTT */
    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (!s_mqtt.connected()) {
            Serial.printf("[MQTT] Menghubungkan ke Broker %s:%u sebagai '%s'...\n",
                          g_RuntimeCfg.mqtt_host, (unsigned int)g_RuntimeCfg.mqtt_port, g_RuntimeCfg.node_id);
            s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);

            if (s_mqtt.connect(g_RuntimeCfg.node_id)) {
                Serial.println("[MQTT] Terhubung! Subscribe topik...");
                s_mqtt.subscribe(g_RuntimeCfg.topic_sub_sensor_all);
                s_mqtt.subscribe(g_RuntimeCfg.topic_sub_command);
                s_mqtt.subscribe(g_RuntimeCfg.topic_sub_config);
                s_mqttFailCount = 0;
            } else {
                s_mqttFailCount++;
                Serial.printf("[MQTT] Gagal konek (rc=%d), percobaan ke-%d\n",
                              s_mqtt.state(), s_mqttFailCount);
                if (s_mqttFailCount >= 3) {
                    WiFi.disconnect();
                    s_mqttFailCount = 0;
                }
            }
        } else {
            s_mqtt.loop();
            digitalWrite(LED_STATUS_PIN, ((millis() / 1000) % 2 == 0) ? LOW : HIGH);
        }
        xSemaphoreGive(s_mqttMutex);
    }
}

void NetManager_RouteUpstreamJSON(const char *jsonLine) {
    if (!NetManager_IsConnected()) {
        Serial.println("[MQTT PUB] Gagal lapor, Broker sedang putus!");
        return;
    }

    const char *targetTopic = NULL;
    char paramsTopic[96];

    /* Balasan API parameter/kalibrasi STM32 -> gh/<gh_id>/params/<node_id> */
    if (strstr(jsonLine, "\"type\":\"params\"") != NULL ||
        strstr(jsonLine, "\"type\":\"params_error\"") != NULL ||
        strstr(jsonLine, "\"type\":\"cal_result\"") != NULL) {
        snprintf(paramsTopic, sizeof(paramsTopic), "gh/%s/params/%s",
                 g_RuntimeCfg.gh_id, g_RuntimeCfg.node_id);
        targetTopic = paramsTopic;
    }
    else if (strstr(jsonLine, "\"type\":\"ack\"") != NULL ||
        strstr(jsonLine, "\"siram_selesai\"") != NULL) {
        targetTopic = g_RuntimeCfg.topic_pub_ack;
    }
    else if (strstr(jsonLine, "\"type\":\"control_state\"") != NULL ||
             strstr(jsonLine, "\"type\":\"heartbeat\"") != NULL ||
             strstr(jsonLine, "\"uptime\"") != NULL) {
        targetTopic = g_RuntimeCfg.topic_pub_telemetry;
    }

    if (targetTopic == NULL) {
        Serial.printf("[WARNING] JSON tidak dikenali, di-drop: %s\n", jsonLine);
        return;
    }

    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        bool ok = s_mqtt.publish(targetTopic, jsonLine);
        xSemaphoreGive(s_mqttMutex);

        if (ok) {
            Serial.printf("[MQTT PUB] Terkirim ke (%s)\n", targetTopic);
        } else {
            Serial.println("[MQTT PUB] ERROR: Gagal publish (cek ukuran buffer)!");
        }
    }
}

void NetManager_SyncTimeToSTM32(void) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[NTP SYNC] Skip: WiFi belum terhubung.");
        return;
    }

    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 2000)) {
        char payloadTime[80];
        snprintf(payloadTime, sizeof(payloadTime),
                 "{\"cmd\":\"sync_rtc\",\"h\":%d,\"m\":%d,\"s\":%d}",
                 timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);

        STM32Bridge_SendLine(payloadTime);

        Serial.println("\n==================================================");
        Serial.printf("[NTP SYNC] Waktu WIB -> %02d:%02d:%02d\n",
                      timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
        Serial.printf("[NTP SYNC] Disuntikkan ke STM32: %s\n", payloadTime);
        Serial.println("==================================================");
    } else {
        Serial.println("[NTP SYNC] Warning: Gagal mengambil waktu dari server NTP.");
    }
}