#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/* ================= 1. DEFAULT IDENTITAS NODE & WIFI (NVS FALLBACK) === */
#define DEFAULT_NODE_ID         "Soga_Tank_Node"
#define DEFAULT_GH_ID           "GH-001"
#define DEFAULT_NODE_NUM        2

#define DEFAULT_WIFI_SSID       "tempe kanget"
#define DEFAULT_WIFI_PASS       "critambekyafi"

// Prefix Auto-Discovery untuk mendukung 1..N Node VPD & VMC tanpa batas slot
#define DEFAULT_VPD_PREFIX      "Soga_VPD"
#define DEFAULT_VMC_PREFIX      "Soga_VMC"
#define NODE_CLUSTER_TIMEOUT_MS 30000UL  // Timeout 30 detik untuk eviksi otomatis node offline

// Set ke true jika ingin mengunci koneksi hanya ke BSSID router tertentu
#define USE_BSSID_LOCK          false
static const uint8_t ROUTER_BSSID[6] = {0x5C, 0x02, 0x14, 0xED, 0xAA, 0x98};

/* ================= 2. DEFAULT KONFIGURASI BROKER MQTT ================ */
#define DEFAULT_MQTT_HOST       "10.21.27.83"
#define DEFAULT_MQTT_PORT       1883
#define MQTT_BUFFER_SIZE        512
#define MQTT_KEEPALIVE_SEC      30

/* ================= 3. KONFIGURASI PIN HARDWARE ======================= */
#define LED_STATUS_PIN          8   // LED bawaan ESP32-C3 SuperMini (Active LOW)
#define STM32_UART_RX_PIN       4   // Terhubung ke PA2 (USART2_TX STM32F401)
#define STM32_UART_TX_PIN       5   // Terhubung ke PA3 (USART2_RX STM32F401)
#define STM32_UART_BAUD         115200

/* ================= 4. KONFIGURASI NTP (WIB / UTC+7) ================== */
#define NTP_SERVER_1            "pool.ntp.org"
#define NTP_SERVER_2            "id.pool.ntp.org"
#define GMT_OFFSET_SEC          (7L * 3600L)
#define DAYLIGHT_OFFSET_SEC     0
#define NTP_SYNC_INTERVAL_MS    60000UL // Suntik RTC ke STM32 tiap 60 detik

#endif /* CONFIG_H */