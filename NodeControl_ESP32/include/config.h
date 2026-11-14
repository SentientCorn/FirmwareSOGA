#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/* Default NVS fallback */
#define DEFAULT_NODE_ID          "Soga_Tank_Node"
#define DEFAULT_GH_ID            "GH-001"
#define DEFAULT_NODE_NUM         2

#define DEFAULT_WIFI_SSID        "tempe kanget"
#define DEFAULT_WIFI_PASS        "critambekyafi"

#define DEFAULT_VPD_PREFIX       "Soga_VPD"
#define DEFAULT_VMC_PREFIX       "Soga_VMC"
#define NODE_CLUSTER_TIMEOUT_MS  420000UL

#define WIFI_TX_POWER_LEVEL      WIFI_POWER_11dBm
#define WIFI_FORCE_11B_LONGRANGE 1
#define WIFI_RETRY_COOLDOWN_MS   15000UL

#define USE_BSSID_LOCK           false
static const uint8_t ROUTER_BSSID[6] = {0x5C, 0x02, 0x14, 0xED, 0xAA, 0x98};

/* Broker MQTT */
#define DEFAULT_MQTT_HOST        "10.21.27.83"
#define DEFAULT_MQTT_PORT        1883
#define MQTT_BUFFER_SIZE         512
#define MQTT_KEEPALIVE_SEC       30

/* Pin hardware */
#define LED_STATUS_PIN           8
#define STM32_UART_RX_PIN        4
#define STM32_UART_TX_PIN        5
#define STM32_UART_BAUD          115200

/* NTP (UTC+7) */
#define NTP_SERVER_1             "pool.ntp.org"
#define NTP_SERVER_2             "id.pool.ntp.org"
#define GMT_OFFSET_SEC           (7L * 3600L)
#define DAYLIGHT_OFFSET_SEC      0
#define NTP_SYNC_INTERVAL_MS     60000UL

#endif /* CONFIG_H */
