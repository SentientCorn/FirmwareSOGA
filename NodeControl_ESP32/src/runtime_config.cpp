#include "runtime_config.h"
#include "config.h"
#include "stm32_bridge.h"
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

SogaControlConfig_t g_RuntimeCfg;
static Preferences s_prefs;
static char s_serialBuf[384];
static size_t s_serialIdx = 0;

static bool ExtractJsonString(const char *json, const char *key, char *outBuf, size_t maxLen) {
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *start = strstr(json, pattern);
    if (!start) return false;
    start += strlen(pattern);
    while (*start == ' ' || *start == '\t') start++;
    if (*start != ':') return false;
    start++;
    while (*start == ' ' || *start == '\t') start++;
    if (*start != '\"') return false;
    start++;

    const char *end = strchr(start, '\"');
    if (!end) return false;

    size_t len = (size_t)(end - start);
    if (len >= maxLen) len = maxLen - 1;
    memcpy(outBuf, start, len);
    outBuf[len] = '\0';
    return true;
}

static bool ExtractJsonInt(const char *json, const char *key, int *outVal) {
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *start = strstr(json, pattern);
    if (!start) return false;
    start += strlen(pattern);
    while (*start == ' ' || *start == '\t') start++;
    if (*start != ':') return false;
    start++;
    while (*start == ' ' || *start == '\t') start++;
    return (sscanf(start, "%d", outVal) == 1);
}

/* Mengekstrak angka di ujung node_id, misal "Soga_VMC_12" -> 12 */
static uint16_t ExtractTrailingNumber(const char *str) {
    if (!str) return 0;
    size_t len = strlen(str);
    if (len == 0) return 0;

    size_t i = len;
    while (i > 0 && isdigit((unsigned char)str[i - 1])) {
        i--;
    }
    if (i == len) return 0;
    int val = atoi(str + i);
    return (val > 0) ? (uint16_t)val : 0;
}

void RuntimeConfig_RebuildTopics(void) {
    snprintf(g_RuntimeCfg.topic_sub_sensor_all, sizeof(g_RuntimeCfg.topic_sub_sensor_all),
             "gh/%s/node/+/telemetry", g_RuntimeCfg.gh_id);

    snprintf(g_RuntimeCfg.topic_sub_command, sizeof(g_RuntimeCfg.topic_sub_command),
             "gh/%s/command/water/%u", g_RuntimeCfg.gh_id, (unsigned int)g_RuntimeCfg.node_num);

    snprintf(g_RuntimeCfg.topic_sub_config, sizeof(g_RuntimeCfg.topic_sub_config),
             "gh/%s/config/%s", g_RuntimeCfg.gh_id, g_RuntimeCfg.node_id);

    snprintf(g_RuntimeCfg.topic_pub_ack, sizeof(g_RuntimeCfg.topic_pub_ack),
             "gh/%s/command/water/%u/ack", g_RuntimeCfg.gh_id, (unsigned int)g_RuntimeCfg.node_num);

    snprintf(g_RuntimeCfg.topic_pub_telemetry, sizeof(g_RuntimeCfg.topic_pub_telemetry),
             "gh/%s/node/%u/telemetry", g_RuntimeCfg.gh_id, (unsigned int)g_RuntimeCfg.node_num);
}

static void LoadDefaultsToStruct(void) {
    strncpy(g_RuntimeCfg.node_id,    DEFAULT_NODE_ID,    sizeof(g_RuntimeCfg.node_id) - 1);
    strncpy(g_RuntimeCfg.gh_id,      DEFAULT_GH_ID,      sizeof(g_RuntimeCfg.gh_id) - 1);
    g_RuntimeCfg.node_num  = DEFAULT_NODE_NUM;
    strncpy(g_RuntimeCfg.wifi_ssid,  DEFAULT_WIFI_SSID,  sizeof(g_RuntimeCfg.wifi_ssid) - 1);
    strncpy(g_RuntimeCfg.wifi_pass,  DEFAULT_WIFI_PASS,  sizeof(g_RuntimeCfg.wifi_pass) - 1);
    strncpy(g_RuntimeCfg.mqtt_host,  DEFAULT_MQTT_HOST,  sizeof(g_RuntimeCfg.mqtt_host) - 1);
    g_RuntimeCfg.mqtt_port = DEFAULT_MQTT_PORT;

    strncpy(g_RuntimeCfg.vpd_prefix, DEFAULT_VPD_PREFIX, sizeof(g_RuntimeCfg.vpd_prefix) - 1);
    strncpy(g_RuntimeCfg.vmc_prefix, DEFAULT_VMC_PREFIX, sizeof(g_RuntimeCfg.vmc_prefix) - 1);

    RuntimeConfig_RebuildTopics();
}

