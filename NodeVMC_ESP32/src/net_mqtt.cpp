#include "net_mqtt.h"
#include "config.h"
#include "runtime_config.h"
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

    pinMode(LED_STATUS_PIN, OUTPUT);
    digitalWrite(LED_STATUS_PIN, HIGH);

    WiFi.mode(WIFI_STA);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    WiFi.setAutoReconnect(true);

    s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);
    s_mqtt.setBufferSize(MQTT_BUFFER_SIZE);
    s_mqtt.setKeepAlive(MQTT_KEEPALIVE_SEC);
    s_mqtt.setCallback(onMqttConfigCallback);
}

void NetMqtt_Step(void) {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.printf("\n[WIFI] Menghubungkan ke SSID '%s'...\n", g_RuntimeCfg.wifi_ssid);
        WiFi.disconnect(true);
        vTaskDelay(pdMS_TO_TICKS(500));
        WiFi.begin(g_RuntimeCfg.wifi_ssid, g_RuntimeCfg.wifi_pass);

        int retry = 0;
        while (WiFi.status() != WL_CONNECTED && retry < 15) {
            digitalWrite(LED_STATUS_PIN, LOW);
            RuntimeConfig_PollSerial();
            vTaskDelay(pdMS_TO_TICKS(150));
            digitalWrite(LED_STATUS_PIN, HIGH);
            RuntimeConfig_PollSerial();
            vTaskDelay(pdMS_TO_TICKS(350));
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
            s_mqtt.setServer(g_RuntimeCfg.mqtt_host, g_RuntimeCfg.mqtt_port);
            if (s_mqtt.connect(g_RuntimeCfg.node_id)) {
                Serial.printf("[MQTT] Terhubung sebagai '%s' (Slot VMC #%u)!\n",
                              g_RuntimeCfg.node_id, (unsigned int)g_RuntimeCfg.vmc_slot);
                s_mqtt.subscribe(g_RuntimeCfg.topic_sub_config);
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
            digitalWrite(LED_STATUS_PIN, ((millis() / 1000) % 2 == 0) ? LOW : HIGH);
        }
        xSemaphoreGive(s_mqttMutex);
    }
}

bool NetMqtt_PublishVMC(const char *jsonPayload) {
    if (WiFi.status() != WL_CONNECTED || !s_mqtt.connected()) {
        return false;
    }

    bool ok = false;
    if (xSemaphoreTake(s_mqttMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        ok = s_mqtt.publish(g_RuntimeCfg.topic_pub_telemetry, jsonPayload);
        xSemaphoreGive(s_mqttMutex);
    }
    return ok;
}