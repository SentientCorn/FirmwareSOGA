#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/* Default NVS fallback */
#define DEFAULT_NODE_ID          "Soga_VMC_1"
#define DEFAULT_GH_ID            "GH-001"
#define DEFAULT_NODE_NUM         3
#define DEFAULT_VMC_SLOT         1
#define DEFAULT_TARGET_CTRL      "Soga_Tank_Node"
#define DEFAULT_PROBE_MASK       0x1F
#define DEFAULT_AUTO_CUTOUT      0
#define DEFAULT_ADC_DRY          820U
#define DEFAULT_ADC_WET          380U
#define ADC_RAW_FAULT_LOW        5U
#define ADC_RAW_FAULT_HIGH       1020U

#define DEFAULT_WIFI_SSID        "tempe kanget"
#define DEFAULT_WIFI_PASS        "critambekyafi"

#define DEFAULT_MQTT_HOST        "10.21.27.83"
#define DEFAULT_MQTT_PORT        1883

#define MQTT_BUFFER_SIZE         512
#define MQTT_KEEPALIVE_SEC       30

/* Parameter pengiriman & tuning radio */
#define VMC_MQTT_INTERVAL_MS     10000UL
#define HEARTBEAT_IDLE_MS        15000UL
#define VMC_DELTA_TRIGGER_PCT    1.5f
#define WIFI_TX_POWER_LEVEL      WIFI_POWER_11dBm
#define WIFI_FORCE_11B_LONGRANGE 0

#define USE_BSSID_LOCK           false
static const uint8_t ROUTER_BSSID[6] = {0x5C, 0x02, 0x14, 0xED, 0xAA, 0x98};

/* Pin hardware */
#define LED_STATUS_PIN           8
#define STM8_UART_RX_PIN         4
#define STM8_UART_TX_PIN         5
#define STM8_UART_BAUD           9600

#endif /* CONFIG_H */