void RuntimeConfig_Init(void) {
    LoadDefaultsToStruct();

    if (s_prefs.begin("soga_ctrl", true)) {
        if (s_prefs.isKey("node_id"))
            s_prefs.getString("node_id", g_RuntimeCfg.node_id, sizeof(g_RuntimeCfg.node_id));
        if (s_prefs.isKey("gh_id"))
            s_prefs.getString("gh_id", g_RuntimeCfg.gh_id, sizeof(g_RuntimeCfg.gh_id));
        g_RuntimeCfg.node_num = s_prefs.getUShort("node_num", DEFAULT_NODE_NUM);

        if (s_prefs.isKey("ssid"))
            s_prefs.getString("ssid", g_RuntimeCfg.wifi_ssid, sizeof(g_RuntimeCfg.wifi_ssid));
        if (s_prefs.isKey("pass"))
            s_prefs.getString("pass", g_RuntimeCfg.wifi_pass, sizeof(g_RuntimeCfg.wifi_pass));
        if (s_prefs.isKey("mqtt_host"))
            s_prefs.getString("mqtt_host", g_RuntimeCfg.mqtt_host, sizeof(g_RuntimeCfg.mqtt_host));
        g_RuntimeCfg.mqtt_port = s_prefs.getUShort("mqtt_port", DEFAULT_MQTT_PORT);

        if (s_prefs.isKey("vpd_pfx"))
            s_prefs.getString("vpd_pfx", g_RuntimeCfg.vpd_prefix, sizeof(g_RuntimeCfg.vpd_prefix));
        if (s_prefs.isKey("vmc_pfx"))
            s_prefs.getString("vmc_pfx", g_RuntimeCfg.vmc_prefix, sizeof(g_RuntimeCfg.vmc_prefix));

        s_prefs.end();
    }

    RuntimeConfig_RebuildTopics();
    RuntimeConfig_Print();
}

void RuntimeConfig_Save(void) {
    if (s_prefs.begin("soga_ctrl", false)) {
        s_prefs.putString("node_id",   g_RuntimeCfg.node_id);
        s_prefs.putString("gh_id",     g_RuntimeCfg.gh_id);
        s_prefs.putUShort("node_num",  g_RuntimeCfg.node_num);
        s_prefs.putString("ssid",      g_RuntimeCfg.wifi_ssid);
        s_prefs.putString("pass",      g_RuntimeCfg.wifi_pass);
        s_prefs.putString("mqtt_host", g_RuntimeCfg.mqtt_host);
        s_prefs.putUShort("mqtt_port", g_RuntimeCfg.mqtt_port);
        s_prefs.putString("vpd_pfx",   g_RuntimeCfg.vpd_prefix);
        s_prefs.putString("vmc_pfx",   g_RuntimeCfg.vmc_prefix);
        s_prefs.end();
    }
    RuntimeConfig_RebuildTopics();
}

void RuntimeConfig_ResetDefault(void) {
    if (s_prefs.begin("soga_ctrl", false)) {
        s_prefs.clear();
        s_prefs.end();
    }
    LoadDefaultsToStruct();
}

