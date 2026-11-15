#include "net_mqtt.h"
#include "config.h"
#include "runtime_config.h"
#include "espnow_link.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>
#include <stdio.h>

#define CFG_QUEUE_LEN     4U
#define CFG_MSG_MAX_LEN   256U

static QueueHandle_t s_cfgCmdQueue = NULL;
static bool          s_espNowReady = false;

static bool ExtractTargetNode(const char *json, char *outTarget, size_t maxLen) {
    const char *p = strstr(json, "\"target_node\"");
    if (!p) return false;
    p += strlen("\"target_node\"");
    while (*p == ' ' || *p == '\t') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '\"') return false;
    p++;

    const char *end = strchr(p, '\"');
    if (!end) return false;

    size_t len = (size_t)(end - p);
    if (len >= maxLen) len = maxLen - 1U;
    memcpy(outTarget, p, len);
    outTarget[len] = '\0';
    return true;
}

static void onEspNowConfigCallback(const char *jsonPayload, const uint8_t *srcMac) {
    (void)srcMac;
    if (!jsonPayload || !s_cfgCmdQueue) return;

    char targetNode[32] = {0};
    if (!ExtractTargetNode(jsonPayload, targetNode, sizeof(targetNode))) {
        return;
    }

    if (strcmp(targetNode, g_RuntimeCfg.node_id) != 0 && strcmp(targetNode, "*") != 0) {
        return;
    }

    char buf[CFG_MSG_MAX_LEN];
    strncpy(buf, jsonPayload, sizeof(buf) - 1U);
    buf[sizeof(buf) - 1U] = '\0';
    xQueueSend(s_cfgCmdQueue, buf, 0);
}

void NetMqtt_Init(void) {
    if (s_cfgCmdQueue == NULL) {
        s_cfgCmdQueue = xQueueCreate(CFG_QUEUE_LEN, CFG_MSG_MAX_LEN);
    }

    pinMode(LED_STATUS_PIN, OUTPUT);
    digitalWrite(LED_STATUS_PIN, HIGH);

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.persistent(false);
    WiFi.disconnect(false);
    WiFi.setTxPower(WIFI_TX_POWER_LEVEL);
    WiFi.setSleep(false);

    #if WIFI_FORCE_11B_LONGRANGE
    esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B);
    #else
    esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
    #endif

    esp_wifi_set_channel(ESPNOW_DEFAULT_CHANNEL, WIFI_SECOND_CHAN_NONE);
    EspNowLink_SetTargetSSID(g_RuntimeCfg.wifi_ssid);
    s_espNowReady = EspNowLink_Init(onEspNowConfigCallback);
}

bool NetMqtt_IsConnected(void) {
    return s_espNowReady;
}

void NetMqtt_Step(void) {
    if (s_cfgCmdQueue != NULL) {
        char cmdBuf[CFG_MSG_MAX_LEN];
        while (xQueueReceive(s_cfgCmdQueue, cmdBuf, 0) == pdTRUE) {
            Serial.printf("\n[ESP-NOW CFG] -> %s\n", cmdBuf);
            RuntimeConfig_ProcessJSON(cmdBuf, true);
        }
    }

    digitalWrite(LED_STATUS_PIN, ((millis() / 1000) % 2 == 0) ? LOW : HIGH);
}

bool NetMqtt_PublishVMC(const char *jsonPayload) {
    if (!s_espNowReady || !jsonPayload) return false;
    return EspNowLink_SendJSON(jsonPayload);
}
