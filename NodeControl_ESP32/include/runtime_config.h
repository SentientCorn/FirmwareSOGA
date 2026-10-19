#ifndef RUNTIME_CONFIG_H
#define RUNTIME_CONFIG_H

#include <Arduino.h>

typedef struct {
    char     node_id[32];
    char     gh_id[24];
    uint16_t node_num;
    char     wifi_ssid[48];
    char     wifi_pass[48];
    char     mqtt_host[48];
    uint16_t mqtt_port;

    // Filter Prefix / Auto-Discovery untuk 1..N Node VPD dan 1..N Node VMC
    char     vpd_prefix[24];
    char     vmc_prefix[24];

    // Topik MQTT dinamis
    char     topic_sub_sensor_all[80];
    char     topic_sub_command[80];
    char     topic_sub_config[80];
    char     topic_pub_ack[80];
    char     topic_pub_telemetry[80];
} SogaControlConfig_t;

extern SogaControlConfig_t g_RuntimeCfg;

void RuntimeConfig_Init(void);
void RuntimeConfig_Save(void);
void RuntimeConfig_ResetDefault(void);
void RuntimeConfig_RebuildTopics(void);
void RuntimeConfig_Print(void);

// Mengecek apakah paket VPD/VMC ditujukan untuk NodeControl ini (mendukung 1..N node tanpa batas)
bool RuntimeConfig_AcceptSensorPacket(const char *jsonPayload, bool isVmc, char *outNodeId, size_t maxNodeLen, uint16_t *outExplicitIdx);

bool RuntimeConfig_ProcessJSON(const char *jsonLine, bool allowRestart);
void RuntimeConfig_PollSerial(void);
void RuntimeConfig_RunCaptivePortal(uint32_t timeoutMs);

#endif /* RUNTIME_CONFIG_H */
