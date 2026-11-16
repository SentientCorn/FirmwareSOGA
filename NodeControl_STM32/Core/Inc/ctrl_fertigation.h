#ifndef INC_CTRL_FERTIGATION_H_
#define INC_CTRL_FERTIGATION_H_

#ifndef CTRL_FERTIGATION_H
#define CTRL_FERTIGATION_H

#include "soga_config.h"

#define VPD_CACHE_SIZE          8U
#define VMC_CACHE_SIZE          16U
#define CLUSTER_NODE_TIMEOUT_MS 420000UL

typedef struct {
    uint8_t  is_online;
    uint16_t node_idx;
    float    vpd_kpa;
    float    temp_c;
    float    rh_pct;
    uint32_t last_update_tick;
} VpdNodeData_t;

typedef struct {
    uint8_t  is_online;
    uint16_t node_idx;
    float    probes[5];
    float    avg_moisture;
    uint32_t last_update_tick;
    uint32_t rx_count;
} VmcNodeData_t;

typedef struct {
    float         current_vpd;
    float         current_temp;
    float         current_rh;
    uint16_t      vpd_online_count;
    VpdNodeData_t vpd_cache[VPD_CACHE_SIZE];

    float         current_moisture;
    float         min_moisture;
    float         vmc_sensors[5];
    uint16_t      vmc_online_count;
    VmcNodeData_t vmc_cache[VMC_CACHE_SIZE];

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
float Fertigation_CalcWaterVolume(float error_pct);
void  Fertigation_UpdateVpdNode(uint16_t node_idx, float vpd, float temp, float rh,
                                bool has_cluster_hdr, float c_vpd, float c_temp, float c_rh,
                                uint16_t c_cnt, uint32_t now_tick);
void  Fertigation_UpdateVmcNode(uint16_t node_idx, const float probes[5], float node_avg,
                                bool has_cluster_hdr, float c_avg, float c_min,
                                uint16_t c_cnt, uint32_t now_tick);
void  Fertigation_RefreshClusterTimeouts(uint32_t now_tick);
float Fertigation_GetMoisturePV(void);
bool  Fertigation_HasMoistureData(void);
bool  Fertigation_RunCycle(float liter_air, float liter_nut_a, float liter_nut_b, float liter_out_irigasi);

#endif /* CTRL_FERTIGATION_H */

#endif /* INC_CTRL_FERTIGATION_H_ */
