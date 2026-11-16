#ifndef INC_SOGA_PARAMS_H_
#define INC_SOGA_PARAMS_H_

#include "soga_config.h"

#define SOGA_PARAMS_MAGIC      0x50474F53UL
#define SOGA_PARAMS_VERSION    3U
#define SOGA_PARAMS_FLASH_ADDR 0x08020000UL

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;

    /* Laju alir per jalur (Liter/detik) */
    float rate_air_lps;
    float rate_nut_a_lps;
    float rate_nut_b_lps;
    float rate_out_lps;

    /* Tandon & ultrasonik */
    float tank_height_cm;
    float tank_empty_dist_cm;
    float tank_area_cm2;
    float us_offset_cm;
    float us_scale;
    float kalman_q;
    float kalman_r;

    /* Kontrol */
    float deadband_pct;
    float sp_base_pct;
    float sp_vpd_gain;
    float sp_min_pct;
    float sp_max_pct;
    uint32_t dwell_time_ms;
    uint32_t mixing_circ_ms;
    uint32_t valve_settle_ms;
    uint32_t dose_timeout_ms;
    uint32_t nutrient_interval_min;
    uint32_t fault_retry_s;
    uint8_t  vmc_mode;
    uint8_t  vmc_failsafe;
    uint8_t  auto_on_boot;
    uint8_t  reserved;

    /* Resep & kalibrasi kebutuhan lahan */
    float recipe_air_l;
    float recipe_nut_a_l;
    float recipe_nut_b_l;
    float recipe_out_l;
    float liter_per_pct;

    uint32_t crc;
} SogaParams_t;

extern SogaParams_t g_Params;

#define PGRP_CALIB    0x01U
#define PGRP_CTRL     0x02U
#define PGRP_RECIPE   0x04U
#define PGRP_ALL      0x07U

void Params_Init(void);
void Params_LoadDefaults(void);
void Params_Apply(void);
bool Params_Save(void);
bool Params_HandleCommand(const char *json);
bool Params_ApplyJson(const char *json, uint8_t group_mask);

const char *Json_FindValuePtr(const char *json, const char *key);
bool Json_ParseFloat(const char *json, const char *key, float *out_val);
bool Json_ParseInt(const char *json, const char *key, int *out_val);
bool Json_ParseString(const char *json, const char *key, char *out, size_t max_len);

void App_SendLine(const char *line);

#endif /* INC_SOGA_PARAMS_H_ */
