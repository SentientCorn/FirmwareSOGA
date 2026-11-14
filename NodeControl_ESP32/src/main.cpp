#include <Arduino.h>
#include <time.h>
#include "config.h"
#include "runtime_config.h"
#include "stm32_bridge.h"
#include "net_manager.h"

static TaskHandle_t s_taskNetHandle  = NULL;
static TaskHandle_t s_taskUartHandle = NULL;
static TaskHandle_t s_taskNtpHandle  = NULL;

static void TaskNetwork(void *pvParameters) {
    (void)pvParameters;
    for (;;) {
        RuntimeConfig_PollSerial();
        NetManager_Step();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void TaskUARTRX(void *pvParameters) {
    (void)pvParameters;
    char rxLine[MQTT_BUFFER_SIZE];

    for (;;) {
        while (STM32Bridge_ReadLine(rxLine, sizeof(rxLine))) {
            Serial.printf("\n[UART RX] STM32: %s\n", rxLine);
            NetManager_RouteUpstreamJSON(rxLine);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static void TaskTimeSync(void *pvParameters) {
    (void)pvParameters;
    vTaskDelay(pdMS_TO_TICKS(3000));

    for (;;) {
        NetManager_SyncTimeToSTM32();
        time_t nowSec = time(nullptr);
        uint32_t waitMs = (nowSec > 1700000000L) ? NTP_SYNC_INTERVAL_MS : 5000UL;
        vTaskDelay(pdMS_TO_TICKS(waitMs));
    }
}

void setup() {
    delay(2000);
    Serial.begin(115200);
    delay(500);

    Serial.println("\nSOGA FARM - NODE CONTROL");

    RuntimeConfig_Init();
    STM32Bridge_Init();
    NetManager_Init();

    xTaskCreatePinnedToCore(TaskNetwork,  "Network_Task",  6144, NULL, 2, &s_taskNetHandle,  0);
    xTaskCreatePinnedToCore(TaskUARTRX,   "UART_RX_Task",  4096, NULL, 2, &s_taskUartHandle, 0);
    xTaskCreatePinnedToCore(TaskTimeSync, "TimeSync_Task", 4096, NULL, 1, &s_taskNtpHandle,  0);
}

void loop() {
    vTaskDelete(NULL);
}
