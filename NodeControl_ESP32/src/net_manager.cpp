#include "net_manager.h"
#include "config.h"
#include "runtime_config.h"
#include "stm32_bridge.h"
#include "espnow_link.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <PubSubClient.h>
#include <time.h>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>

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

#define MQTT_RETRY_INTERVAL_MS          3000UL
#define MQTT_MAX_FAIL_BEFORE_WIFI_RESET 20
#define WIFI_ATTEMPT_WINDOW_MS          10000UL
#define ESPNOW_RX_QUEUE_LEN             16U
#define ESPNOW_RX_MSG_SIZE              256U
#define RELAY_ECHO_CACHE_SIZE           6U
#define RELAY_ECHO_WINDOW_MS            5000UL

struct RelayEchoEntry_t {
    uint32_t hash;
    uint32_t ts_ms;
    bool     valid;
};

static WiFiClient        s_espClient;
static PubSubClient      s_mqtt(s_espClient);
static SemaphoreHandle_t s_mqttMutex        = NULL;
static QueueHandle_t     s_espNowRxQueue    = NULL;
static int               s_mqttFailCount    = 0;
static uint32_t          s_lastMqttRetryMs  = 0;

static bool              s_wifiWasConnected = false;
static bool              s_wifiConnecting   = false;
static uint32_t          s_wifiStateMs      = 0;

static RelayEchoEntry_t  s_relayEchoCache[RELAY_ECHO_CACHE_SIZE];
static size_t            s_relayEchoCursor  = 0;

static std::vector<ActiveVpdNode_t> s_vpdCluster;
static std::vector<ActiveVmcNode_t> s_vmcCluster;

static uint32_t ComputeQuickHash(const char *str) {
    uint32_t hash = 2166136261UL;
    if (!str) return hash;
    while (*str) {
        hash ^= (uint8_t)(*str++);
        hash *= 16777619UL;
    }
    return hash;
}

static void RecordRelayedTelemetry(const char *msg) {
    s_relayEchoCache[s_relayEchoCursor].hash  = ComputeQuickHash(msg);
    s_relayEchoCache[s_relayEchoCursor].ts_ms = millis();
    s_relayEchoCache[s_relayEchoCursor].valid = true;
    s_relayEchoCursor = (s_relayEchoCursor + 1U) % RELAY_ECHO_CACHE_SIZE;
}

static bool IsRelayedEcho(const char *msg) {
    uint32_t h     = ComputeQuickHash(msg);
    uint32_t nowMs = millis();
    for (size_t i = 0; i < RELAY_ECHO_CACHE_SIZE; i++) {
        if (s_relayEchoCache[i].valid &&
            s_relayEchoCache[i].hash == h &&
            (nowMs - s_relayEchoCache[i].ts_ms) < RELAY_ECHO_WINDOW_MS) {
            return true;
        }
    }
    return false;
}

static void EvictStaleClusterNodes(uint32_t nowMs) {
    for (size_t i = 0; i < s_vpdCluster.size(); ) {
        if ((nowMs - s_vpdCluster[i].last_seen_ms) > NODE_CLUSTER_TIMEOUT_MS) {
            Serial.printf("[CLUSTER] VPD '%s' timeout, dihapus\n", s_vpdCluster[i].node_id);
            s_vpdCluster.erase(s_vpdCluster.begin() + i);
        } else {
            i++;
        }
    }

    for (size_t i = 0; i < s_vmcCluster.size(); ) {
        if ((nowMs - s_vmcCluster[i].last_seen_ms) > NODE_CLUSTER_TIMEOUT_MS) {
            Serial.printf("[CLUSTER] VMC '%s' timeout, dihapus\n", s_vmcCluster[i].node_id);
            s_vmcCluster.erase(s_vmcCluster.begin() + i);
        } else {
            i++;
        }
    }
}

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
        Serial.printf("[CLUSTER] VPD baru: '%s' (#%u)\n", nodeId, (unsigned int)entry.display_idx);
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
        Serial.printf("[CLUSTER] VMC baru: '%s' (#%u)\n", nodeId, (unsigned int)entry.display_idx);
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

static void RelaySensorPayloadToMqtt(const char *msg, uint16_t fallbackIdx) {
    if (!NetManager_IsConnected() || !msg) return;

    int sensorNum = (fallbackIdx > 0U) ? (int)fallbackIdx : 1;
    const char *pNum = strstr(msg, "\"num\":");
    if (pNum != NULL) {
        int parsedNum = 0;
        if (sscanf(pNum + 6, "%d", &parsedNum) == 1 && parsedNum > 0) {
            sensorNum = parsedNum;
        }
    }

    char relayTopic[96];
    snprintf(relayTopic, sizeof(relayTopic), "gh/%s/node/%d/telemetry",
             g_RuntimeCfg.gh_id, sensorNum);

    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        RecordRelayedTelemetry(msg);
        bool ok = s_mqtt.publish(relayTopic, msg);
        xSemaphoreGive(s_mqttMutex);

        if (ok) {
            Serial.printf("[MQTT RELAY] -> %s\n", relayTopic);
        } else {
            Serial.printf("[MQTT RELAY] Gagal -> %s\n", relayTopic);
        }
    }
}

