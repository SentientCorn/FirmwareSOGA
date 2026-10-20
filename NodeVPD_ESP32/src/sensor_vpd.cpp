#include "sensor_vpd.h"
#include "config.h"
#include "runtime_config.h"
#include <DHT.h>
#include <math.h>

static DHT      s_dht(DHT_DATA_PIN, DHT_SENSOR_TYPE);
static bool     s_firstSample = true;
static float    s_emaTemp     = 28.0f;
static float    s_emaHum      = 70.0f;
static uint32_t s_okCount     = 0;
static uint32_t s_errCount    = 0;

/* Menghitung SVP (kPa) dengan persamaan Tetens */
static float ComputeSVP_kPa(float temp_c) {
    return 0.61078f * expf((17.27f * temp_c) / (temp_c + 237.3f));
}

void SensorVPD_Init(void) {
    s_dht.begin();
}

bool SensorVPD_Sample(VpdMetrics_t *outMetrics) {
    float rawTemp = s_dht.readTemperature();
    float rawHum  = s_dht.readHumidity();

    // Validasi NaN dan rentang fisik wajar
    if (isnan(rawTemp) || isnan(rawHum) ||
        rawTemp < -10.0f || rawTemp > 70.0f ||
        rawHum  < 0.0f   || rawHum  > 100.0f) {
        s_errCount++;
        outMetrics->is_valid       = false;
        outMetrics->read_ok_count  = s_okCount;
        outMetrics->read_err_count = s_errCount;
        return false;
    }

    // Exponential Moving Average (EMA: 70% nilai lama + 30% sampel baru)
    if (s_firstSample) {
        s_emaTemp     = rawTemp;
        s_emaHum      = rawHum;
        s_firstSample = false;
    } else {
        s_emaTemp = (0.70f * s_emaTemp) + (0.30f * rawTemp);
        s_emaHum  = (0.70f * s_emaHum)  + (0.30f * rawHum);
    }

    float svp = ComputeSVP_kPa(s_emaTemp);
    float vpd = svp * (1.0f - (s_emaHum / 100.0f));
    if (vpd < 0.0f) vpd = 0.0f;

    outMetrics->temp_c         = s_emaTemp;
    outMetrics->humidity_pct   = s_emaHum;
    outMetrics->svp_kpa        = svp;
    outMetrics->vpd_kpa        = vpd;
    outMetrics->is_valid       = true;
    outMetrics->read_ok_count  = ++s_okCount;
    outMetrics->read_err_count = s_errCount;

    return true;
}

void SensorVPD_BuildJSON(const VpdMetrics_t *m, char *outJson, size_t maxLen) {
    snprintf(outJson, maxLen,
             "{\"type\":\"telemetry\",\"node\":\"%s\",\"target_ctrl\":\"%s\","
             "\"temp\":%.2f,\"humidity\":%.2f,\"svp\":%.2f,\"vpd\":%.2f,"
             "\"ok\":%lu,\"err\":%lu}",
             g_RuntimeCfg.node_id,
             g_RuntimeCfg.target_ctrl,
             m->temp_c, m->humidity_pct, m->svp_kpa, m->vpd_kpa,
             (unsigned long)m->read_ok_count,
             (unsigned long)m->read_err_count);
}