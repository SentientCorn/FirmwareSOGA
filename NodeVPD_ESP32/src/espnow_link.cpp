#include "espnow_link.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>

#if defined(ESP_ARDUINO_VERSION) && defined(ESP_ARDUINO_VERSION_VAL)
  #if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
    #define SOGA_ESPNOW_V3_CB 1
  #endif
#endif

#define DEDUP_CACHE_SIZE 24U

typedef struct {
    uint32_t hash;
    uint32_t rx_ms;
    bool     valid;
} EspNowDedupEntry_t;

static const uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static SemaphoreHandle_t      s_espNowMutex = NULL;
static EspNowJsonRxCallback_t s_rxCallback  = NULL;
static bool                   s_initialized = false;
static char                   s_targetSsid[48] = {0};
static uint8_t                s_txChannel   = ESPNOW_DEFAULT_CHANNEL;
static uint32_t               s_lastScanMs  = 0;

static EspNowDedupEntry_t     s_dedupCache[DEDUP_CACHE_SIZE];
static size_t                 s_dedupCursor = 0U;

static void SetRadioChannel(uint8_t ch) {
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(false);
}

void EspNowLink_SetTargetSSID(const char *ssid) {
    if (!ssid) {
        s_targetSsid[0] = '\0';
        return;
    }
    strncpy(s_targetSsid, ssid, sizeof(s_targetSsid) - 1U);
    s_targetSsid[sizeof(s_targetSsid) - 1U] = '\0';
}

uint8_t EspNowLink_SyncRouterChannel(void) {
    s_lastScanMs = millis();
    if (s_targetSsid[0] == '\0') {
        s_txChannel = ESPNOW_DEFAULT_CHANNEL;
        SetRadioChannel(s_txChannel);
        return s_txChannel;
    }

    int16_t n = WiFi.scanNetworks(false, false, false, 120, 0, s_targetSsid);
    if (n > 0) {
        int bestIdx = 0;
        for (int i = 1; i < n; i++) {
            if (WiFi.RSSI(i) > WiFi.RSSI(bestIdx)) {
                bestIdx = i;
            }
        }
        int32_t ch = WiFi.channel(bestIdx);
        if (ch >= 1 && ch <= 13) {
            s_txChannel = (uint8_t)ch;
            Serial.printf("[ESP-NOW] Router '%s' di Ch %u (RSSI %d)\n",
                          s_targetSsid, (unsigned int)s_txChannel, (int)WiFi.RSSI(bestIdx));
        }
    } else {
        s_txChannel = ESPNOW_DEFAULT_CHANNEL;
        Serial.printf("[ESP-NOW] Router '%s' tidak terlihat, pakai Ch %u\n",
                      s_targetSsid, (unsigned int)s_txChannel);
    }

    WiFi.scanDelete();
    SetRadioChannel(s_txChannel);
    return s_txChannel;
}

static uint32_t ComputePayloadHash(const uint8_t *srcMac, const char *data, int len) {
    uint32_t hash = 2166136261UL;
    if (srcMac) {
        for (int i = 0; i < 6; i++) {
            hash ^= srcMac[i];
            hash *= 16777619UL;
        }
    }
    for (int i = 0; i < len; i++) {
        hash ^= (uint8_t)data[i];
        hash *= 16777619UL;
    }
    return hash;
}

static bool IsDuplicatePacket(const uint8_t *srcMac, const char *data, int len) {
    uint32_t hash  = ComputePayloadHash(srcMac, data, len);
    uint32_t nowMs = millis();

    for (size_t i = 0; i < DEDUP_CACHE_SIZE; i++) {
        if (s_dedupCache[i].valid &&
            s_dedupCache[i].hash == hash &&
            (nowMs - s_dedupCache[i].rx_ms) < ESPNOW_DEDUP_WINDOW_MS) {
            return true;
        }
    }

    s_dedupCache[s_dedupCursor].hash  = hash;
    s_dedupCache[s_dedupCursor].rx_ms = nowMs;
    s_dedupCache[s_dedupCursor].valid = true;
    s_dedupCursor = (s_dedupCursor + 1U) % DEDUP_CACHE_SIZE;
    return false;
}

