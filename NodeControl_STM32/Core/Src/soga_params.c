/*
 * soga_params.c
 *
 *  Parameter runtime + API kalibrasi NodeControl_STM32 (lihat soga_params.h).
 */

#include "soga_params.h"
#include "drv_sensors.h"
#include "ctrl_fertigation.h"
#include "cmsis_os.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>

SogaParams_t g_Params;

/* ======================== TABEL DESKRIPTOR PARAMETER ======================== */
enum { PT_FLOAT = 0, PT_U32 = 1, PT_U8 = 2 };

typedef struct {
    const char *key;     /* nama kunci JSON                                      */
    uint8_t     type;
    uint8_t     grp;
    uint16_t    off;     /* offset field di SogaParams_t                         */
    float       scale;   /* nilai tersimpan = nilai_user * scale (untuk PT_U32)  */
    float       vmin;    /* batas bawah (satuan user)                            */
    float       vmax;    /* batas atas  (satuan user)                            */
} ParamDesc_t;

#define PD(k, t, g, f, s, lo, hi) { k, t, g, (uint16_t)offsetof(SogaParams_t, f), s, lo, hi }

static const ParamDesc_t s_desc[] = {
    /* --- KALIBRASI --- */
    PD("k_flow1",      PT_FLOAT, PGRP_CALIB,  k_pulse_flow1,      1.0f,    10.0f, 50000.0f),
    PD("k_flow2",      PT_FLOAT, PGRP_CALIB,  k_pulse_flow2,      1.0f,    10.0f, 50000.0f),
    PD("rho_air",      PT_FLOAT, PGRP_CALIB,  rho_air,            1.0f,     0.5f,     2.0f),
    PD("rho_a",        PT_FLOAT, PGRP_CALIB,  rho_nut_a,          1.0f,     0.5f,     2.0f),
    PD("rho_b",        PT_FLOAT, PGRP_CALIB,  rho_nut_b,          1.0f,     0.5f,     2.0f),
    PD("tank_h",       PT_FLOAT, PGRP_CALIB,  tank_height_cm,     1.0f,     5.0f,   400.0f),
    PD("tank_empty",   PT_FLOAT, PGRP_CALIB,  tank_empty_dist_cm, 1.0f,     0.0f,   400.0f),
    PD("tank_area",    PT_FLOAT, PGRP_CALIB,  tank_area_cm2,      1.0f,    10.0f, 200000.0f),
    PD("us_offset",    PT_FLOAT, PGRP_CALIB,  us_offset_cm,       1.0f,   -50.0f,    50.0f),
    PD("us_scale",     PT_FLOAT, PGRP_CALIB,  us_scale,           1.0f,     0.5f,     1.5f),
    PD("kalman_q",     PT_FLOAT, PGRP_CALIB,  kalman_q,           1.0f,  0.0001f,    10.0f),
    PD("kalman_r",     PT_FLOAT, PGRP_CALIB,  kalman_r,           1.0f,  0.0001f,   100.0f),

    /* --- KONTROL --- */
    PD("deadband",     PT_FLOAT, PGRP_CTRL,   deadband_pct,       1.0f,     0.0f,    30.0f),
    PD("sp_base",      PT_FLOAT, PGRP_CTRL,   sp_base_pct,        1.0f,    10.0f,   100.0f),
    PD("sp_gain",      PT_FLOAT, PGRP_CTRL,   sp_vpd_gain,        1.0f,     0.0f,    50.0f),
    PD("sp_min",       PT_FLOAT, PGRP_CTRL,   sp_min_pct,         1.0f,    10.0f,   100.0f),
    PD("sp_max",       PT_FLOAT, PGRP_CTRL,   sp_max_pct,         1.0f,    10.0f,   100.0f),
    PD("dwell_s",      PT_U32,   PGRP_CTRL,   dwell_time_ms,   1000.0f,     0.0f,  7200.0f),
    PD("mix_s",        PT_U32,   PGRP_CTRL,   mixing_circ_ms,  1000.0f,     0.0f,   300.0f),
    PD("valve_ms",     PT_U32,   PGRP_CTRL,   valve_settle_ms,    1.0f,     0.0f,  5000.0f),
    PD("stall_s",      PT_U32,   PGRP_CTRL,   flow_stall_ms,   1000.0f,     1.0f,    60.0f),
    PD("nut_int_min",  PT_U32,   PGRP_CTRL,   nutrient_interval_min, 1.0f,  1.0f,  1440.0f),
    PD("fault_retry_s",PT_U32,   PGRP_CTRL,   fault_retry_s,      1.0f,     5.0f,  3600.0f),
    PD("vmc_mode",     PT_U8,    PGRP_CTRL,   vmc_mode,           1.0f,     0.0f,     1.0f),
    PD("vmc_failsafe", PT_U8,    PGRP_CTRL,   vmc_failsafe,       1.0f,     0.0f,     1.0f),
    PD("auto_boot",    PT_U8,    PGRP_CTRL,   auto_on_boot,       1.0f,     0.0f,     1.0f),

    /* --- RESEP --- */
    PD("vol_air",      PT_FLOAT, PGRP_RECIPE, recipe_air_l,       1.0f,     0.0f,   100.0f),
    PD("vol_a",        PT_FLOAT, PGRP_RECIPE, recipe_nut_a_l,     1.0f,     0.0f,    10.0f),
    PD("vol_b",        PT_FLOAT, PGRP_RECIPE, recipe_nut_b_l,     1.0f,     0.0f,    10.0f),
    PD("vol_out",      PT_FLOAT, PGRP_RECIPE, recipe_out_l,       1.0f,     0.0f,    50.0f),
};
#define DESC_COUNT (sizeof(s_desc) / sizeof(s_desc[0]))

