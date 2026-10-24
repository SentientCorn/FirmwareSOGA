/*
 * ctrl_fertigation.h
 *
 *  Created on: Oct 14, 2026
 *      Author: lenov
 */

#ifndef INC_CTRL_FERTIGATION_H_
#define INC_CTRL_FERTIGATION_H_

#ifndef CTRL_FERTIGATION_H
#define CTRL_FERTIGATION_H

#include "soga_config.h"

#define VPD_CACHE_SIZE          8U       /* Cache LRU Node VPD pada RAM STM32 untuk ticker LCD */
#define VMC_CACHE_SIZE          16U      /* Cache LRU Node VMC pada RAM STM32 untuk carousel LCD */
#define CLUSTER_NODE_TIMEOUT_MS 30000UL  /* 30 detik batas timeout per Node VPD / VMC */

typedef struct {
    uint8_t  is_online;          /* 1 = Online (< 30s), 0 = Offline/Kosong */
    uint16_t node_idx;           /* Nomor urut/slot Node VPD (1..N) */
    float    vpd_kpa;            /* Nilai VPD node ini (kPa) */
    float    temp_c;             /* Suhu udara node ini (C) */
    float    rh_pct;             /* Kelembapan udara node ini (%) */
    uint32_t last_update_tick;   /* Tick FreeRTOS saat paket terakhir diterima */
} VpdNodeData_t;

typedef struct {
    uint8_t  is_online;          /* 1 = Online (< 30s), 0 = Offline/Kosong */
    uint16_t node_idx;           /* Nomor urut/slot Node VMC (1..N) */
    float    probes[5];          /* 5 sensor kelembapan tanah pada Node VMC ini (%) */
    float    avg_moisture;       /* Rata-rata 5 sensor pada Node VMC ini (%) */
    uint32_t last_update_tick;   /* Tick FreeRTOS saat paket terakhir diterima */
    uint32_t rx_count;           /* Counter paket masuk dari Node VMC ini */
} VmcNodeData_t;

typedef struct {
    float         current_vpd;                    /* Rata-rata gabungan dari seluruh Node VPD aktif (1..N) */
    float         current_temp;                   /* Rata-rata suhu gabungan (C) */
    float         current_rh;                     /* Rata-rata RH gabungan (%) */
    uint16_t      vpd_online_count;               /* Jumlah Node VPD aktif di cluster (0..N) */
    VpdNodeData_t vpd_cache[VPD_CACHE_SIZE];      /* Cache LRU Node VPD untuk ticker LCD */

    float         current_moisture;               /* Rata-rata gabungan dari seluruh Node VMC aktif (1..N) */
    float         min_moisture;                   /* Rata-rata zona VMC paling kering di cluster (%) */
    float         vmc_sensors[5];                 /* Probe terakhir yang masuk (kompatibilitas) */
    uint16_t      vmc_online_count;               /* Jumlah Node VMC aktif di cluster (0..N) */
    VmcNodeData_t vmc_cache[VMC_CACHE_SIZE];      /* Cache LRU Node VMC untuk carousel 3-baris LCD */

    float         dynamic_sp;
    float         recipe_air_L;
    float         recipe_nut_a_L;
    float         recipe_nut_b_L;
    float         recipe_out_L;
    uint16_t      dwell_remaining_sec;
    uint32_t      rx_packet_count;
    uint8_t       is_auto_mode;
    uint8_t       flag_manual_air;
    uint8_t       flag_manual_nutrisi;
    uint8_t       latch_dosing_event;
    uint8_t       latch_nutrient_event;
    char          status_mesin[32];
} SogaSystemState_t;

extern SogaSystemState_t g_SysState;

void  Fertigation_Init(void);
float Fertigation_ComputeDynamicSP(float vpd_kpa);
void  Fertigation_UpdateVpdNode(uint16_t node_idx, float vpd, float temp, float rh,
                                bool has_cluster_hdr, float c_vpd, float c_temp, float c_rh,
                                uint16_t c_cnt, uint32_t now_tick);
void  Fertigation_UpdateVmcNode(uint16_t node_idx, const float probes[5], float node_avg,
                                bool has_cluster_hdr, float c_avg, float c_min,
                                uint16_t c_cnt, uint32_t now_tick);
void  Fertigation_RefreshClusterTimeouts(uint32_t now_tick);
float Fertigation_GetMoisturePV(void);      /* Rata-rata atau zona terkering (g_Params.vmc_mode) */
bool  Fertigation_HasMoistureData(void);    /* true jika minimal 1 Node VMC online */
bool  Fertigation_RunCycle(float liter_air, float liter_nut_a, float liter_nut_b, float liter_out_irigasi);

#endif /* CTRL_FERTIGATION_H */

#endif /* INC_CTRL_FERTIGATION_H_ */
