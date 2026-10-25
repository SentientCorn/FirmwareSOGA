#ifndef RUNTIME_CONFIG_H
#define RUNTIME_CONFIG_H

#include <Arduino.h>

typedef struct {
    char     node_id[32];
    char     gh_id[24];
    uint16_t node_num;
    uint16_t vmc_slot;          // Nomor urut VMC (1..N tanpa batas)
    char     target_ctrl[32];   // ID NodeControl tujuan (atau "*" untuk semua kontroler di GH)
    uint8_t  probe_mask;        // Bitmask 5-bit (bit 0..4) untuk status aktif Probe 1..5 (0x01..0x1F)
    uint8_t  auto_cutout;       // 1 = Abaikan probe jika nilai ADC di luar batas wajar (putus/tercabut)
    uint16_t cal_dry[5];        // ADC mentah saat tanah kering (0%) per probe (bisa dikalibrasi runtime)
    uint16_t cal_wet[5];        // ADC mentah saat tanah jenuh air (100%) per probe
    char     wifi_ssid[48];
    char     wifi_pass[48];
    char     mqtt_host[48];
    uint16_t mqtt_port;

    char     topic_pub_telemetry[80];
    char     topic_sub_config[80];
} SogaVmcConfig_t;

extern SogaVmcConfig_t g_RuntimeCfg;

void RuntimeConfig_Init(void);
void RuntimeConfig_Save(void);
void RuntimeConfig_ResetDefault(void);
void RuntimeConfig_RebuildTopics(void);
void RuntimeConfig_Print(void);

bool RuntimeConfig_ProcessJSON(const char *jsonLine, bool allowRestart);
void RuntimeConfig_PollSerial(void);
void RuntimeConfig_RunCaptivePortal(uint32_t timeoutMs);

#endif /* RUNTIME_CONFIG_H */
