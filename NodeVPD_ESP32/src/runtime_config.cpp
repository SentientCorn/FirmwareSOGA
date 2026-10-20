#include "runtime_config.h"
#include "config.h"
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <string.h>
#include <stdio.h>

SogaVpdConfig_t g_RuntimeCfg;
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

void RuntimeConfig_RebuildTopics(void) {
    snprintf(g_RuntimeCfg.topic_pub_telemetry, sizeof(g_RuntimeCfg.topic_pub_telemetry),
             "gh/%s/node/%u/telemetry", g_RuntimeCfg.gh_id, (unsigned int)g_RuntimeCfg.node_num);

    snprintf(g_RuntimeCfg.topic_sub_config, sizeof(g_RuntimeCfg.topic_sub_config),
             "gh/%s/config/%s", g_RuntimeCfg.gh_id, g_RuntimeCfg.node_id);
}

static void LoadDefaultsToStruct(void) {
    strncpy(g_RuntimeCfg.node_id,     DEFAULT_NODE_ID,     sizeof(g_RuntimeCfg.node_id) - 1);
    strncpy(g_RuntimeCfg.gh_id,       DEFAULT_GH_ID,       sizeof(g_RuntimeCfg.gh_id) - 1);
    g_RuntimeCfg.node_num  = DEFAULT_NODE_NUM;
    strncpy(g_RuntimeCfg.target_ctrl, DEFAULT_TARGET_CTRL, sizeof(g_RuntimeCfg.target_ctrl) - 1);
    strncpy(g_RuntimeCfg.wifi_ssid,   DEFAULT_WIFI_SSID,   sizeof(g_RuntimeCfg.wifi_ssid) - 1);
    strncpy(g_RuntimeCfg.wifi_pass,   DEFAULT_WIFI_PASS,   sizeof(g_RuntimeCfg.wifi_pass) - 1);
    strncpy(g_RuntimeCfg.mqtt_host,   DEFAULT_MQTT_HOST,   sizeof(g_RuntimeCfg.mqtt_host) - 1);
    g_RuntimeCfg.mqtt_port = DEFAULT_MQTT_PORT;
    RuntimeConfig_RebuildTopics();
}

void RuntimeConfig_Init(void) {
    LoadDefaultsToStruct();

    if (s_prefs.begin("soga_vpd", true)) {
        if (s_prefs.isKey("node_id")) {
            s_prefs.getString("node_id", g_RuntimeCfg.node_id, sizeof(g_RuntimeCfg.node_id));
        }
        if (s_prefs.isKey("gh_id")) {
            s_prefs.getString("gh_id", g_RuntimeCfg.gh_id, sizeof(g_RuntimeCfg.gh_id));
        }
        g_RuntimeCfg.node_num = s_prefs.getUShort("node_num", DEFAULT_NODE_NUM);
        if (s_prefs.isKey("target_ctrl")) {
            s_prefs.getString("target_ctrl", g_RuntimeCfg.target_ctrl, sizeof(g_RuntimeCfg.target_ctrl));
        }
        if (s_prefs.isKey("ssid")) {
            s_prefs.getString("ssid", g_RuntimeCfg.wifi_ssid, sizeof(g_RuntimeCfg.wifi_ssid));
        }
        if (s_prefs.isKey("pass")) {
            s_prefs.getString("pass", g_RuntimeCfg.wifi_pass, sizeof(g_RuntimeCfg.wifi_pass));
        }
        if (s_prefs.isKey("mqtt_host")) {
            s_prefs.getString("mqtt_host", g_RuntimeCfg.mqtt_host, sizeof(g_RuntimeCfg.mqtt_host));
        }
        g_RuntimeCfg.mqtt_port = s_prefs.getUShort("mqtt_port", DEFAULT_MQTT_PORT);
        s_prefs.end();
    }

    RuntimeConfig_RebuildTopics();
    RuntimeConfig_Print();
}

void RuntimeConfig_Save(void) {
    if (s_prefs.begin("soga_vpd", false)) {
        s_prefs.putString("node_id",     g_RuntimeCfg.node_id);
        s_prefs.putString("gh_id",       g_RuntimeCfg.gh_id);
        s_prefs.putUShort("node_num",    g_RuntimeCfg.node_num);
        s_prefs.putString("target_ctrl", g_RuntimeCfg.target_ctrl);
        s_prefs.putString("ssid",        g_RuntimeCfg.wifi_ssid);
        s_prefs.putString("pass",        g_RuntimeCfg.wifi_pass);
        s_prefs.putString("mqtt_host",   g_RuntimeCfg.mqtt_host);
        s_prefs.putUShort("mqtt_port",   g_RuntimeCfg.mqtt_port);
        s_prefs.end();
    }
    RuntimeConfig_RebuildTopics();
}

void RuntimeConfig_ResetDefault(void) {
    if (s_prefs.begin("soga_vpd", false)) {
        s_prefs.clear();
        s_prefs.end();
    }
    LoadDefaultsToStruct();
}

