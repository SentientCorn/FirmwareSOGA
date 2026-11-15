#include <Arduino.h>
#include <WiFi.h>
#include <math.h>
#include "config.h"
#include "runtime_config.h"
#include "stm8_parser.h"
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

static void TaskVmcBridge(void *pvParameters) {
    (void)pvParameters;
    VmcTelemetry_t vmcData = {0};
    char jsonPayload[MQTT_BUFFER_SIZE];

    uint32_t lastPubMs    = 0;
    uint32_t lastAnyTxMs  = 0;
    uint32_t lastStm8RxMs = 0;
    float    lastPubAvg   = -100.0f;
    uint8_t  warmupCount  = 0U;

    uint8_t mac[6] = {0};
    WiFi.macAddress(mac);
    uint32_t jitterMs = ((uint32_t)mac[5] * 173UL) % 3000UL;
    vTaskDelay(pdMS_TO_TICKS(jitterMs));

    for (;;) {
        uint32_t nowMs = millis();

        if (STM8Parser_Poll(&vmcData)) {
            lastStm8RxMs = nowMs;
            float rawDelta  = fabsf(vmcData.moisture_avg - lastPubAvg);
            float dispDelta = (warmupCount == 0U) ? 0.0f : rawDelta;

            Serial.printf("[STM8 RX] VMC Avg: %.1f%% (Delta: %.1f%%, Aktif: %u)\n",
                          vmcData.moisture_avg, dispDelta,
                          (unsigned int)vmcData.active_count);

            if (warmupCount < 2U ||
                (nowMs - lastPubMs) >= VMC_MQTT_INTERVAL_MS ||
                rawDelta >= VMC_DELTA_TRIGGER_PCT) {

                STM8Parser_BuildJSON(&vmcData, jsonPayload, sizeof(jsonPayload));

                if (NetMqtt_PublishVMC(jsonPayload)) {
                    if (warmupCount < 2U) warmupCount++;
                    lastPubMs   = nowMs;
                    lastAnyTxMs = nowMs;
                    lastPubAvg  = vmcData.moisture_avg;
                    Serial.printf("[ESP-NOW TX] Ch %u | %.1f%%: %s\n",
                                  (unsigned int)EspNowLink_GetChannel(),
                                  vmcData.moisture_avg, jsonPayload);
                } else {
                    Serial.println("[ESP-NOW TX] Gagal kirim paket VMC");
                }
            }
        } else if (NetMqtt_IsConnected() &&
                   (lastAnyTxMs == 0 ? ((nowMs - jitterMs) >= HEARTBEAT_IDLE_MS)
                                     : ((nowMs - lastAnyTxMs) >= HEARTBEAT_IDLE_MS))) {
            uint8_t sensorOk = (lastStm8RxMs != 0 && (nowMs - lastStm8RxMs) < 30000UL) ? 1U : 0U;
            snprintf(jsonPayload, sizeof(jsonPayload),
                     "{\"type\":\"heartbeat\",\"node\":\"%s\",\"num\":%u,"
                     "\"target_ctrl\":\"%s\",\"vmc_slot\":%u,\"sensor_ok\":%u}",
                     g_RuntimeCfg.node_id,
                     (unsigned int)g_RuntimeCfg.node_num,
                     g_RuntimeCfg.target_ctrl,
                     (unsigned int)g_RuntimeCfg.vmc_slot,
                     (unsigned int)sensorOk);
            if (NetMqtt_PublishVMC(jsonPayload)) {
                lastAnyTxMs = nowMs;
                Serial.printf("[ESP-NOW HB] Ch %u | Idle heartbeat (sensor_ok=%u)\n",
                              (unsigned int)EspNowLink_GetChannel(),
                              (unsigned int)sensorOk);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void setup() {
    delay(1500);
    Serial.begin(115200);

    Serial.println("\nSOGA FARM - NODE VMC");

    RuntimeConfig_Init();
    STM8Parser_Init();
    NetMqtt_Init();

    xTaskCreatePinnedToCore(TaskNetwork,   "Net_Task", 4096, NULL, 2, NULL, 0);
    xTaskCreatePinnedToCore(TaskVmcBridge, "VMC_Task", 4096, NULL, 2, NULL, 0);
}

void loop() {
    vTaskDelete(NULL);
}