void RuntimeConfig_Print(void) {
    Serial.println("\n-------------- [NVS CONFIG: NODE CONTROL] --------------");
    Serial.printf("{\"type\":\"config_dump\",\"node_id\":\"%s\",\"gh_id\":\"%s\","
                  "\"node_num\":%u,\"ssid\":\"%s\",\"mqtt_host\":\"%s\",\"mqtt_port\":%u,"
                  "\"vpd_prefix\":\"%s\",\"vmc_prefix\":\"%s\","
                  "\"topic_pub\":\"%s\",\"topic_cmd\":\"%s\"}\n",
                  g_RuntimeCfg.node_id, g_RuntimeCfg.gh_id,
                  (unsigned int)g_RuntimeCfg.node_num,
                  g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.mqtt_host,
                  (unsigned int)g_RuntimeCfg.mqtt_port,
                  g_RuntimeCfg.vpd_prefix, g_RuntimeCfg.vmc_prefix,
                  g_RuntimeCfg.topic_pub_telemetry,
                  g_RuntimeCfg.topic_sub_command);
    Serial.println("--------------------------------------------------------");
}

bool RuntimeConfig_AcceptSensorPacket(const char *jsonPayload, bool isVmc,
                                      char *outNodeId, size_t maxNodeLen,
                                      uint16_t *outExplicitIdx) {
    if (!jsonPayload) return false;

    if (!ExtractJsonString(jsonPayload, "node", outNodeId, maxNodeLen)) {
        strncpy(outNodeId, isVmc ? "Soga_VMC_1" : "Soga_VPD_1", maxNodeLen - 1);
        outNodeId[maxNodeLen - 1] = '\0';
    }

    int slotVal = 0;
    if (isVmc && ExtractJsonInt(jsonPayload, "vmc_slot", &slotVal) && slotVal >= 1) {
        *outExplicitIdx = (uint16_t)slotVal;
    } else if (!isVmc && ExtractJsonInt(jsonPayload, "vpd_slot", &slotVal) && slotVal >= 1) {
        *outExplicitIdx = (uint16_t)slotVal;
    } else {
        *outExplicitIdx = ExtractTrailingNumber(outNodeId);
    }

    // 1. Jika paket menyertakan "target_ctrl", cocokkan dengan node_id milik NodeControl ini (atau "*")
    char targetCtrl[32] = {0};
    if (ExtractJsonString(jsonPayload, "target_ctrl", targetCtrl, sizeof(targetCtrl))) {
        if (strcmp(targetCtrl, "*") == 0 || strcmp(targetCtrl, g_RuntimeCfg.node_id) == 0) {
            return true;
        }
        return false;
    }

    // 2. Fallback: Cek kecocokan prefix nama node (mendukung 1..N node tanpa batas)
    const char *pfx = isVmc ? g_RuntimeCfg.vmc_prefix : g_RuntimeCfg.vpd_prefix;
    if (strcmp(pfx, "*") == 0 || strlen(pfx) == 0) {
        return true;
    }
    return (strncmp(outNodeId, pfx, strlen(pfx)) == 0);
}

