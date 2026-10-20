#ifndef SENSOR_VPD_H
#define SENSOR_VPD_H

#include <Arduino.h>

typedef struct {
    float    temp_c;         // Suhu Udara (°C)
    float    humidity_pct;   // Kelembapan Udara Relatif (%)
    float    svp_kpa;        // Saturation Vapor Pressure (kPa)
    float    vpd_kpa;        // Vapor Pressure Deficit (kPa)
    bool     is_valid;       // Status kesehatan pembacaan sensor
    uint32_t read_ok_count;
    uint32_t read_err_count;
} VpdMetrics_t;

void SensorVPD_Init(void);
bool SensorVPD_Sample(VpdMetrics_t *outMetrics);
void SensorVPD_BuildJSON(const VpdMetrics_t *metrics, char *outJson, size_t maxLen);

#endif /* SENSOR_VPD_H */