/* ======================== UTILITAS ======================== */
static uint32_t Params_Crc(const SogaParams_t *p) {
    const uint8_t *b = (const uint8_t *)p;
    uint32_t h = 2166136261UL;
    for (size_t i = 0; i < offsetof(SogaParams_t, crc); i++) {
        h ^= b[i];
        h *= 16777619UL;
    }
    return h;
}

static float Desc_Get(const SogaParams_t *p, const ParamDesc_t *d) {
    const uint8_t *base = (const uint8_t *)p + d->off;
    switch (d->type) {
        case PT_FLOAT: return *(const float *)base;
        case PT_U32:   return (float)(*(const uint32_t *)base) / d->scale;
        default:       return (float)(*base);
    }
}

static void Desc_Set(SogaParams_t *p, const ParamDesc_t *d, float user_val) {
    uint8_t *base = (uint8_t *)p + d->off;
    switch (d->type) {
        case PT_FLOAT: *(float *)base = user_val; break;
        case PT_U32:   *(uint32_t *)base = (uint32_t)(user_val * d->scale + 0.5f); break;
        default:       *base = (user_val >= 0.5f) ? 1U : 0U; break;
    }
}

/* Batasi nilai ke min/max tabel dan jaga relasi antar parameter */
static void Params_Sanitize(SogaParams_t *p) {
    for (size_t i = 0; i < DESC_COUNT; i++) {
        float v = Desc_Get(p, &s_desc[i]);
        if (!(v >= s_desc[i].vmin)) v = s_desc[i].vmin;   /* juga menangkap NaN */
        if (v > s_desc[i].vmax)     v = s_desc[i].vmax;
        Desc_Set(p, &s_desc[i], v);
    }
    if (p->sp_min_pct > p->sp_max_pct) {
        float t = p->sp_min_pct; p->sp_min_pct = p->sp_max_pct; p->sp_max_pct = t;
    }
    if (p->tank_empty_dist_cm > p->tank_height_cm) p->tank_empty_dist_cm = p->tank_height_cm;
}

static void Reply(const char *line) {
    App_SendLine(line);
}

