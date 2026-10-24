/*
 * ctrl_fertigation.c
 *
 *  Created on: Oct 14, 2026
 *      Author: lenov
 */

#include "ctrl_fertigation.h"
#include "soga_params.h"
#include "drv_actuator.h"
#include "drv_sensors.h"
#include "cmsis_os.h"
#include <stdio.h>
#include <string.h>

SogaSystemState_t g_SysState = {
    .current_vpd          = 1.0f,
    .current_temp         = 28.0f,
    .current_rh           = 70.0f,
    .vpd_online_count     = 0U,
    .vpd_cache            = {{0}},
    .current_moisture     = 100.0f,
    .min_moisture         = 100.0f,
    .vmc_sensors          = {100.0f, 100.0f, 100.0f, 100.0f, 100.0f},
    .vmc_online_count     = 0U,
    .vmc_cache            = {{0}},
    .dynamic_sp           = SP_BASE_PCT,
    .recipe_air_L         = DEFAULT_RECIPE_AIR_L,
    .recipe_nut_a_L       = DEFAULT_RECIPE_NUT_A_L,
    .recipe_nut_b_L       = DEFAULT_RECIPE_NUT_B_L,
    .recipe_out_L         = DEFAULT_RECIPE_OUT_L,
    .dwell_remaining_sec  = 0,
    .rx_packet_count      = 0,
    .is_auto_mode         = 0,
    .flag_manual_air      = 0,
    .flag_manual_nutrisi  = 0,
    .latch_dosing_event   = 0,
    .latch_nutrient_event = 0,
    .status_mesin         = "STANDBY"
};

void Fertigation_Init(void) {
    strcpy(g_SysState.status_mesin, "STANDBY");
}

float Fertigation_ComputeDynamicSP(float vpd_kpa) {
    float sp = g_Params.sp_base_pct + (g_Params.sp_vpd_gain * vpd_kpa);
    if (sp < g_Params.sp_min_pct) sp = g_Params.sp_min_pct;
    if (sp > g_Params.sp_max_pct) sp = g_Params.sp_max_pct;
    return sp;
}

float Fertigation_GetMoisturePV(void) {
    return (g_Params.vmc_mode == 1U) ? g_SysState.min_moisture : g_SysState.current_moisture;
}

bool Fertigation_HasMoistureData(void) {
    return (g_SysState.vmc_online_count > 0U);
}

void Fertigation_RefreshClusterTimeouts(uint32_t now_tick) {
    /* 1. Evaluasi timeout 30 detik pada cache Node VPD */
    float    sum_vpd   = 0.0f;
    float    sum_temp  = 0.0f;
    float    sum_rh    = 0.0f;
    uint16_t vpd_cnt   = 0U;
    bool     vpd_exp   = false;

    for (uint8_t i = 0U; i < VPD_CACHE_SIZE; i++) {
        if (g_SysState.vpd_cache[i].is_online) {
            if ((now_tick - g_SysState.vpd_cache[i].last_update_tick) > CLUSTER_NODE_TIMEOUT_MS) {
                g_SysState.vpd_cache[i].is_online = 0U;
                vpd_exp = true;
            } else {
                sum_vpd  += g_SysState.vpd_cache[i].vpd_kpa;
                sum_temp += g_SysState.vpd_cache[i].temp_c;
                sum_rh   += g_SysState.vpd_cache[i].rh_pct;
                vpd_cnt++;
            }
        }
    }

    if (vpd_exp || g_SysState.vpd_online_count < vpd_cnt || vpd_cnt == 0U) {
        g_SysState.vpd_online_count = vpd_cnt;
        if (vpd_cnt > 0U) {
            g_SysState.current_vpd  = sum_vpd / (float)vpd_cnt;
            g_SysState.current_temp = sum_temp / (float)vpd_cnt;
            g_SysState.current_rh   = sum_rh / (float)vpd_cnt;
        }
    }

    /* 2. Evaluasi timeout 30 detik pada cache Node VMC */
    float    sum_moist = 0.0f;
    float    min_moist = 100.0f;
    uint16_t vmc_cnt   = 0U;
    bool     vmc_exp   = false;

    for (uint8_t i = 0U; i < VMC_CACHE_SIZE; i++) {
        if (g_SysState.vmc_cache[i].is_online) {
            if ((now_tick - g_SysState.vmc_cache[i].last_update_tick) > CLUSTER_NODE_TIMEOUT_MS) {
                g_SysState.vmc_cache[i].is_online = 0U;
                vmc_exp = true;
            } else {
                float m = g_SysState.vmc_cache[i].avg_moisture;
                sum_moist += m;
                if (vmc_cnt == 0U || m < min_moist) {
                    min_moist = m;
                }
                vmc_cnt++;
            }
        }
    }

    if (vmc_exp || g_SysState.vmc_online_count < vmc_cnt || vmc_cnt == 0U) {
        g_SysState.vmc_online_count = vmc_cnt;
        if (vmc_cnt > 0U) {
            g_SysState.current_moisture = sum_moist / (float)vmc_cnt;
            g_SysState.min_moisture     = min_moist;
        }
    }
}