static bool ProcessSensorTelemetry(const char *msg, bool fromEspNow) {
    if (!msg) return false;

    const char *pSoil = strstr(msg, "\"soil_moisture\":");
    if (pSoil != NULL) {
        char senderNode[32] = {0};
        uint16_t explicitIdx = 0;
        if (!RuntimeConfig_AcceptSensorPacket(msg, true, senderNode, sizeof(senderNode), &explicitIdx)) {
            Serial.printf("[CLUSTER] Paket VMC '%s' diabaikan (target_ctrl tidak cocok)\n", senderNode);
            return true;
        }

        if (fromEspNow) {
            RelaySensorPayloadToMqtt(msg, explicitIdx);
        }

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
                return true;
            }
        }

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
            Serial.printf("[%s->STM32] VMC #%u ('%s') Avg: %.1f%%\n",
                          fromEspNow ? "ESP-NOW" : "MQTT",
                          (unsigned int)assignedIdx, senderNode, cAvg);
        } else {
            Serial.println("[UART TX] Gagal teruskan VMC ke STM32");
        }
        return true;
    }

    const char *pVpd = strstr(msg, "\"vpd\":");
    if (pVpd != NULL && strstr(msg, "\"type\":\"telemetry\"") != NULL) {
        char senderNode[32] = {0};
        uint16_t explicitIdx = 0;
        if (!RuntimeConfig_AcceptSensorPacket(msg, false, senderNode, sizeof(senderNode), &explicitIdx)) {
            Serial.printf("[CLUSTER] Paket VPD '%s' diabaikan (target_ctrl tidak cocok)\n", senderNode);
            return true;
        }

        if (fromEspNow) {
            RelaySensorPayloadToMqtt(msg, explicitIdx);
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
            Serial.printf("[%s->STM32] VPD #%u ('%s') VPD: %.2f kPa\n",
                          fromEspNow ? "ESP-NOW" : "MQTT",
                          (unsigned int)assignedIdx, senderNode, cVpd);
        } else {
            Serial.println("[UART TX] Gagal teruskan VPD ke STM32");
        }
        return true;
    }

    if (strstr(msg, "\"type\":\"heartbeat\"") != NULL) {
        bool isVmc = (strstr(msg, "\"vmc_slot\":") != NULL) ||
                     (strlen(g_RuntimeCfg.vmc_prefix) > 0 && strstr(msg, g_RuntimeCfg.vmc_prefix) != NULL);
        char senderNode[32] = {0};
        uint16_t explicitIdx = 0;
        if (!RuntimeConfig_AcceptSensorPacket(msg, isVmc, senderNode, sizeof(senderNode), &explicitIdx)) {
            Serial.printf("[CLUSTER] Heartbeat '%s' diabaikan (target_ctrl tidak cocok)\n", senderNode);
            return true;
        }

        if (fromEspNow) {
            RelaySensorPayloadToMqtt(msg, explicitIdx);
        }

        uint32_t nowMs = millis();
        EvictStaleClusterNodes(nowMs);
        if (isVmc) {
            for (size_t i = 0; i < s_vmcCluster.size(); i++) {
                if (strcmp(s_vmcCluster[i].node_id, senderNode) == 0) {
                    s_vmcCluster[i].last_seen_ms = nowMs;
                    break;
                }
            }
        } else {
            for (size_t i = 0; i < s_vpdCluster.size(); i++) {
                if (strcmp(s_vpdCluster[i].node_id, senderNode) == 0) {
                    s_vpdCluster[i].last_seen_ms = nowMs;
                    break;
                }
            }
        }

        int sensorOk = 1;
        const char *pOk = strstr(msg, "\"sensor_ok\":");
        if (pOk != NULL) {
            sscanf(pOk + 12, "%d", &sensorOk);
        }
        Serial.printf("[CLUSTER] Heartbeat %s '%s' (sensor_ok=%d)\n",
                      isVmc ? "VMC" : "VPD", senderNode, sensorOk);
        return true;
    }

    return false;
}

static void onEspNowFallbackRecv(const char *jsonPayload, const uint8_t *srcMac) {
    (void)srcMac;
    if (!jsonPayload || !s_espNowRxQueue) return;

    char item[ESPNOW_RX_MSG_SIZE];
    strncpy(item, jsonPayload, sizeof(item) - 1U);
    item[sizeof(item) - 1U] = '\0';
    xQueueSend(s_espNowRxQueue, item, 0);
}