/* ======================== DEFAULT, LOAD, SAVE ======================== */
void Params_LoadDefaults(void) {
    memset(&g_Params, 0, sizeof(g_Params));
    g_Params.magic   = SOGA_PARAMS_MAGIC;
    g_Params.version = SOGA_PARAMS_VERSION;
    g_Params.size    = (uint16_t)sizeof(SogaParams_t);

    g_Params.k_pulse_flow1      = K_PULSE_BASE_FLOW1;
    g_Params.k_pulse_flow2      = K_PULSE_BASE_FLOW2;
    g_Params.rho_air            = RHO_AIR;
    g_Params.rho_nut_a          = RHO_NUTRISI_A;
    g_Params.rho_nut_b          = RHO_NUTRISI_B;
    g_Params.tank_height_cm     = TANK_HEIGHT_CM;
    g_Params.tank_empty_dist_cm = TANK_EMPTY_DIST_CM;
    g_Params.tank_area_cm2      = TANK_AREA_CM2;
    g_Params.us_offset_cm       = 0.0f;
    g_Params.us_scale           = 1.0f;
    g_Params.kalman_q           = 0.005f;
    g_Params.kalman_r           = 0.250f;

    g_Params.deadband_pct       = DEADBAND_PCT;
    g_Params.sp_base_pct        = SP_BASE_PCT;
    g_Params.sp_vpd_gain        = SP_VPD_GAIN;
    g_Params.sp_min_pct         = SP_MIN_PCT;
    g_Params.sp_max_pct         = SP_MAX_PCT;
    g_Params.dwell_time_ms      = DWELL_TIME_MS;
    g_Params.mixing_circ_ms     = MIXING_CIRC_TIME_MS;
    g_Params.valve_settle_ms    = VALVE_SETTLE_DELAY_MS;
    g_Params.flow_stall_ms      = FLOW_STALL_TIMEOUT_MS;
    g_Params.nutrient_interval_min = 30U;
    g_Params.fault_retry_s      = 60U;
    g_Params.vmc_mode           = 0U;
    g_Params.vmc_failsafe       = 1U;
    g_Params.auto_on_boot       = 0U;

    g_Params.recipe_air_l       = DEFAULT_RECIPE_AIR_L;
    g_Params.recipe_nut_a_l     = DEFAULT_RECIPE_NUT_A_L;
    g_Params.recipe_nut_b_l     = DEFAULT_RECIPE_NUT_B_L;
    g_Params.recipe_out_l       = DEFAULT_RECIPE_OUT_L;
}

void Params_Init(void) {
    const SogaParams_t *flash = (const SogaParams_t *)SOGA_PARAMS_FLASH_ADDR;

    if (flash->magic == SOGA_PARAMS_MAGIC &&
        flash->version == SOGA_PARAMS_VERSION &&
        flash->size == (uint16_t)sizeof(SogaParams_t) &&
        flash->crc == Params_Crc(flash)) {
        memcpy(&g_Params, flash, sizeof(SogaParams_t));
        Params_Sanitize(&g_Params);
        printf("[PARAMS] Dimuat dari Flash sektor 5.\n");
    } else {
        Params_LoadDefaults();
        printf("[PARAMS] Flash kosong/invalid, memakai default soga_config.h.\n");
    }
    Params_Apply();
}

void Params_Apply(void) {
    g_SysState.recipe_air_L   = g_Params.recipe_air_l;
    g_SysState.recipe_nut_a_L = g_Params.recipe_nut_a_l;
    g_SysState.recipe_nut_b_L = g_Params.recipe_nut_b_l;
    g_SysState.recipe_out_L   = g_Params.recipe_out_l;

    g_TankKalman.q_process_noise = g_Params.kalman_q;
    g_TankKalman.r_meas_noise    = g_Params.kalman_r;
}

static bool Params_IsIdle(void) {
    if (g_DosingProg.is_active) return false;
    return (strcmp(g_SysState.status_mesin, "STANDBY") == 0 ||
            strcmp(g_SysState.status_mesin, "FAULT_FLOW_OR_EMPTY") == 0 ||
            strcmp(g_SysState.status_mesin, "WAIT_ABSORPTION") == 0);
}

bool Params_Save(void) {
    if (!Params_IsIdle()) return false;

    Params_Sanitize(&g_Params);
    g_Params.magic   = SOGA_PARAMS_MAGIC;
    g_Params.version = SOGA_PARAMS_VERSION;
    g_Params.size    = (uint16_t)sizeof(SogaParams_t);
    g_Params.crc     = Params_Crc(&g_Params);

    HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                           FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);

    FLASH_EraseInitTypeDef er;
    er.TypeErase    = FLASH_TYPEERASE_SECTORS;
    er.Banks        = FLASH_BANK_1;
    er.Sector       = FLASH_SECTOR_5;
    er.NbSectors    = 1U;
    er.VoltageRange = FLASH_VOLTAGE_RANGE_3;

    uint32_t sector_err = 0xFFFFFFFFUL;
    bool ok = (HAL_FLASHEx_Erase(&er, &sector_err) == HAL_OK);

    if (ok) {
        const uint32_t *src = (const uint32_t *)&g_Params;
        uint32_t words = (uint32_t)(sizeof(SogaParams_t) / 4U);
        for (uint32_t i = 0; i < words; i++) {
            if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD,
                                  SOGA_PARAMS_FLASH_ADDR + (i * 4UL), src[i]) != HAL_OK) {
                ok = false;
                break;
            }
        }
    }
    HAL_FLASH_Lock();

    if (ok) {
        const SogaParams_t *flash = (const SogaParams_t *)SOGA_PARAMS_FLASH_ADDR;
        ok = (memcmp(flash, &g_Params, sizeof(SogaParams_t)) == 0);
    }
    printf("[PARAMS] Simpan ke Flash: %s\n", ok ? "OK" : "GAGAL");
    return ok;
}

