#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/* Default NVS fallback */
#define DEFAULT_NODE_ID          "Soga_VPD_1"
#define DEFAULT_GH_ID            "GH-001"
#define DEFAULT_NODE_NUM         1
#define DEFAULT_TARGET_CTRL      "Soga_Tank_Node"

#define DEFAULT_WIFI_SSID        "tempe kanget"
#define DEFAULT_WIFI_PASS        "critambekyafi"

#define USE_BSSID_LOCK           false
static const uint8_t ROUTER_BSSID[6] = {0x5C, 0x02, 0x14, 0xED, 0xAA, 0x98};

#define DEFAULT_MQTT_HOST        "10.21.27.83"
#define DEFAULT_MQTT_PORT        1883
#define MQTT_BUFFER_SIZE         384
#define MQTT_KEEPALIVE_SEC       30

/* Pin hardware */
#define DHT_DATA_PIN             4
#define DHT_SENSOR_TYPE          DHT22

#define LED_R_PIN                5
#define LED_G_PIN                6
#define LED_B_PIN                7
#define LED_ACTIVE_HIGH          1

/* Interval sampling, publish & tuning radio */
#define DHT_SAMPLE_PERIOD_MS     5000UL
#define MQTT_PUBLISH_PERIOD_MS   10000UL
#define HEARTBEAT_IDLE_MS        15000UL
#define VPD_DELTA_TRIGGER_KPA    0.15f
#define WIFI_TX_POWER_LEVEL      WIFI_POWER_8_5dBm
#define WIFI_FORCE_11B_LONGRANGE 0

#endif /* CONFIG_H */
