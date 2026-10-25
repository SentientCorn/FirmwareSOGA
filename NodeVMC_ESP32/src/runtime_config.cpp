#include "runtime_config.h"
#include "config.h"
#include "stm8_parser.h"
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <string.h>
#include <stdio.h>

SogaVmcConfig_t g_RuntimeCfg;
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
    if (strncmp(start, "true", 4) == 0) {
        *outVal = 1;
        return true;
    }
    if (strncmp(start, "false", 5) == 0) {
        *outVal = 0;
        return true;
    }
    return (sscanf(start, "%d", outVal) == 1);
}

/* Mengekstrak array 5 status probe: "active_probes":[1,1,1,0,0] menjadi bitmask 5-bit */
static bool ExtractProbeArrayMask(const char *json, const char *key, uint8_t *outMask) {
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return false;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '[') return false;
    p++;

    int b[5] = {0, 0, 0, 0, 0};
    int cnt = sscanf(p, "%d , %d , %d , %d , %d", &b[0], &b[1], &b[2], &b[3], &b[4]);
    if (cnt <= 0) return false;

    uint8_t mask = 0U;
    for (int i = 0; i < cnt && i < 5; i++) {
        if (b[i] != 0) {
            mask |= (uint8_t)(1U << i);
        }
    }
    *outMask = mask;
    return true;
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
    g_RuntimeCfg.node_num    = DEFAULT_NODE_NUM;
    g_RuntimeCfg.vmc_slot    = DEFAULT_VMC_SLOT;
    strncpy(g_RuntimeCfg.target_ctrl, DEFAULT_TARGET_CTRL, sizeof(g_RuntimeCfg.target_ctrl) - 1);
    g_RuntimeCfg.probe_mask  = DEFAULT_PROBE_MASK;
    g_RuntimeCfg.auto_cutout = DEFAULT_AUTO_CUTOUT;
    for (int i = 0; i < 5; i++) { g_RuntimeCfg.cal_dry[i] = DEFAULT_ADC_DRY; g_RuntimeCfg.cal_wet[i] = DEFAULT_ADC_WET; }
    strncpy(g_RuntimeCfg.wifi_ssid,   DEFAULT_WIFI_SSID,   sizeof(g_RuntimeCfg.wifi_ssid) - 1);
    strncpy(g_RuntimeCfg.wifi_pass,   DEFAULT_WIFI_PASS,   sizeof(g_RuntimeCfg.wifi_pass) - 1);
    strncpy(g_RuntimeCfg.mqtt_host,   DEFAULT_MQTT_HOST,   sizeof(g_RuntimeCfg.mqtt_host) - 1);
    g_RuntimeCfg.mqtt_port   = DEFAULT_MQTT_PORT;
    RuntimeConfig_RebuildTopics();
}