void Fertigation_UpdateVpdNode(uint16_t node_idx, float vpd, float temp, float rh,
                               bool has_cluster_hdr, float c_vpd, float c_temp, float c_rh,
                               uint16_t c_cnt, uint32_t now_tick) {
    if (node_idx == 0U) node_idx = 1U;

    int target = -1;
    for (uint8_t i = 0U; i < VPD_CACHE_SIZE; i++) {
        if (g_SysState.vpd_cache[i].is_online && g_SysState.vpd_cache[i].node_idx == node_idx) {
            target = (int)i;
            break;
        }
    }
    if (target < 0) {
        for (uint8_t i = 0U; i < VPD_CACHE_SIZE; i++) {
            if (!g_SysState.vpd_cache[i].is_online) {
                target = (int)i;
                break;
            }
        }
    }
    if (target < 0) {
        /* Eviksi LRU (slot dengan paket paling lama) */
        uint32_t oldest_age = 0UL;
        target = 0;
        for (uint8_t i = 0U; i < VPD_CACHE_SIZE; i++) {
            uint32_t age = now_tick - g_SysState.vpd_cache[i].last_update_tick;
            if (age >= oldest_age) {
                oldest_age = age;
                target = (int)i;
            }
        }
    }

    g_SysState.vpd_cache[target].is_online        = 1U;
    g_SysState.vpd_cache[target].node_idx         = node_idx;
    g_SysState.vpd_cache[target].vpd_kpa          = vpd;
    g_SysState.vpd_cache[target].temp_c           = temp;
    g_SysState.vpd_cache[target].rh_pct           = rh;
    g_SysState.vpd_cache[target].last_update_tick = now_tick;

    Fertigation_RefreshClusterTimeouts(now_tick);

    if (has_cluster_hdr && c_cnt > 0U) {
        g_SysState.current_vpd      = c_vpd;
        g_SysState.current_temp     = c_temp;
        g_SysState.current_rh       = c_rh;
        g_SysState.vpd_online_count = c_cnt;
    }
}

void Fertigation_UpdateVmcNode(uint16_t node_idx, const float probes[5], float node_avg,
                               bool has_cluster_hdr, float c_avg, float c_min,
                               uint16_t c_cnt, uint32_t now_tick) {
    if (node_idx == 0U) node_idx = 1U;

    for (uint8_t i = 0U; i < 5U; i++) {
        g_SysState.vmc_sensors[i] = probes[i];
    }

    int target = -1;
    for (uint8_t i = 0U; i < VMC_CACHE_SIZE; i++) {
        if (g_SysState.vmc_cache[i].is_online && g_SysState.vmc_cache[i].node_idx == node_idx) {
            target = (int)i;
            break;
        }
    }
    if (target < 0) {
        for (uint8_t i = 0U; i < VMC_CACHE_SIZE; i++) {
            if (!g_SysState.vmc_cache[i].is_online) {
                target = (int)i;
                break;
            }
        }
    }
    if (target < 0) {
        /* Eviksi LRU (slot dengan paket paling lama) */
        uint32_t oldest_age = 0UL;
        target = 0;
        for (uint8_t i = 0U; i < VMC_CACHE_SIZE; i++) {
            uint32_t age = now_tick - g_SysState.vmc_cache[i].last_update_tick;
            if (age >= oldest_age) {
                oldest_age = age;
                target = (int)i;
            }
        }
    }

    for (uint8_t i = 0U; i < 5U; i++) {
        g_SysState.vmc_cache[target].probes[i] = probes[i];
    }
    g_SysState.vmc_cache[target].is_online        = 1U;
    g_SysState.vmc_cache[target].node_idx         = node_idx;
    g_SysState.vmc_cache[target].avg_moisture     = node_avg;
    g_SysState.vmc_cache[target].last_update_tick = now_tick;
    g_SysState.vmc_cache[target].rx_count++;

    Fertigation_RefreshClusterTimeouts(now_tick);

    if (has_cluster_hdr && c_cnt > 0U) {
        g_SysState.current_moisture = c_avg;
        g_SysState.min_moisture     = c_min;
        g_SysState.vmc_online_count = c_cnt;
    }
}

