/*
 * soga_params.h
 *
 *  Parameter runtime NodeControl_STM32 (kalibrasi & kontrol) yang dapat diubah
 *  TANPA flash ulang firmware. Disimpan di Flash sektor 5 (0x08020000).
 *
 *  Nilai default tetap berasal dari soga_config.h (#define ...).
 *  API perintah JSON (lewat USART2 dari ESP32 / MQTT command / USB Serial ESP32):
 *     {"cmd":"get_params"}
 *     {"cmd":"set_param","deadband":4,"dwell_s":600,"save":1}
 *     {"cmd":"save_params"}   {"cmd":"reset_params"}
 *     {"cmd":"cal_flow","flow":2,"action":"start"} ... {"cmd":"cal_flow","flow":2,"action":"finish","liters":1.8}
 *     {"cmd":"cal_us","actual_cm":15.0}              (1 titik -> offset)
 *     {"cmd":"cal_us","point":1,"actual_cm":5.0} + {"cmd":"cal_us","point":2,"actual_cm":25.0}  (2 titik -> scale+offset)
 *     {"cmd":"cal_tank","action":"bottom"}           (tandon kosong -> tinggi tandon)
 *     {"cmd":"cal_tank","action":"empty"}            (level yang dianggap kosong)
 */

#ifndef INC_SOGA_PARAMS_H_
#define INC_SOGA_PARAMS_H_

#include "soga_config.h"

#define SOGA_PARAMS_MAGIC     0x50474F53UL   /* "SOGP" */
#define SOGA_PARAMS_VERSION   1U
#define SOGA_PARAMS_FLASH_ADDR 0x08020000UL  /* Awal Sektor 5 (128 KB) */

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;

    /* --- Kalibrasi flow & fluida --- */
    float k_pulse_flow1;      /* pulsa/L FLOW1 (inlet)            */
    float k_pulse_flow2;      /* pulsa/L FLOW2 (irigasi)          */
    float rho_air;
    float rho_nut_a;
    float rho_nut_b;

    /* --- Tandon & ultrasonik --- */
    float tank_height_cm;     /* jarak sensor -> dasar tandon      */
    float tank_empty_dist_cm; /* jarak >= nilai ini = kosong       */
    float tank_area_cm2;
    float us_offset_cm;       /* koreksi ultrasonik: d = raw*scale + offset */
    float us_scale;
    float kalman_q;
    float kalman_r;

    /* --- Kontrol --- */
    float deadband_pct;
    float sp_base_pct;
    float sp_vpd_gain;
    float sp_min_pct;
    float sp_max_pct;
    uint32_t dwell_time_ms;
    uint32_t mixing_circ_ms;
    uint32_t valve_settle_ms;
    uint32_t flow_stall_ms;
    uint32_t nutrient_interval_min; /* interval pupuk (menit), 1..1440 */
    uint32_t fault_retry_s;         /* jeda coba ulang otomatis setelah FAULT (detik) */
    uint8_t  vmc_mode;              /* 0 = rata-rata semua zona, 1 = zona terkering */
    uint8_t  vmc_failsafe;          /* 1 = tidak menyiram otomatis jika tidak ada VMC online */
    uint8_t  auto_on_boot;          /* 1 = mode AUTO aktif setelah reset */
    uint8_t  reserved;

    /* --- Resep --- */
    float recipe_air_l;
    float recipe_nut_a_l;
    float recipe_nut_b_l;
    float recipe_out_l;

    uint32_t crc;
} SogaParams_t;

extern SogaParams_t g_Params;

/* Bitmask grup parameter */
#define PGRP_CALIB    0x01U
#define PGRP_CTRL     0x02U
#define PGRP_RECIPE   0x04U
#define PGRP_ALL      0x07U

void Params_Init(void);                   /* Muat dari Flash (atau default) lalu Params_Apply() */
void Params_LoadDefaults(void);
void Params_Apply(void);                  /* Salin ke state runtime (resep, Kalman) */
bool Params_Save(void);                   /* Tulis ke Flash sektor 5 (mem-block ~1-2 detik) */
bool Params_HandleCommand(const char *json); /* true jika JSON adalah perintah params/kalibrasi */
bool Params_ApplyJson(const char *json, uint8_t group_mask); /* true jika ada kunci yang berubah */

/* Helper JSON (didefinisikan di app_rtos.c) */
const char *Json_FindValuePtr(const char *json, const char *key);
bool Json_ParseFloat(const char *json, const char *key, float *out_val);
bool Json_ParseInt(const char *json, const char *key, int *out_val);
bool Json_ParseString(const char *json, const char *key, char *out, size_t max_len);

/* Kirim satu baris JSON ke ESP32 (USART2) - didefinisikan di app_rtos.c */
void App_SendLine(const char *line);

#endif /* INC_SOGA_PARAMS_H_ */

