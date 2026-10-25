#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/* ================= 1. DEFAULT KONFIGURASI AWAL (NVS FALLBACK) ======= */
/*
 * Seluruh parameter di bawah ini adalah nilai default jika NVS belum pernah
 * diisi atau setelah dilakukan perintah {"cmd":"reset_config"}.
 * Nilai aktif saat runtime dapat diubah kapan saja tanpa flash ulang melalui:
 *   1. USB Serial JSON CLI (115200 baud)
 *   2. Topik MQTT "gh/<gh_id>/config/<node_id>"
 *   3. WiFi AP Captive Portal "SOGA-CFG-<NODE_ID>" (http://192.168.4.1)
 */
#define DEFAULT_NODE_ID         "Soga_VMC_1"
#define DEFAULT_GH_ID           "GH-001"
#define DEFAULT_NODE_NUM        3
#define DEFAULT_VMC_SLOT        1                // Nomor urut zona VMC (1..N tanpa batas)
#define DEFAULT_TARGET_CTRL     "Soga_Tank_Node" // ID NodeControl tujuan pairing otomatis
#define DEFAULT_PROBE_MASK      0x1F             // 0b11111 = Kelima slot probe (1..5) aktif secara default
#define DEFAULT_AUTO_CUTOUT     0                // 1 = Otomatis abaikan probe jika ADC ekstrem (putus/konslet)
#define DEFAULT_ADC_DRY         820U             // ADC kering (0%)  - sama dengan default STM8 (dapat dikalibrasi via cmd set_cal / cal_capture)
#define DEFAULT_ADC_WET         380U             // ADC basah (100%) - sama dengan default STM8
#define ADC_RAW_FAULT_LOW       5U               // Batas bawah ADC dianggap konslet
#define ADC_RAW_FAULT_HIGH      1020U            // Batas atas ADC dianggap kabel probe tercabut/putus

#define DEFAULT_WIFI_SSID       "tempe kanget"
#define DEFAULT_WIFI_PASS       "critambekyafi"

#define DEFAULT_MQTT_HOST       "10.21.27.83"
#define DEFAULT_MQTT_PORT       1883

#define MQTT_BUFFER_SIZE        512
#define MQTT_KEEPALIVE_SEC      30

/* ================= 2. KONFIGURASI PIN HARDWARE ====================== */
#define LED_STATUS_PIN          8    // LED bawaan ESP32-C3 (Active LOW)
#define STM8_UART_RX_PIN        4    // Terhubung ke PC6 STM8 (Soft-UART TX)
#define STM8_UART_TX_PIN        5    // Terhubung ke PC7 STM8 (Soft-UART RX)
#define STM8_UART_BAUD          9600 // Sesuai bit-timing TIM4 STM8

#endif /* CONFIG_H */