void RuntimeConfig_Init(void) {
    LoadDefaultsToStruct();

    if (s_prefs.begin("soga_vmc", true)) {
        if (s_prefs.isKey("node_id")) {
            s_prefs.getString("node_id", g_RuntimeCfg.node_id, sizeof(g_RuntimeCfg.node_id));
        }
        if (s_prefs.isKey("gh_id")) {
            s_prefs.getString("gh_id", g_RuntimeCfg.gh_id, sizeof(g_RuntimeCfg.gh_id));
        }
        g_RuntimeCfg.node_num = s_prefs.getUShort("node_num", DEFAULT_NODE_NUM);
        g_RuntimeCfg.vmc_slot = s_prefs.getUShort("vmc_slot", DEFAULT_VMC_SLOT);
        if (g_RuntimeCfg.vmc_slot < 1) {
            g_RuntimeCfg.vmc_slot = 1;
        }
        if (s_prefs.isKey("target_ctrl")) {
            s_prefs.getString("target_ctrl", g_RuntimeCfg.target_ctrl, sizeof(g_RuntimeCfg.target_ctrl));
        }
        g_RuntimeCfg.probe_mask  = (uint8_t)(s_prefs.getUChar("probe_mask", DEFAULT_PROBE_MASK) & 0x1FU);
        g_RuntimeCfg.auto_cutout = s_prefs.getUChar("auto_cut", DEFAULT_AUTO_CUTOUT) ? 1U : 0U;
        for (int i = 0; i < 5; i++) {
            char k[8];
            snprintf(k, sizeof(k), "dry%d", i + 1); g_RuntimeCfg.cal_dry[i] = s_prefs.getUShort(k, DEFAULT_ADC_DRY);
            snprintf(k, sizeof(k), "wet%d", i + 1); g_RuntimeCfg.cal_wet[i] = s_prefs.getUShort(k, DEFAULT_ADC_WET);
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
    if (s_prefs.begin("soga_vmc", false)) {
        s_prefs.putString("node_id",     g_RuntimeCfg.node_id);
        s_prefs.putString("gh_id",       g_RuntimeCfg.gh_id);
        s_prefs.putUShort("node_num",    g_RuntimeCfg.node_num);
        s_prefs.putUShort("vmc_slot",    g_RuntimeCfg.vmc_slot);
        s_prefs.putString("target_ctrl", g_RuntimeCfg.target_ctrl);
        s_prefs.putUChar("probe_mask",   (uint8_t)(g_RuntimeCfg.probe_mask & 0x1FU));
        s_prefs.putUChar("auto_cut",     g_RuntimeCfg.auto_cutout ? 1U : 0U);
        for (int i = 0; i < 5; i++) {
            char k[8];
            snprintf(k, sizeof(k), "dry%d", i + 1); s_prefs.putUShort(k, g_RuntimeCfg.cal_dry[i]);
            snprintf(k, sizeof(k), "wet%d", i + 1); s_prefs.putUShort(k, g_RuntimeCfg.cal_wet[i]);
        }
        s_prefs.putString("ssid",        g_RuntimeCfg.wifi_ssid);
        s_prefs.putString("pass",        g_RuntimeCfg.wifi_pass);
        s_prefs.putString("mqtt_host",   g_RuntimeCfg.mqtt_host);
        s_prefs.putUShort("mqtt_port",   g_RuntimeCfg.mqtt_port);
        s_prefs.end();
    }
    RuntimeConfig_RebuildTopics();
}

void RuntimeConfig_ResetDefault(void) {
    if (s_prefs.begin("soga_vmc", false)) {
        s_prefs.clear();
        s_prefs.end();
    }
    LoadDefaultsToStruct();
}

void RuntimeConfig_Print(void) {
    uint8_t m = g_RuntimeCfg.probe_mask;
    Serial.println("\n---------------- [NVS CONFIG: NODE VMC] ----------------");
    Serial.printf("{\"type\":\"config_dump\",\"node_id\":\"%s\",\"gh_id\":\"%s\","
                  "\"node_num\":%u,\"vmc_slot\":%u,\"target_ctrl\":\"%s\","
                  "\"active_probes\":[%u,%u,%u,%u,%u],\"probe_mask\":%u,\"auto_cutout\":%u,"
                  "\"ssid\":\"%s\",\"mqtt_host\":\"%s\",\"mqtt_port\":%u,"
                  "\"topic_pub\":\"%s\",\"topic_cfg\":\"%s\"}\n",
                  g_RuntimeCfg.node_id, g_RuntimeCfg.gh_id,
                  (unsigned int)g_RuntimeCfg.node_num,
                  (unsigned int)g_RuntimeCfg.vmc_slot,
                  g_RuntimeCfg.target_ctrl,
                  (m & 0x01U) ? 1U : 0U,
                  (m & 0x02U) ? 1U : 0U,
                  (m & 0x04U) ? 1U : 0U,
                  (m & 0x08U) ? 1U : 0U,
                  (m & 0x10U) ? 1U : 0U,
                  (unsigned int)(m & 0x1FU),
                  (unsigned int)g_RuntimeCfg.auto_cutout,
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

    /* ===== KALIBRASI SENSOR TANAH (tanpa flash ulang) =====
     *  {"cmd":"get_cal"}
     *  {"cmd":"set_cal","probe":0,"dry":820,"wet":380}      probe 0 = semua, 1..5 = satu probe
     *  {"cmd":"cal_capture","probe":0,"point":"dry"}        ambil nilai ADC saat ini sebagai titik kering
     *  {"cmd":"cal_capture","probe":0,"point":"wet"}        ambil nilai ADC saat ini sebagai titik basah
     *  {"cmd":"reset_cal"}
     */
    if (strcmp(cmd, "get_cal") == 0) {
        Serial.printf("{\"type\":\"cal_dump\",\"node\":\"%s\",\"dry\":[%u,%u,%u,%u,%u],\"wet\":[%u,%u,%u,%u,%u],\"raw\":[",
                      g_RuntimeCfg.node_id,
                      g_RuntimeCfg.cal_dry[0], g_RuntimeCfg.cal_dry[1], g_RuntimeCfg.cal_dry[2],
                      g_RuntimeCfg.cal_dry[3], g_RuntimeCfg.cal_dry[4],
                      g_RuntimeCfg.cal_wet[0], g_RuntimeCfg.cal_wet[1], g_RuntimeCfg.cal_wet[2],
                      g_RuntimeCfg.cal_wet[3], g_RuntimeCfg.cal_wet[4]);
        for (int i = 0; i < 5; i++) {
            uint16_t r = 0;
            STM8Parser_GetLastRaw((uint8_t)i, &r);
            Serial.printf("%u%s", (unsigned int)r, (i < 4) ? "," : "");
        }
        Serial.print("],\"pct\":[");
        for (int i = 0; i < 5; i++) {
            uint16_t r = 0;
            STM8Parser_GetLastRaw((uint8_t)i, &r);
            Serial.printf("%.1f%s", STM8Parser_RawToPercent((uint8_t)i, r), (i < 4) ? "," : "");
        }
        Serial.println("]}");
        return true;
    }

    if (strcmp(cmd, "reset_cal") == 0) {
        for (int i = 0; i < 5; i++) { g_RuntimeCfg.cal_dry[i] = DEFAULT_ADC_DRY; g_RuntimeCfg.cal_wet[i] = DEFAULT_ADC_WET; }
        RuntimeConfig_Save();
        Serial.println("[CAL] Kalibrasi dikembalikan ke default.");
        return true;
    }

    if (strcmp(cmd, "set_cal") == 0 || strcmp(cmd, "cal_capture") == 0) {
        int probe = 0, dry = -1, wet = -1;
        ExtractJsonInt(jsonLine, "probe", &probe);
        if (probe < 0 || probe > 5) {
            Serial.println("[CAL] ERROR: probe harus 0 (semua) atau 1..5");
            return true;
        }
        int first = (probe == 0) ? 0 : probe - 1;
        int last  = (probe == 0) ? 4 : probe - 1;

        if (strcmp(cmd, "cal_capture") == 0) {
            char point[8] = {0};
            if (!ExtractJsonString(jsonLine, "point", point, sizeof(point))) {
                Serial.println("[CAL] ERROR: sertakan \"point\":\"dry\" atau \"wet\"");
                return true;
            }
            for (int i = first; i <= last; i++) {
                uint16_t raw = 0;
                if (!STM8Parser_GetLastRaw((uint8_t)i, &raw)) {
                    Serial.println("[CAL] ERROR: belum ada data ADC dari STM8");
                    return true;
                }
                if (strcmp(point, "dry") == 0)      g_RuntimeCfg.cal_dry[i] = raw;
                else if (strcmp(point, "wet") == 0) g_RuntimeCfg.cal_wet[i] = raw;
            }
        } else {
            bool hasDry = ExtractJsonInt(jsonLine, "dry", &dry);
            bool hasWet = ExtractJsonInt(jsonLine, "wet", &wet);
            if ((hasDry && (dry < 0 || dry > 1023)) || (hasWet && (wet < 0 || wet > 1023))) {
                Serial.println("[CAL] ERROR: nilai ADC harus 0..1023");
                return true;
            }
            for (int i = first; i <= last; i++) {
                if (hasDry) g_RuntimeCfg.cal_dry[i] = (uint16_t)dry;
                if (hasWet) g_RuntimeCfg.cal_wet[i] = (uint16_t)wet;
            }
        }

        for (int i = first; i <= last; i++) {
            int d = (int)g_RuntimeCfg.cal_dry[i] - (int)g_RuntimeCfg.cal_wet[i];
            if (d > -20 && d < 20) {
                Serial.printf("[CAL] PERINGATAN probe %d: selisih dry-wet terlalu kecil (%d)!\n", i + 1, d);
            }
        }
        RuntimeConfig_Save();
        Serial.println("[CAL] Kalibrasi tersimpan di NVS (langsung aktif, tanpa reboot).");
        return RuntimeConfig_ProcessJSON("{\"cmd\":\"get_cal\"}", false);
    }

    if (strcmp(cmd, "start_portal") == 0) {
        RuntimeConfig_RunCaptivePortal(180000UL);
        return true;
    }

    if (strcmp(cmd, "set_config") == 0) {
        int tmp = 0;
        bool needReboot = false;

        if (ExtractJsonString(jsonLine, "node_id", g_RuntimeCfg.node_id, sizeof(g_RuntimeCfg.node_id))) needReboot = true;
        if (ExtractJsonString(jsonLine, "gh_id",   g_RuntimeCfg.gh_id,   sizeof(g_RuntimeCfg.gh_id)))   needReboot = true;
        ExtractJsonString(jsonLine, "target_ctrl", g_RuntimeCfg.target_ctrl, sizeof(g_RuntimeCfg.target_ctrl));
        if (ExtractJsonString(jsonLine, "ssid",      g_RuntimeCfg.wifi_ssid, sizeof(g_RuntimeCfg.wifi_ssid))) needReboot = true;
        if (ExtractJsonString(jsonLine, "pass",      g_RuntimeCfg.wifi_pass, sizeof(g_RuntimeCfg.wifi_pass))) needReboot = true;
        if (ExtractJsonString(jsonLine, "mqtt_host", g_RuntimeCfg.mqtt_host, sizeof(g_RuntimeCfg.mqtt_host))) needReboot = true;

        if (ExtractJsonInt(jsonLine, "node_num", &tmp) && tmp > 0) {
            g_RuntimeCfg.node_num = (uint16_t)tmp;
            needReboot = true;
        }
        if (ExtractJsonInt(jsonLine, "vmc_slot", &tmp) && tmp >= 1) {
            g_RuntimeCfg.vmc_slot = (uint16_t)tmp;
        }
        if (ExtractJsonInt(jsonLine, "mqtt_port", &tmp) && tmp > 0 && tmp <= 65535) {
            g_RuntimeCfg.mqtt_port = (uint16_t)tmp;
            needReboot = true;
        }

        /* Konfigurasi Slot Probe Aktif (Mendukung 3 format: array, string biner, atau bitmask) */
        uint8_t newMask = 0U;
        char probeStr[12] = {0};
        if (ExtractProbeArrayMask(jsonLine, "active_probes", &newMask)) {
            g_RuntimeCfg.probe_mask = (uint8_t)(newMask & 0x1FU);
        } else if (ExtractJsonString(jsonLine, "probes", probeStr, sizeof(probeStr))) {
            uint8_t m = 0U;
            for (int i = 0; i < 5 && probeStr[i] != '\0'; i++) {
                if (probeStr[i] == '1') m |= (uint8_t)(1U << i);
            }
            g_RuntimeCfg.probe_mask = m;
        } else if (ExtractJsonInt(jsonLine, "probe_mask", &tmp) && tmp >= 0 && tmp <= 31) {
            g_RuntimeCfg.probe_mask = (uint8_t)tmp;
        }

        if (ExtractJsonInt(jsonLine, "auto_cutout", &tmp)) {
            g_RuntimeCfg.auto_cutout = (tmp != 0) ? 1U : 0U;
        }

        RuntimeConfig_Save();
        Serial.println("[CONFIG] Konfigurasi baru tersimpan di NVS!");
        RuntimeConfig_Print();

        if (allowRestart && needReboot) {
            Serial.println("[CONFIG] Parameter jaringan/ID berubah, rebooting node dalam 1 detik...");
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
        uint8_t m = g_RuntimeCfg.probe_mask;
        String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                      "<title>SOGA VMC Config</title>"
                      "<style>body{font-family:sans-serif;background:#0f172a;color:#f8fafc;padding:16px}"
                      ".card{max-width:440px;margin:auto;background:#1e293b;padding:20px;border-radius:10px}"
                      "input[type=text],input[type=number],input[type=password]{width:100%;padding:8px;margin:6px 0 14px;border-radius:5px;border:1px solid #475569;background:#0f172a;color:#fff;box-sizing:border-box}"
                      ".probes{display:flex;gap:10px;flex-wrap:wrap;margin:8px 0 14px;background:#0f172a;padding:10px;border-radius:6px;border:1px solid #475569}"
                      ".probes label{display:flex;align-items:center;gap:5px;cursor:pointer}"
                      "button{width:100%;padding:10px;background:#10b981;color:#fff;border:none;border-radius:6px;font-weight:bold;cursor:pointer}</style></head>"
                      "<body><div class='card'><h2>SOGA Node VMC Setup</h2>"
                      "<form method='POST' action='/save'>"
                      "<label>Node ID (Contoh: Soga_VMC_1..N)</label><input type='text' name='node_id' value='" + String(g_RuntimeCfg.node_id) + "'>"
                      "<label>Greenhouse ID</label><input type='text' name='gh_id' value='" + String(g_RuntimeCfg.gh_id) + "'>"
                      "<label>Nomor Node (Topik MQTT)</label><input type='number' name='node_num' value='" + String(g_RuntimeCfg.node_num) + "'>"
                      "<label>Urutan Zona VMC (1..N)</label><input type='number' min='1' name='vmc_slot' value='" + String(g_RuntimeCfg.vmc_slot) + "'>"
                      "<label>Target NodeControl ID (atau * untuk semua)</label><input type='text' name='target_ctrl' value='" + String(g_RuntimeCfg.target_ctrl) + "'>"
                      "<label>Slot Probe Sensor Aktif (1..5)</label><div class='probes'>"
                      "<label><input type='checkbox' name='p1' value='1'" + String((m & 0x01U) ? " checked" : "") + ">Probe 1</label>"
                      "<label><input type='checkbox' name='p2' value='1'" + String((m & 0x02U) ? " checked" : "") + ">Probe 2</label>"
                      "<label><input type='checkbox' name='p3' value='1'" + String((m & 0x04U) ? " checked" : "") + ">Probe 3</label>"
                      "<label><input type='checkbox' name='p4' value='1'" + String((m & 0x08U) ? " checked" : "") + ">Probe 4</label>"
                      "<label><input type='checkbox' name='p5' value='1'" + String((m & 0x10U) ? " checked" : "") + ">Probe 5</label>"
                      "</div>"
                      "<div class='probes'><label><input type='checkbox' name='auto_cut' value='1'" + String(g_RuntimeCfg.auto_cutout ? " checked" : "") + ">Auto-Cutout Sensor Tercabut/Putus</label></div>"
                      "<label>WiFi SSID</label><input type='text' name='ssid' value='" + String(g_RuntimeCfg.wifi_ssid) + "'>"
                      "<label>WiFi Password</label><input type='password' name='pass' value='" + String(g_RuntimeCfg.wifi_pass) + "'>"
                      "<label>MQTT Broker IP / Host</label><input type='text' name='mqtt_host' value='" + String(g_RuntimeCfg.mqtt_host) + "'>"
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
        if (server.hasArg("vmc_slot")) {
            int s = server.arg("vmc_slot").toInt();
            if (s >= 1) g_RuntimeCfg.vmc_slot = (uint16_t)s;
        }
        if (server.hasArg("target_ctrl") && server.arg("target_ctrl").length() > 0)
            strncpy(g_RuntimeCfg.target_ctrl, server.arg("target_ctrl").c_str(), sizeof(g_RuntimeCfg.target_ctrl) - 1);

        uint8_t mask = 0U;
        if (server.hasArg("p1")) mask |= 0x01U;
        if (server.hasArg("p2")) mask |= 0x02U;
        if (server.hasArg("p3")) mask |= 0x04U;
        if (server.hasArg("p4")) mask |= 0x08U;
        if (server.hasArg("p5")) mask |= 0x10U;
        g_RuntimeCfg.probe_mask  = mask;
        g_RuntimeCfg.auto_cutout = server.hasArg("auto_cut") ? 1U : 0U;

        if (server.hasArg("ssid") && server.arg("ssid").length() > 0)
            strncpy(g_RuntimeCfg.wifi_ssid, server.arg("ssid").c_str(), sizeof(g_RuntimeCfg.wifi_ssid) - 1);
        if (server.hasArg("pass"))
            strncpy(g_RuntimeCfg.wifi_pass, server.arg("pass").c_str(), sizeof(g_RuntimeCfg.wifi_pass) - 1);
        if (server.hasArg("mqtt_host") && server.arg("mqtt_host").length() > 0)
            strncpy(g_RuntimeCfg.mqtt_host, server.arg("mqtt_host").c_str(), sizeof(g_RuntimeCfg.mqtt_host) - 1);
        if (server.hasArg("mqtt_port"))
            g_RuntimeCfg.mqtt_port = (uint16_t)server.arg("mqtt_port").toInt();

        RuntimeConfig_Save();
        server.send(200, "text/html", "<html><body style='background:#0f172a;color:#10b981;font-family:sans-serif;text-align:center;padding:40px'><h2>Konfigurasi Tersimpan!</h2><p>Node sedang me-reboot...</p></body></html>");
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