/* ======================== SET / GET (GENERIK) ======================== */
bool Params_ApplyJson(const char *json, uint8_t group_mask) {
    bool changed = false;
    static char rejected[64];
    rejected[0] = '\0';

    for (size_t i = 0; i < DESC_COUNT; i++) {
        const ParamDesc_t *d = &s_desc[i];
        if ((d->grp & group_mask) == 0U) continue;

        float v = 0.0f;
        int   iv = 0;
        bool  got = false;
        if (d->type == PT_U8) {
            got = Json_ParseInt(json, d->key, &iv);
            v   = (float)iv;
        } else {
            got = Json_ParseFloat(json, d->key, &v);
        }
        if (!got) continue;

        if (!(v >= d->vmin) || v > d->vmax) {
            size_t l = strlen(rejected);
            snprintf(rejected + l, sizeof(rejected) - l, "%s%s", l ? "," : "", d->key);
            continue;
        }
        Desc_Set(&g_Params, d, v);
        changed = true;
    }

    if (changed) {
        Params_Sanitize(&g_Params);
        Params_Apply();
    }
    if (rejected[0] != '\0') {
        static char msg[128];
        snprintf(msg, sizeof(msg),
                 "{\"type\":\"params_error\",\"error\":\"out_of_range\",\"keys\":\"%s\"}\n", rejected);
        Reply(msg);
    }
    return changed;
}

static char s_paramBuf[420];

static void Params_Report(uint8_t grp, const char *grp_name) {
    int n = snprintf(s_paramBuf, sizeof(s_paramBuf),
                     "{\"type\":\"params\",\"grp\":\"%s\"", grp_name);
    for (size_t i = 0; i < DESC_COUNT && n > 0 && n < (int)sizeof(s_paramBuf) - 40; i++) {
        const ParamDesc_t *d = &s_desc[i];
        if (d->grp != grp) continue;
        float v = Desc_Get(&g_Params, d);
        if (d->type == PT_U8 || (d->type == PT_U32 && d->scale == 1.0f)) {
            n += snprintf(s_paramBuf + n, sizeof(s_paramBuf) - (size_t)n, ",\"%s\":%ld", d->key, (long)(v + 0.5f));
        } else {
            n += snprintf(s_paramBuf + n, sizeof(s_paramBuf) - (size_t)n, ",\"%s\":%.3f", d->key, v);
        }
    }
    if (n > 0 && n < (int)sizeof(s_paramBuf) - 3) {
        s_paramBuf[n++] = '}';
        s_paramBuf[n++] = '\n';
        s_paramBuf[n]   = '\0';
    }
    Reply(s_paramBuf);
}

static void Params_ReportAll(void) {
    Params_Report(PGRP_CALIB,  "calib");
    osDelay(30);
    Params_Report(PGRP_CTRL,   "ctrl");
    osDelay(30);
    Params_Report(PGRP_RECIPE, "recipe");
}

static void ReplyResult(const char *cmd, bool ok, const char *note, bool saved) {
    static char msg[160];
    snprintf(msg, sizeof(msg),
             "{\"type\":\"cal_result\",\"cmd\":\"%s\",\"ok\":%d,\"saved\":%d,\"note\":\"%s\"}\n",
             cmd, ok ? 1 : 0, saved ? 1 : 0, note);
    Reply(msg);
}

/* ======================== KALIBRASI ======================== */
static uint32_t s_calFlowStart[3];
static uint8_t  s_calFlowActive[3];