bool RuntimeConfig_ProcessJSON(const char *jsonLine, bool allowRestart) {
    if (!jsonLine) return false;

    char cmd[24] = {0};
    if (!ExtractJsonString(jsonLine, "cmd", cmd, sizeof(cmd))) {
        return false;
    }

    if (strcmp(cmd, "get_config") == 0) {
        RuntimeConfig_Print();
        return true;
    }

    if (strcmp(cmd, "reset_config") == 0) {
        Serial.println("[CONFIG] Reset ke pengaturan pabrik (default)...");
        RuntimeConfig_ResetDefault();
        RuntimeConfig_Print();
        if (allowRestart) {
            delay(500);
            ESP.restart();
        }
        return true;
    }

    if (strcmp(cmd, "start_portal") == 0) {
        RuntimeConfig_RunCaptivePortal(180000UL);
        return true;
    }

    if (strcmp(cmd, "set_config") == 0) {
        int tmp = 0;
        ExtractJsonString(jsonLine, "node_id",    g_RuntimeCfg.node_id,    sizeof(g_RuntimeCfg.node_id));
        ExtractJsonString(jsonLine, "gh_id",      g_RuntimeCfg.gh_id,      sizeof(g_RuntimeCfg.gh_id));
        ExtractJsonString(jsonLine, "ssid",       g_RuntimeCfg.wifi_ssid,  sizeof(g_RuntimeCfg.wifi_ssid));
        ExtractJsonString(jsonLine, "pass",       g_RuntimeCfg.wifi_pass,  sizeof(g_RuntimeCfg.wifi_pass));
        ExtractJsonString(jsonLine, "mqtt_host",  g_RuntimeCfg.mqtt_host,  sizeof(g_RuntimeCfg.mqtt_host));
        ExtractJsonString(jsonLine, "vpd_prefix", g_RuntimeCfg.vpd_prefix, sizeof(g_RuntimeCfg.vpd_prefix));
        ExtractJsonString(jsonLine, "vmc_prefix", g_RuntimeCfg.vmc_prefix, sizeof(g_RuntimeCfg.vmc_prefix));

        if (ExtractJsonInt(jsonLine, "node_num", &tmp) && tmp > 0) {
            g_RuntimeCfg.node_num = (uint16_t)tmp;
        }
        if (ExtractJsonInt(jsonLine, "mqtt_port", &tmp) && tmp > 0 && tmp <= 65535) {
            g_RuntimeCfg.mqtt_port = (uint16_t)tmp;
        }

        RuntimeConfig_Save();
        Serial.println("[CONFIG] Konfigurasi NodeControl tersimpan di NVS!");
        RuntimeConfig_Print();

        if (allowRestart) {
            Serial.println("[CONFIG] Rebooting NodeControl dalam 1 detik...");
            delay(1000);
            ESP.restart();
        }
        return true;
    }

    return false;
}

void RuntimeConfig_PollSerial(void) {
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r') continue;

        if (c == '\n') {
            s_serialBuf[s_serialIdx] = '\0';
            s_serialIdx = 0;
            if (s_serialBuf[0] == '{') {
                if (!RuntimeConfig_ProcessJSON(s_serialBuf, true)) {
                    STM32Bridge_SendLine(s_serialBuf);
                    Serial.printf("[SERIAL->STM32] Perintah diteruskan ke STM32: %s\n", s_serialBuf);
                }
            }
        } else {
            if (s_serialIdx < (sizeof(s_serialBuf) - 1)) {
                s_serialBuf[s_serialIdx++] = c;
            } else {
                s_serialIdx = 0;
            }
        }
    }
}