static void onMqttCallback(char *topic, byte *payload, unsigned int length) {
    if (strcmp(topic, g_RuntimeCfg.topic_pub_telemetry) == 0) {
        return;
    }

    char msg[MQTT_BUFFER_SIZE];
    size_t copyLen = (length < (sizeof(msg) - 1)) ? length : (sizeof(msg) - 1);
    memcpy(msg, payload, copyLen);
    msg[copyLen] = '\0';

    const char *cfgMarker = strstr(topic, "/config/");
    if (cfgMarker != NULL) {
        const char *targetNodeId = cfgMarker + strlen("/config/");
        if (strcmp(targetNodeId, g_RuntimeCfg.node_id) == 0) {
            Serial.printf("\n[MQTT CFG] (%s) -> %s\n", topic, msg);
            RuntimeConfig_ProcessJSON(msg, true);
        } else if (*targetNodeId != '\0') {
            char fwdCmd[ESPNOW_MAX_PAYLOAD_LEN + 1U];
            if (strstr(msg, "\"target_node\"") != NULL) {
                snprintf(fwdCmd, sizeof(fwdCmd), "%s", msg);
            } else {
                snprintf(fwdCmd, sizeof(fwdCmd), "{\"target_node\":\"%s\",%s",
                         targetNodeId, (msg[0] == '{') ? (msg + 1) : msg);
            }
            if (EspNowLink_SendRaw(fwdCmd)) {
                Serial.printf("[ESP-NOW CFG FWD] -> '%s': %s\n", targetNodeId, fwdCmd);
            }
        }
        return;
    }

    /* Cegah loop dari pantulan topik telemetry milik node sensor yang baru di-relay */
    if (IsRelayedEcho(msg)) {
        return;
    }

    Serial.printf("\n[MQTT SUB] (%s) -> %s\n", topic, msg);

    if (ProcessSensorTelemetry(msg, false)) {
        return;
    }

    if (STM32Bridge_SendLine(msg)) {
        Serial.println("[UART TX] Command diteruskan ke STM32");
    } else {
        Serial.println("[UART TX] Sibuk, command gagal diteruskan");
    }
}

void NetManager_Init(void) {
    s_mqttMutex     = xSemaphoreCreateMutex();
    s_espNowRxQueue = xQueueCreate(ESPNOW_RX_QUEUE_LEN, ESPNOW_RX_MSG_SIZE);
    memset(s_relayEchoCache, 0, sizeof(s_relayEchoCache));

    pinMode(LED_STATUS_PIN, OUTPUT);
    digitalWrite(LED_STATUS_PIN, HIGH);

    WiFi.mode(WIFI_STA);
    WiFi.setTxPower(WIFI_TX_POWER_LEVEL);
    WiFi.setAutoReconnect(false);
    WiFi.setSleep(false);
    WiFi.persistent(false);

    #if WIFI_FORCE_11B_LONGRANGE
    esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B);
    #else
    esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
    #endif

    esp_wifi_set_channel(ESPNOW_DEFAULT_CHANNEL, WIFI_SECOND_CHAN_NONE);
    EspNowLink_Init(onEspNowFallbackRecv);

    s_espClient.setTimeout(3);
    s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);
    s_mqtt.setBufferSize(MQTT_BUFFER_SIZE);
    s_mqtt.setKeepAlive(MQTT_KEEPALIVE_SEC);
    s_mqtt.setSocketTimeout(3);
    s_mqtt.setCallback(onMqttCallback);
}

bool NetManager_IsConnected(void) {
    return (WiFi.status() == WL_CONNECTED) && s_mqtt.connected();
}