static bool Cmd_CalFlow(const char *json) {
    int flow = 0;
    char action[10] = {0};
    if (!Json_ParseInt(json, "flow", &flow) || (flow != 1 && flow != 2) ||
        !Json_ParseString(json, "action", action, sizeof(action))) {
        ReplyResult("cal_flow", false, "gunakan flow=1|2 dan action=start|finish", false);
        return true;
    }

    volatile uint32_t *cnt = (flow == 1) ? &g_flow1_pulses : &g_flow2_pulses;

    if (strcmp(action, "start") == 0) {
        s_calFlowStart[flow]  = *cnt;
        s_calFlowActive[flow] = 1U;
        ReplyResult("cal_flow", true, "pulsa dicatat, alirkan volume yang diketahui lalu kirim action=finish", false);
        return true;
    }

    if (strcmp(action, "finish") == 0) {
        float liters = 0.0f;
        if (!s_calFlowActive[flow]) {
            ReplyResult("cal_flow", false, "kirim action=start dulu", false);
            return true;
        }
        if (!Json_ParseFloat(json, "liters", &liters) || liters < 0.05f) {
            ReplyResult("cal_flow", false, "liters (volume terukur) wajib dan >= 0.05", false);
            return true;
        }
        uint32_t delta = *cnt - s_calFlowStart[flow];
        s_calFlowActive[flow] = 0U;
        if (delta < 10U) {
            ReplyResult("cal_flow", false, "pulsa terlalu sedikit (<10), cek sensor/aliran", false);
            return true;
        }

        float k = (float)delta / liters;                 /* pulsa per liter */
        if (flow == 1) k /= g_Params.rho_air;            /* basis FLOW1 dikalibrasi dengan air */
        if (k < 10.0f || k > 50000.0f) {
            ReplyResult("cal_flow", false, "hasil k di luar batas wajar", false);
            return true;
        }
        if (flow == 1) g_Params.k_pulse_flow1 = k; else g_Params.k_pulse_flow2 = k;
        Params_Apply();
        bool saved = Params_Save();

        static char msg[160];
        snprintf(msg, sizeof(msg),
                 "{\"type\":\"cal_result\",\"cmd\":\"cal_flow\",\"ok\":1,\"flow\":%d,\"pulses\":%lu,\"k\":%.2f,\"saved\":%d}\n",
                 flow, (unsigned long)delta, k, saved ? 1 : 0);
        Reply(msg);
        return true;
    }

    ReplyResult("cal_flow", false, "action harus start atau finish", false);
    return true;
}

/* Rata-rata beberapa pembacaan ultrasonik. corrected=false -> nilai mentah sensor. */
static bool ReadUsAverage(bool corrected, float *out) {
    float sum = 0.0f;
    int ok = 0;
    for (int i = 0; i < 8; i++) {
        float d = corrected ? Sensors_ReadUltrasonicCM() : Sensors_ReadUltrasonicRawCM();
        if (d > 0.0f) { sum += d; ok++; }
        osDelay(60);
    }
    if (ok < 4) return false;
    *out = sum / (float)ok;
    return true;
}

static bool Cmd_CalUs(const char *json) {
    static float p1_raw = 0.0f, p1_act = 0.0f;
    static uint8_t p1_set = 0U;

    float actual = 0.0f;
    if (!Json_ParseFloat(json, "actual_cm", &actual) || actual < 1.0f || actual > 400.0f) {
        ReplyResult("cal_us", false, "actual_cm (jarak sebenarnya, cm) wajib 1..400", false);
        return true;
    }
    float raw = 0.0f;
    if (!ReadUsAverage(false, &raw)) {
        ReplyResult("cal_us", false, "sensor ultrasonik tidak membaca (echo timeout)", false);
        return true;
    }

    int point = 0;
    Json_ParseInt(json, "point", &point);

    if (point == 1) {
        p1_raw = raw; p1_act = actual; p1_set = 1U;
        static char m[128];
        snprintf(m, sizeof(m), "{\"type\":\"cal_result\",\"cmd\":\"cal_us\",\"ok\":1,\"point\":1,\"raw\":%.2f}\n", raw);
        Reply(m);
        return true;
    }

    if (point == 2) {
        if (!p1_set) {
            ReplyResult("cal_us", false, "kirim point=1 dulu", false);
            return true;
        }
        float dr = raw - p1_raw;
        if (dr > -1.0f && dr < 1.0f) {
            ReplyResult("cal_us", false, "jarak kedua titik terlalu dekat (>= 5 cm disarankan)", false);
            return true;
        }
        float scale  = (actual - p1_act) / dr;
        float offset = p1_act - p1_raw * scale;
        if (scale < 0.5f || scale > 1.5f || offset < -50.0f || offset > 50.0f) {
            ReplyResult("cal_us", false, "hasil di luar batas wajar, ulangi pengukuran", false);
            return true;
        }
        g_Params.us_scale     = scale;
        g_Params.us_offset_cm = offset;
        p1_set = 0U;
    } else {
        /* 1 titik: pertahankan scale, hitung offset saja */
        float offset = actual - raw * g_Params.us_scale;
        if (offset < -50.0f || offset > 50.0f) {
            ReplyResult("cal_us", false, "offset di luar batas wajar (cek posisi sensor)", false);
            return true;
        }
        g_Params.us_offset_cm = offset;
    }

    Params_Apply();
    bool saved = Params_Save();
    static char msg[160];
    snprintf(msg, sizeof(msg),
             "{\"type\":\"cal_result\",\"cmd\":\"cal_us\",\"ok\":1,\"us_scale\":%.4f,\"us_offset\":%.2f,\"saved\":%d}\n",
             g_Params.us_scale, g_Params.us_offset_cm, saved ? 1 : 0);
    Reply(msg);
    return true;
}