void RuntimeConfig_RunCaptivePortal(uint32_t timeoutMs) {
    WebServer server(80);
    bool savedAndExit = false;

    char apName[48];
    snprintf(apName, sizeof(apName), "SOGA-CFG-%s", g_RuntimeCfg.node_id);

    WiFi.disconnect(true);
    WiFi.mode(WIFI_AP);
    WiFi.softAP(apName);

    Serial.println("\n=======================================================");
    Serial.printf("[PORTAL] AP Konfigurasi Aktif: %s\n", apName);
    Serial.printf("[PORTAL] Buka browser ke     : http://%s/\n", WiFi.softAPIP().toString().c_str());
    Serial.println("=======================================================");

    server.on("/", HTTP_GET, [&server]() {
        String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                      "<title>SOGA NodeControl Config</title>"
                      "<style>body{font-family:sans-serif;background:#0f172a;color:#f8fafc;padding:16px}"
                      ".card{max-width:440px;margin:auto;background:#1e293b;padding:20px;border-radius:10px}"
                      "input{width:100%;padding:8px;margin:5px 0 12px;border-radius:5px;border:1px solid #475569;background:#0f172a;color:#fff;box-sizing:border-box}"
                      "button{width:100%;padding:10px;background:#3b82f6;color:#fff;border:none;border-radius:6px;font-weight:bold;cursor:pointer}</style></head>"
                      "<body><div class='card'><h2>SOGA NodeControl (Unbounded Cluster)</h2>"
                      "<form method='POST' action='/save'>"
                      "<label>NodeControl ID (Target Pairing)</label><input name='node_id' value='" + String(g_RuntimeCfg.node_id) + "'>"
                      "<label>Greenhouse ID</label><input name='gh_id' value='" + String(g_RuntimeCfg.gh_id) + "'>"
                      "<label>Nomor Node Control</label><input type='number' name='node_num' value='" + String(g_RuntimeCfg.node_num) + "'>"
                      "<label>Prefix Auto-Discovery VPD (atau *)</label><input name='vpd_pfx' value='" + String(g_RuntimeCfg.vpd_prefix) + "'>"
                      "<label>Prefix Auto-Discovery VMC (atau *)</label><input name='vmc_pfx' value='" + String(g_RuntimeCfg.vmc_prefix) + "'>"
                      "<label>WiFi SSID</label><input name='ssid' value='" + String(g_RuntimeCfg.wifi_ssid) + "'>"
                      "<label>WiFi Password</label><input type='password' name='pass' value='" + String(g_RuntimeCfg.wifi_pass) + "'>"
                      "<label>MQTT Broker IP / Host</label><input name='mqtt_host' value='" + String(g_RuntimeCfg.mqtt_host) + "'>"
                      "<label>MQTT Port</label><input type='number' name='mqtt_port' value='" + String(g_RuntimeCfg.mqtt_port) + "'>"
                      "<button type='submit'>Simpan ke NVS & Reboot</button></form></div></body></html>";
        server.send(200, "text/html", html);
    });

    server.on("/save", HTTP_POST, [&server, &savedAndExit]() {
        if (server.hasArg("node_id") && server.arg("node_id").length() > 0)
            strncpy(g_RuntimeCfg.node_id, server.arg("node_id").c_str(), sizeof(g_RuntimeCfg.node_id) - 1);
        if (server.hasArg("gh_id") && server.arg("gh_id").length() > 0)
            strncpy(g_RuntimeCfg.gh_id, server.arg("gh_id").c_str(), sizeof(g_RuntimeCfg.gh_id) - 1);
        if (server.hasArg("node_num"))
            g_RuntimeCfg.node_num = (uint16_t)server.arg("node_num").toInt();
        if (server.hasArg("vpd_pfx") && server.arg("vpd_pfx").length() > 0)
            strncpy(g_RuntimeCfg.vpd_prefix, server.arg("vpd_pfx").c_str(), sizeof(g_RuntimeCfg.vpd_prefix) - 1);
        if (server.hasArg("vmc_pfx") && server.arg("vmc_pfx").length() > 0)
            strncpy(g_RuntimeCfg.vmc_prefix, server.arg("vmc_pfx").c_str(), sizeof(g_RuntimeCfg.vmc_prefix) - 1);
        if (server.hasArg("ssid") && server.arg("ssid").length() > 0)
            strncpy(g_RuntimeCfg.wifi_ssid, server.arg("ssid").c_str(), sizeof(g_RuntimeCfg.wifi_ssid) - 1);
        if (server.hasArg("pass"))
            strncpy(g_RuntimeCfg.wifi_pass, server.arg("pass").c_str(), sizeof(g_RuntimeCfg.wifi_pass) - 1);
        if (server.hasArg("mqtt_host") && server.arg("mqtt_host").length() > 0)
            strncpy(g_RuntimeCfg.mqtt_host, server.arg("mqtt_host").c_str(), sizeof(g_RuntimeCfg.mqtt_host) - 1);
        if (server.hasArg("mqtt_port"))
            g_RuntimeCfg.mqtt_port = (uint16_t)server.arg("mqtt_port").toInt();

        RuntimeConfig_Save();
        server.send(200, "text/html", "<html><body style='background:#0f172a;color:#3b82f6;font-family:sans-serif;text-align:center;padding:40px'><h2>Konfigurasi Tersimpan!</h2><p>NodeControl sedang me-reboot...</p></body></html>");
        savedAndExit = true;
    });

    server.begin();
    uint32_t startMs = millis();
    while ((millis() - startMs) < timeoutMs && !savedAndExit) {
        server.handleClient();
        RuntimeConfig_PollSerial();
        delay(10);
    }
    server.stop();

    if (savedAndExit) {
        delay(800);
        ESP.restart();
    } else {
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);
    }
}
