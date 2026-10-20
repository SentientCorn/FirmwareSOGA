#include <Arduino.h>
#include "config.h"
#include "runtime_config.h"
#include "drv_rgb.h"
#include "sensor_vpd.h"
#include "net_mqtt.h"

/* ================= TASK 1: NETWORK & MQTT MANAGER ================= */
static void TaskNetwork(void *pvParameters) {
    (void)pvParameters;
    for (;;) {
        RuntimeConfig_PollSerial();
        NetMqtt_Step();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

/* ================= TASK 2: DHT22 SAMPLING & VPD PUBLISHER ========= */
static void TaskSensorVPD(void *pvParameters) {
    (void)pvParameters;
    VpdMetrics_t metrics = {0};
    char jsonPayload[MQTT_BUFFER_SIZE];
    uint32_t lastPublishMs = 0;

    // Beri waktu 2 detik agar sensor DHT22 stabil setelah power-up
    vTaskDelay(pdMS_TO_TICKS(2000));

    for (;;) {
        if (SensorVPD_Sample(&metrics)) {
            Serial.printf("[DHT22] T: %.2f C | RH: %.2f %% | VPD: %.2f kPa\n",
                          metrics.temp_c, metrics.humidity_pct, metrics.vpd_kpa);

            if ((millis() - lastPublishMs) >= MQTT_PUBLISH_PERIOD_MS) {
                lastPublishMs = millis();
                SensorVPD_BuildJSON(&metrics, jsonPayload, sizeof(jsonPayload));

                if (NetMqtt_PublishVPD(jsonPayload)) {
                    Serial.printf("[MQTT PUB] (%s) %s\n", g_RuntimeCfg.topic_pub_telemetry, jsonPayload);
                    // Kedip Biru singkat saat sukses kirim paket
                    RGB_SetColor(false, false, true);
                    vTaskDelay(pdMS_TO_TICKS(120));
                    RGB_SetColor(false, true, false); // Kembali Hijau
                } else {
                    Serial.println("[MQTT PUB] Skip: Broker belum terhubung");
                }
            }
        } else {
            Serial.println("[DHT22] ERROR: Gagal membaca sensor!");
            RGB_SetColor(true, false, false); // Merah: Sensor Error
        }

        vTaskDelay(pdMS_TO_TICKS(DHT_SAMPLE_PERIOD_MS));
    }
}

/* ================= SETUP & LOOP =================================== */
void setup() {
    delay(1500);
    Serial.begin(115200);

    Serial.println("\n==============================================");
    Serial.println("   SOGA FARM - NODE DHT & VPD (ESP32-C3)      ");
    Serial.println("==============================================");

    RuntimeConfig_Init();
    RGB_Init();
    SensorVPD_Init();
    NetMqtt_Init();

    // Semua task dijalankan di Core 0 (Single-Core RISC-V ESP32-C3)
    xTaskCreatePinnedToCore(TaskNetwork,   "Net_Task", 4096, NULL, 2, NULL, 0);
    xTaskCreatePinnedToCore(TaskSensorVPD, "VPD_Task", 4096, NULL, 1, NULL, 0);
}

void loop() {
    vTaskDelete(NULL);
}