static bool Cmd_CalTank(const char *json) {
    char action[10] = {0};
    if (!Json_ParseString(json, "action", action, sizeof(action))) {
        ReplyResult("cal_tank", false, "action harus bottom atau empty", false);
        return true;
    }
    float d = 0.0f;
    if (!ReadUsAverage(true, &d)) {
        ReplyResult("cal_tank", false, "sensor ultrasonik tidak membaca", false);
        return true;
    }

    if (strcmp(action, "bottom") == 0) {
        /* Tandon KOSONG: jarak terbaca = tinggi tandon. Margin 'dianggap kosong' dipertahankan. */
        float margin = g_Params.tank_height_cm - g_Params.tank_empty_dist_cm;
        if (margin < 0.5f) margin = 0.5f;
        if (d < 5.0f || d > 400.0f) {
            ReplyResult("cal_tank", false, "jarak di luar 5..400 cm", false);
            return true;
        }
        g_Params.tank_height_cm     = d;
        g_Params.tank_empty_dist_cm = (d > margin) ? (d - margin) : 0.0f;
    } else if (strcmp(action, "empty") == 0) {
        if (d > g_Params.tank_height_cm) d = g_Params.tank_height_cm;
        g_Params.tank_empty_dist_cm = d;
    } else {
        ReplyResult("cal_tank", false, "action harus bottom atau empty", false);
        return true;
    }

    Params_Apply();
    bool saved = Params_Save();
    static char msg[160];
    snprintf(msg, sizeof(msg),
             "{\"type\":\"cal_result\",\"cmd\":\"cal_tank\",\"ok\":1,\"tank_h\":%.2f,\"tank_empty\":%.2f,\"saved\":%d}\n",
             g_Params.tank_height_cm, g_Params.tank_empty_dist_cm, saved ? 1 : 0);
    Reply(msg);
    return true;
}

/* ======================== DISPATCH PERINTAH ======================== */
bool Params_HandleCommand(const char *json) {
    char cmd[16] = {0};
    if (!Json_ParseString(json, "cmd", cmd, sizeof(cmd))) return false;

    if (strcmp(cmd, "get_params") == 0) {
        Params_ReportAll();
        return true;
    }

    if (strcmp(cmd, "set_param") == 0) {
        bool changed = Params_ApplyJson(json, PGRP_ALL);
        int  save = 0;
        Json_ParseInt(json, "save", &save);
        bool saved = false;
        if (changed && save) {
            saved = Params_Save();
        }
        ReplyResult("set_param", changed, (changed && save && !saved) ? "diterapkan, tetapi simpan gagal/sibuk" :
                                          (changed ? "diterapkan" : "tidak ada kunci valid"), saved);
        if (changed) Params_ReportAll();
        return true;
    }

    if (strcmp(cmd, "save_params") == 0) {
        bool saved = Params_Save();
        ReplyResult("save_params", saved, saved ? "tersimpan di Flash" : "gagal/sibuk (mesin sedang bekerja)", saved);
        return true;
    }

    if (strcmp(cmd, "reset_params") == 0) {
        Params_LoadDefaults();
        Params_Apply();
        bool saved = Params_Save();
        ReplyResult("reset_params", true, "kembali ke default soga_config.h", saved);
        Params_ReportAll();
        return true;
    }

    if (strcmp(cmd, "cal_flow") == 0) return Cmd_CalFlow(json);
    if (strcmp(cmd, "cal_us")   == 0) return Cmd_CalUs(json);
    if (strcmp(cmd, "cal_tank") == 0) return Cmd_CalTank(json);

    return false;
}