bool Fertigation_RunCycle(float liter_air, float liter_nut_a, float liter_nut_b, float liter_out_irigasi) {
    Actuator_SetRGB(0, 0, 1); // Biru: Sedang beroperasi

    /* 1. Takar Air Baku (RLY1) melewati FLOW1 */
    if (liter_air > 0.0f) {
        strcpy(g_SysState.status_mesin, "DOSING_AIR_BAKU");
        Actuator_SetInletValve(1, 0, 0);
        bool ok = Sensors_DoseFluid(FLUID_WATER, liter_air);
        Actuator_SetInletValve(0, 0, 0);
        Sensors_UpdateTankKalman(FLUID_WATER);
        if (!ok) goto fault_abort;
    }

    /* 2. Takar Nutrisi A (RLY2) melewati FLOW1 */
    if (liter_nut_a > 0.0f) {
        strcpy(g_SysState.status_mesin, "DOSING_NUTRISI_A");
        Actuator_SetInletValve(0, 1, 0);
        bool ok = Sensors_DoseFluid(FLUID_NUTRIENT_A, liter_nut_a);
        Actuator_SetInletValve(0, 0, 0);
        Sensors_UpdateTankKalman(FLUID_NUTRIENT_A);
        if (!ok) goto fault_abort;
    }

    /* 3. Takar Nutrisi B (RLY3) melewati FLOW1 */
    if (liter_nut_b > 0.0f) {
        strcpy(g_SysState.status_mesin, "DOSING_NUTRISI_B");
        Actuator_SetInletValve(0, 0, 1);
        bool ok = Sensors_DoseFluid(FLUID_NUTRIENT_B, liter_nut_b);
        Actuator_SetInletValve(0, 0, 0);
        Sensors_UpdateTankKalman(FLUID_NUTRIENT_B);
        if (!ok) goto fault_abort;
    }

    /* 4. Sirkulasi Homogenisasi Tanpa Aduk Manual (RLY5 + Pompa RLY6) */
    if (liter_nut_a > 0.0f || liter_nut_b > 0.0f) {
        strcpy(g_SysState.status_mesin, "MIXING_CIRCULATION");
        printf("[MIXING] Sirkulasi homogenisasi selama %lu ms...\n", g_Params.mixing_circ_ms);
        Actuator_StartMixingCirculation();
        osDelay(g_Params.mixing_circ_ms);
        Actuator_StopPumpSafe();
    }

    /* 5. Distribusi Irigasi ke Lahan (RLY4 + Pompa RLY6 melewati FLOW2) */
    if (liter_out_irigasi > 0.0f) {
        if (Sensors_IsTankEmpty()) {
            printf("[SAFETY] Tandon Mixing kosong! Batalkan penyiraman.\n");
            goto fault_abort;
        }
        strcpy(g_SysState.status_mesin, "DISTRIBUSI_LAHAN");
        Actuator_StartIrrigationPump();
        bool ok = Sensors_DoseFluid(FLUID_IRRIGATION_MIX, liter_out_irigasi);
        Actuator_StopPumpSafe();
        Sensors_UpdateTankKalman(FLUID_IRRIGATION_MIX);
        if (!ok) goto fault_abort;
    }

    Actuator_SetRGB(0, 1, 0); // Hijau: Sukses & Kembali Normal
    return true;

fault_abort:
    Actuator_StopAll();
    Actuator_SetRGB(1, 0, 0); // Merah: Terjadi Error / Aliran Mampet
    strcpy(g_SysState.status_mesin, "FAULT_FLOW_OR_EMPTY");
    return false;
}