void RuntimeConfig_Print(void) {
    Serial.println("\n---------------- [NVS CONFIG: NODE VPD] ----------------");
    Serial.printf("{\"type\":\"config_dump\",\"node_id\":\"%s\",\"gh_id\":\"%s\","
                  "\"node_num\":%u,\"target_ctrl\":\"%s\",\"ssid\":\"%s\","
                  "\"mqtt_host\":\"%s\",\"mqtt_port\":%u,"
                  "\"topic_pub\":\"%s\",\"topic_cfg\":\"%s\"}\n",
                  g_RuntimeCfg.node_id, g_RuntimeCfg.gh_id,
                  (unsigned int)g_RuntimeCfg.node_num,
                  g_RuntimeCfg.target_ctrl,
                  g_RuntimeCfg.wifi_ssid,
                  g_RuntimeCfg.mqtt_host,
                  (unsigned int)g_RuntimeCfg.mqtt_port,
                  g_RuntimeCfg.topic_pub_telemetry,
                  g_RuntimeCfg.topic_sub_config);
    Serial.println("--------------------------------------------------------");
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
        ExtractJsonString(jsonLine, "node_id",     g_RuntimeCfg.node_id,     sizeof(g_RuntimeCfg.node_id));
        ExtractJsonString(jsonLine, "gh_id",       g_RuntimeCfg.gh_id,       sizeof(g_RuntimeCfg.gh_id));
        ExtractJsonString(jsonLine, "target_ctrl", g_RuntimeCfg.target_ctrl, sizeof(g_RuntimeCfg.target_ctrl));
        ExtractJsonString(jsonLine, "ssid",        g_RuntimeCfg.wifi_ssid,   sizeof(g_RuntimeCfg.wifi_ssid));
        ExtractJsonString(jsonLine, "pass",        g_RuntimeCfg.wifi_pass,   sizeof(g_RuntimeCfg.wifi_pass));
        ExtractJsonString(jsonLine, "mqtt_host",   g_RuntimeCfg.mqtt_host,   sizeof(g_RuntimeCfg.mqtt_host));

        if (ExtractJsonInt(jsonLine, "node_num", &tmp) && tmp > 0) {
            g_RuntimeCfg.node_num = (uint16_t)tmp;
        }
        if (ExtractJsonInt(jsonLine, "mqtt_port", &tmp) && tmp > 0 && tmp <= 65535) {
            g_RuntimeCfg.mqtt_port = (uint16_t)tmp;
        }

        RuntimeConfig_Save();
        Serial.println("[CONFIG] Konfigurasi baru tersimpan di NVS!");
        RuntimeConfig_Print();

        if (allowRestart) {
            Serial.println("[CONFIG] Rebooting node dalam 1 detik...");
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
                RuntimeConfig_ProcessJSON(s_serialBuf, true);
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
                      "<title>SOGA VPD Config</title>"
                      "<style>body{font-family:sans-serif;background:#0f172a;color:#f8fafc;padding:16px}"
                      ".card{max-width:420px;margin:auto;background:#1e293b;padding:20px;border-radius:10px}"
                      "input{width:100%;padding:8px;margin:6px 0 14px;border-radius:5px;border:1px solid #475569;background:#0f172a;color:#fff;box-sizing:border-box}"
                      "button{width:100%;padding:10px;background:#06b6d4;color:#fff;border:none;border-radius:6px;font-weight:bold;cursor:pointer}</style></head>"
                      "<body><div class='card'><h2>SOGA Node VPD Setup</h2>"
                      "<form method='POST' action='/save'>"
                      "<label>Node ID (Contoh: Soga_VPD_1, Soga_VPD_2, dst)</label><input name='node_id' value='" + String(g_RuntimeCfg.node_id) + "'>"
                      "<label>Greenhouse ID</label><input name='gh_id' value='" + String(g_RuntimeCfg.gh_id) + "'>"
                      "<label>Nomor Node (Topik MQTT)</label><input type='number' name='node_num' value='" + String(g_RuntimeCfg.node_num) + "'>"
                      "<label>Target NodeControl ID (atau * untuk semua)</label><input name='target_ctrl' value='" + String(g_RuntimeCfg.target_ctrl) + "'>"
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
        if (server.hasArg("target_ctrl") && server.arg("target_ctrl").length() > 0)
            strncpy(g_RuntimeCfg.target_ctrl, server.arg("target_ctrl").c_str(), sizeof(g_RuntimeCfg.target_ctrl) - 1);
        if (server.hasArg("ssid") && server.arg("ssid").length() > 0)
            strncpy(g_RuntimeCfg.wifi_ssid, server.arg("ssid").c_str(), sizeof(g_RuntimeCfg.wifi_ssid) - 1);
        if (server.hasArg("pass"))
            strncpy(g_RuntimeCfg.wifi_pass, server.arg("pass").c_str(), sizeof(g_RuntimeCfg.wifi_pass) - 1);
        if (server.hasArg("mqtt_host") && server.arg("mqtt_host").length() > 0)
            strncpy(g_RuntimeCfg.mqtt_host, server.arg("mqtt_host").c_str(), sizeof(g_RuntimeCfg.mqtt_host) - 1);
        if (server.hasArg("mqtt_port"))
            g_RuntimeCfg.mqtt_port = (uint16_t)server.arg("mqtt_port").toInt();

        RuntimeConfig_Save();
        server.send(200, "text/html", "<html><body style='background:#0f172a;color:#06b6d4;font-family:sans-serif;text-align:center;padding:40px'><h2>Konfigurasi Tersimpan!</h2><p>Node sedang me-reboot...</p></body></html>");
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
