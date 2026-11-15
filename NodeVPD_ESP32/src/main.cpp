#include <Arduino.h>
#include <WiFi.h>
#include <math.h>
#include "config.h"
#include "runtime_config.h"
#include "drv_rgb.h"
#include "sensor_vpd.h"
#include "net_mqtt.h"
#include "espnow_link.h"

static void TaskNetwork(void *pvParameters) {
    (void)pvParameters;
    for (;;) {
        RuntimeConfig_PollSerial();
        NetMqtt_Step();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void TaskSensorVPD(void *pvParameters) {
    (void)pvParameters;
    VpdMetrics_t metrics = {0};
    char jsonPayload[MQTT_BUFFER_SIZE];

    uint32_t lastPublishMs    = 0;
    uint32_t lastAnyTxMs      = 0;
    float    lastPublishedVpd = -10.0f;
    uint8_t  warmupCount      = 0U;

    uint8_t mac[6] = {0};
    WiFi.macAddress(mac);
    uint32_t jitterMs = ((uint32_t)mac[5] * 173UL) % 3000UL;
    vTaskDelay(pdMS_TO_TICKS(1000UL + jitterMs));

    for (;;) {
        uint32_t nowMs = millis();

        if (SensorVPD_Sample(&metrics)) {
            float rawDelta  = fabsf(metrics.vpd_kpa - lastPublishedVpd);
            float dispDelta = (warmupCount == 0U) ? 0.0f : rawDelta;

            Serial.printf("[DHT22] T: %.2f C | RH: %.2f %% | VPD: %.2f kPa (d=%.2f)\n",
                          metrics.temp_c, metrics.humidity_pct, metrics.vpd_kpa, dispDelta);

            if (warmupCount < 2U ||
                (nowMs - lastPublishMs) >= MQTT_PUBLISH_PERIOD_MS ||
                rawDelta >= VPD_DELTA_TRIGGER_KPA) {

                SensorVPD_BuildJSON(&metrics, jsonPayload, sizeof(jsonPayload));

                if (NetMqtt_PublishVPD(jsonPayload)) {
                    if (warmupCount < 2U) warmupCount++;
                    lastPublishMs    = nowMs;
                    lastAnyTxMs      = nowMs;
                    lastPublishedVpd = metrics.vpd_kpa;
                    Serial.printf("[ESP-NOW TX] Ch %u | VPD=%.2f: %s\n",
                                  (unsigned int)EspNowLink_GetChannel(), metrics.vpd_kpa, jsonPayload);
                    RGB_SetColor(false, false, true);
                    vTaskDelay(pdMS_TO_TICKS(120));
                    RGB_SetColor(false, true, false);
                } else {
                    Serial.println("[ESP-NOW TX] Gagal kirim paket VPD");
                }
            }
        } else {
            Serial.println("[DHT22] Sensor error");
            RGB_SetColor(true, false, false);

            if (NetMqtt_IsConnected() &&
                (lastAnyTxMs == 0 || (nowMs - lastAnyTxMs) >= HEARTBEAT_IDLE_MS)) {
                snprintf(jsonPayload, sizeof(jsonPayload),
                         "{\"type\":\"heartbeat\",\"node\":\"%s\",\"num\":%u,\"target_ctrl\":\"%s\","
                         "\"sensor_ok\":0,\"ok\":%lu,\"err\":%lu}",
                         g_RuntimeCfg.node_id,
                         (unsigned int)g_RuntimeCfg.node_num,
                         g_RuntimeCfg.target_ctrl,
                         (unsigned long)metrics.read_ok_count,
                         (unsigned long)metrics.read_err_count);
                if (NetMqtt_PublishVPD(jsonPayload)) {
                    lastAnyTxMs = nowMs;
                    Serial.printf("[ESP-NOW HB] Ch %u | DHT22 error heartbeat: %s\n",
                                  (unsigned int)EspNowLink_GetChannel(), jsonPayload);
                }
            }
        }

        uint32_t sleepMs = (warmupCount < 2U) ? 3000UL : DHT_SAMPLE_PERIOD_MS;
        vTaskDelay(pdMS_TO_TICKS(sleepMs));
    }
}

void setup() {
    delay(1500);
    Serial.begin(115200);

    Serial.println("\nSOGA FARM - NODE VPD");

    RuntimeConfig_Init();
    RGB_Init();
    SensorVPD_Init();
    NetMqtt_Init();

    xTaskCreatePinnedToCore(TaskNetwork,   "Net_Task", 4096, NULL, 2, NULL, 0);
    xTaskCreatePinnedToCore(TaskSensorVPD, "VPD_Task", 4096, NULL, 1, NULL, 0);
}

void loop() {
    vTaskDelete(NULL);
}