static void ParkRadioDefaultChannel(void) {
    WiFi.disconnect(false);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(ESPNOW_DEFAULT_CHANNEL, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(false);
}

void NetManager_Step(void) {
    if (s_espNowRxQueue != NULL) {
        char rxMsg[ESPNOW_RX_MSG_SIZE];
        uint8_t processed = 0U;
        while (processed < 3U && xQueueReceive(s_espNowRxQueue, rxMsg, 0) == pdTRUE) {
            Serial.printf("\n[ESP-NOW RX] %s\n", rxMsg);
            ProcessSensorTelemetry(rxMsg, true);
            processed++;
        }
    }

    uint32_t nowMs = millis();

    if (WiFi.status() != WL_CONNECTED) {
        if (s_wifiWasConnected) {
            Serial.printf("\n[WIFI] Terputus, parkir radio di Ch %u\n", (unsigned int)ESPNOW_DEFAULT_CHANNEL);
            s_wifiWasConnected = false;
            s_wifiConnecting   = false;
            s_wifiStateMs      = nowMs;
            s_espClient.stop();
            ParkRadioDefaultChannel();
            return;
        }

        if (s_wifiConnecting) {
            digitalWrite(LED_STATUS_PIN, ((nowMs / 150) % 2 == 0) ? LOW : HIGH);
            if ((nowMs - s_wifiStateMs) >= WIFI_ATTEMPT_WINDOW_MS) {
                s_wifiConnecting = false;
                s_wifiStateMs    = nowMs;
                ParkRadioDefaultChannel();
                digitalWrite(LED_STATUS_PIN, HIGH);
            }
            return;
        }

        if (s_wifiStateMs == 0 || (nowMs - s_wifiStateMs) >= WIFI_RETRY_COOLDOWN_MS) {
            Serial.printf("\n[WIFI] Menghubungkan ke '%s'...\n", g_RuntimeCfg.wifi_ssid);
            s_espClient.stop();
            WiFi.setTxPower(WIFI_TX_POWER_LEVEL);

            #if USE_BSSID_LOCK
            WiFi.begin(g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.wifi_pass, 0, ROUTER_BSSID);
            #else
            WiFi.begin(g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.wifi_pass);
            #endif

            WiFi.setSleep(false);
            esp_wifi_set_ps(WIFI_PS_NONE);

            s_wifiConnecting = true;
            s_wifiStateMs    = nowMs;
        }
        return;
    }

    if (!s_wifiWasConnected) {
        s_wifiWasConnected = true;
        s_wifiConnecting   = false;
        s_wifiStateMs      = 0;
        s_mqttFailCount    = 0;
        s_lastMqttRetryMs  = 0;

        /* Matikan modem sleep dan re-init ESP-NOW setelah STA berasosiasi ke router */
        WiFi.setSleep(false);
        esp_wifi_set_ps(WIFI_PS_NONE);
        EspNowLink_Init(onEspNowFallbackRecv);

        Serial.print("\n[WIFI] Terhubung! IP: ");
        Serial.print(WiFi.localIP());
        Serial.printf(" (Ch %u)\n", (unsigned int)EspNowLink_GetChannel());

        configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER_1, NTP_SERVER_2);
    }

    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (!s_mqtt.connected()) {
            if (s_lastMqttRetryMs == 0 || (nowMs - s_lastMqttRetryMs) >= MQTT_RETRY_INTERVAL_MS) {
                s_lastMqttRetryMs = nowMs;

                s_mqtt.disconnect();
                s_espClient.stop();
                s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);

                if (s_mqtt.connect(g_RuntimeCfg.node_id)) {
                    char topicCfgAll[80];
                    snprintf(topicCfgAll, sizeof(topicCfgAll), "gh/%s/config/+", g_RuntimeCfg.gh_id);

                    Serial.println("[MQTT] Terhubung");
                    s_mqtt.subscribe(g_RuntimeCfg.topic_sub_sensor_all);
                    s_mqtt.subscribe(g_RuntimeCfg.topic_sub_command);
                    s_mqtt.subscribe(topicCfgAll);
                    s_mqttFailCount = 0;
                } else {
                    s_mqttFailCount++;
                    Serial.printf("[MQTT] Gagal rc=%d (%d)\n", s_mqtt.state(), s_mqttFailCount);
                    if (s_mqttFailCount >= MQTT_MAX_FAIL_BEFORE_WIFI_RESET) {
                        s_espClient.stop();
                        WiFi.disconnect(false);
                        s_mqttFailCount = 0;
                    }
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
        Serial.println("[MQTT PUB] Skip: Broker belum terhubung");
        return;
    }

    const char *targetTopic = NULL;
    char paramsTopic[96];

    if (strstr(jsonLine, "\"type\":\"params\"") != NULL ||
        strstr(jsonLine, "\"type\":\"params_error\"") != NULL ||
        strstr(jsonLine, "\"type\":\"cal_result\"") != NULL ||
        strstr(jsonLine, "\"type\":\"dose_test\"") != NULL) {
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
        return;
    }

    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        bool ok = s_mqtt.publish(targetTopic, jsonLine);
        xSemaphoreGive(s_mqttMutex);

        if (ok) {
            Serial.printf("[MQTT PUB] -> %s\n", targetTopic);
        } else {
            Serial.printf("[MQTT PUB] Gagal kirim ke %s\n", targetTopic);
        }
    }
}

void NetManager_SyncTimeToSTM32(void) {
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }

    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 500)) {
        char payloadTime[80];
        snprintf(payloadTime, sizeof(payloadTime),
                 "{\"cmd\":\"sync_rtc\",\"h\":%d,\"m\":%d,\"s\":%d}",
                 timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
        if (STM32Bridge_SendLine(payloadTime)) {
            Serial.printf("[NTP SYNC] Waktu WIB -> %02d:%02d:%02d dikirim ke STM32\n",
                          timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
        }
    } else {
        Serial.println("[NTP SYNC] Menunggu respon server NTP...");
    }
}
