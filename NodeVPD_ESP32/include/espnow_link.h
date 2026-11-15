#ifndef ESPNOW_LINK_H
#define ESPNOW_LINK_H

#include <Arduino.h>

#define ESPNOW_MAX_PAYLOAD_LEN   249U
#define ESPNOW_DEFAULT_CHANNEL   4U
#define ESPNOW_DEDUP_WINDOW_MS   1500UL
#define ESPNOW_CHANNEL_RESCAN_MS 180000UL

typedef void (*EspNowJsonRxCallback_t)(const char *jsonPayload, const uint8_t *srcMac);

void    EspNowLink_SetTargetSSID(const char *ssid);
uint8_t EspNowLink_SyncRouterChannel(void);
bool    EspNowLink_Init(EspNowJsonRxCallback_t onRecvCallback);
bool    EspNowLink_SendJSON(const char *jsonPayload);
bool    EspNowLink_SendRaw(const char *jsonPayload);
uint8_t EspNowLink_GetChannel(void);

#endif /* ESPNOW_LINK_H */