#ifdef SOGA_ESPNOW_V3_CB
static void OnEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    const uint8_t *srcMac = (info != NULL) ? info->src_addr : NULL;
#else
static void OnEspNowRecv(const uint8_t *mac, const uint8_t *data, int len) {
    const uint8_t *srcMac = mac;
#endif
    if (!data || len <= 0 || len > (int)ESPNOW_MAX_PAYLOAD_LEN) {
        return;
    }

    char msgBuf[ESPNOW_MAX_PAYLOAD_LEN + 1U];
    memcpy(msgBuf, data, (size_t)len);
    msgBuf[len] = '\0';

    if (msgBuf[0] != '{') {
        return;
    }

    if (IsDuplicatePacket(srcMac, msgBuf, len)) {
        return;
    }

    if (s_rxCallback != NULL) {
        s_rxCallback(msgBuf, srcMac);
    }
}

bool EspNowLink_Init(EspNowJsonRxCallback_t onRecvCallback) {
    if (s_espNowMutex == NULL) {
        s_espNowMutex = xSemaphoreCreateMutex();
    }
    s_rxCallback = onRecvCallback;
    memset(s_dedupCache, 0, sizeof(s_dedupCache));
    s_dedupCursor = 0U;

    esp_wifi_set_ps(WIFI_PS_NONE);

    if (s_targetSsid[0] != '\0' && WiFi.status() != WL_CONNECTED) {
        EspNowLink_SyncRouterChannel();
    }

    if (esp_now_init() != ESP_OK) {
        esp_now_deinit();
        if (esp_now_init() != ESP_OK) {
            Serial.println("[ESP-NOW] esp_now_init gagal");
            return false;
        }
    }

    esp_now_register_recv_cb(OnEspNowRecv);

    if (!esp_now_is_peer_exist(BROADCAST_MAC)) {
        esp_now_peer_info_t peerInfo;
        memset(&peerInfo, 0, sizeof(peerInfo));
        memcpy(peerInfo.peer_addr, BROADCAST_MAC, 6);
        peerInfo.channel = 0;
        peerInfo.encrypt = false;
        peerInfo.ifidx   = WIFI_IF_STA;

        if (esp_now_add_peer(&peerInfo) != ESP_OK) {
            Serial.println("[ESP-NOW] Gagal tambah peer broadcast");
            return false;
        }
    }

    s_initialized = true;
    Serial.printf("[ESP-NOW] Aktif pada Ch %u\n", (unsigned int)EspNowLink_GetChannel());
    return true;
}

bool EspNowLink_SendRaw(const char *jsonPayload) {
    if (!s_initialized || !jsonPayload) return false;

    size_t len = strlen(jsonPayload);
    if (len == 0U || len > ESPNOW_MAX_PAYLOAD_LEN) {
        return false;
    }

    if (xSemaphoreTake(s_espNowMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
        return false;
    }

    esp_err_t err = esp_now_send(BROADCAST_MAC, (const uint8_t *)jsonPayload, len);
    xSemaphoreGive(s_espNowMutex);
    return (err == ESP_OK);
}

bool EspNowLink_SendJSON(const char *jsonPayload) {
    if (!s_initialized || !jsonPayload) return false;

    size_t len = strlen(jsonPayload);
    if (len == 0U || len > ESPNOW_MAX_PAYLOAD_LEN) {
        Serial.printf("[ESP-NOW] Payload %uB melebihi batas %uB\n",
                      (unsigned int)len, (unsigned int)ESPNOW_MAX_PAYLOAD_LEN);
        return false;
    }

    if (xSemaphoreTake(s_espNowMutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
        return false;
    }

    bool ok = false;

    if (WiFi.status() == WL_CONNECTED) {
        esp_wifi_set_ps(WIFI_PS_NONE);
        ok = (esp_now_send(BROADCAST_MAC, (const uint8_t *)jsonPayload, len) == ESP_OK);
    } else {
        esp_wifi_set_ps(WIFI_PS_NONE);

        if (s_targetSsid[0] != '\0' &&
            (s_lastScanMs == 0 || (millis() - s_lastScanMs) >= ESPNOW_CHANNEL_RESCAN_MS)) {
            EspNowLink_SyncRouterChannel();
        }

        SetRadioChannel(s_txChannel);
        ok = (esp_now_send(BROADCAST_MAC, (const uint8_t *)jsonPayload, len) == ESP_OK);
        vTaskDelay(pdMS_TO_TICKS(15));
    }

    xSemaphoreGive(s_espNowMutex);
    return ok;
}

uint8_t EspNowLink_GetChannel(void) {
    uint8_t primary = s_txChannel;
    wifi_second_chan_t second;
    if (esp_wifi_get_channel(&primary, &second) == ESP_OK && primary >= 1 && primary <= 14) {
        return primary;
    }
    return s_txChannel;
}
