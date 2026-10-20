#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/* ================= 1. DEFAULT IDENTITAS NODE & WIFI (NVS FALLBACK) === */
#define DEFAULT_NODE_ID         "Soga_VPD_1"
#define DEFAULT_GH_ID           "GH-001"
#define DEFAULT_NODE_NUM        1
#define DEFAULT_TARGET_CTRL     "Soga_Tank_Node" // ID NodeControl tujuan pairing otomatis

#define DEFAULT_WIFI_SSID       "tempe kanget"
#define DEFAULT_WIFI_PASS       "critambekyafi"

#define USE_BSSID_LOCK          false
static const uint8_t ROUTER_BSSID[6] = {0x5C, 0x02, 0x14, 0xED, 0xAA, 0x98};

/* ================= 2. DEFAULT KONFIGURASI BROKER MQTT ================ */
#define DEFAULT_MQTT_HOST       "10.21.27.83"
#define DEFAULT_MQTT_PORT       1883
#define MQTT_BUFFER_SIZE        384
#define MQTT_KEEPALIVE_SEC      30

/* ================= 3. KONFIGURASI PIN HARDWARE ======================= */
#define DHT_DATA_PIN            4       // Pin Data DHT22
#define DHT_SENSOR_TYPE         DHT22

#define LED_R_PIN               5       // GPIO5 -> LED Merah
#define LED_G_PIN               6       // GPIO6 -> LED Hijau
#define LED_B_PIN               7       // GPIO7 -> LED Biru
#define LED_ACTIVE_HIGH         1       // Ubah ke 0 jika memakai RGB Common Anode

/* ================= 4. INTERVAL AKUISISI & PUBLISH ==================== */
#define DHT_SAMPLE_PERIOD_MS    2500UL  // Sampling DHT22 tiap 2.5 detik (min. 2 detik)
#define MQTT_PUBLISH_PERIOD_MS  5000UL  // Kirim paket JSON VPD ke broker tiap 5 detik

#endif /* CONFIG_H */