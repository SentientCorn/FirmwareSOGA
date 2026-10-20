#include "net_mqtt.h"
#include "config.h"
#include "runtime_config.h"
#include "drv_rgb.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

static WiFiClient        s_espClient;
static PubSubClient      s_mqtt(s_espClient);
static SemaphoreHandle_t s_mqttMutex = NULL;
static int               s_failCount = 0;
static int               s_wifiFailRound = 0;

static void onMqttConfigCallback(char *topic, byte *payload, unsigned int length) {
    char msg[320];
    size_t copyLen = (length < (sizeof(msg) - 1)) ? length : (sizeof(msg) - 1);
    memcpy(msg, payload, copyLen);
    msg[copyLen] = '\0';

    Serial.printf("\n[MQTT CFG] (%s) -> %s\n", topic, msg);
    RuntimeConfig_ProcessJSON(msg, true);
}

void NetMqtt_Init(void) {
    s_mqttMutex = xSemaphoreCreateMutex();

    WiFi.mode(WIFI_STA);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    WiFi.setAutoReconnect(true);

    s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);
    s_mqtt.setBufferSize(MQTT_BUFFER_SIZE);
    s_mqtt.setKeepAlive(MQTT_KEEPALIVE_SEC);
    s_mqtt.setCallback(onMqttConfigCallback);
}

bool NetMqtt_IsConnected(void) {
    return (WiFi.status() == WL_CONNECTED) && s_mqtt.connected();
}

void NetMqtt_Step(void) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.printf("\n[WIFI] Menghubungkan ke SSID '%s'...\n", g_RuntimeCfg.wifi_ssid);
        RGB_SetColor(true, true, false); // Kuning: Connecting
        WiFi.disconnect(true);
        vTaskDelay(pdMS_TO_TICKS(500));

        #if USE_BSSID_LOCK
        WiFi.begin(g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.wifi_pass, 0, ROUTER_BSSID);
        #else
        WiFi.begin(g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.wifi_pass);
        #endif

        int retry = 0;
        while (WiFi.status() != WL_CONNECTED && retry < 15) {
            RGB_SetColor(true, true, false);
            RuntimeConfig_PollSerial();
            vTaskDelay(pdMS_TO_TICKS(200));
            RGB_SetColor(false, false, false);
            RuntimeConfig_PollSerial();
            vTaskDelay(pdMS_TO_TICKS(300));
            retry++;
        }

        if (WiFi.status() == WL_CONNECTED) {
            Serial.print("[WIFI] Terhubung! IP: ");
            Serial.println(WiFi.localIP());
            s_failCount     = 0;
            s_wifiFailRound = 0;
        } else {
            s_wifiFailRound++;
            if (s_wifiFailRound >= 3) {
                Serial.println("[WIFI] Gagal 3x berturut-turut! Membuka Captive Portal selama 3 menit...");
                RuntimeConfig_RunCaptivePortal(180000UL);
                s_wifiFailRound = 0;
            }
        }
        return;
    }

    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (!s_mqtt.connected()) {
            RGB_SetColor(true, true, false); // Kuning: Connecting MQTT
            s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);
            if (s_mqtt.connect(g_RuntimeCfg.node_id)) {
                Serial.printf("[MQTT] Terhubung sebagai '%s'!\n", g_RuntimeCfg.node_id);
                s_mqtt.subscribe(g_RuntimeCfg.topic_sub_config);
                RGB_SetColor(false, true, false); // Hijau: Online
                s_failCount = 0;
            } else {
                s_failCount++;
                if (s_failCount >= 3) {
                    WiFi.disconnect();
                    s_failCount = 0;
                }
            }
        } else {
            s_mqtt.loop();
        }
        xSemaphoreGive(s_mqttMutex);
    }
}

bool NetMqtt_PublishVPD(const char *jsonPayload) {
    if (!NetMqtt_IsConnected()) return false;

    bool ok = false;
    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        ok = s_mqtt.publish(g_RuntimeCfg.topic_pub_telemetry, jsonPayload);
        xSemaphoreGive(s_mqttMutex);
    }
    return ok;
}