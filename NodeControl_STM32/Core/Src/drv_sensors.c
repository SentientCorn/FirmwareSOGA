#include "drv_sensors.h"
#include "soga_params.h"
#include "cmsis_os.h"
#include <stdio.h>
#include <string.h>

DosingProgress_t g_DosingProg = {
    .is_active      = 0,
    .fluid_type     = 0,
    .target_liters  = 0.0f,
    .current_liters = 0.0f
};

TankKalman_t g_TankKalman = {
    .volume_est_liters = 5.0f,
    .distance_raw_cm   = 15.0f,
    .p_cov             = 1.0f,
    .q_process_noise   = 0.005f,
    .r_meas_noise      = 0.250f
};

static volatile uint8_t s_doseAbort = 0U;

static void DWT_Delay_Init(void) {
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void delay_us_dwt(uint32_t us) {
    uint32_t start     = DWT->CYCCNT;
    uint32_t ticks     = us * (HAL_RCC_GetHCLKFreq() / 1000000UL);
    uint32_t max_loops = ticks + 100UL;
    while (((DWT->CYCCNT - start) < ticks) && (--max_loops > 0UL)) {
        __NOP();
    }
}

void Sensors_Init(void) {
    DWT_Delay_Init();
    float d = Sensors_ReadUltrasonicCM();
    if (d > 0.0f && d <= g_Params.tank_height_cm) {
        g_TankKalman.distance_raw_cm   = d;
        g_TankKalman.volume_est_liters = ((g_Params.tank_height_cm - d) * g_Params.tank_area_cm2) / 1000.0f;
    }
}

float Sensors_ReadUltrasonicRawCM(void) {
    HAL_GPIO_WritePin(US1_TRIG_GPIO_Port, US1_TRIG_Pin, GPIO_PIN_RESET);
    delay_us_dwt(2);
    HAL_GPIO_WritePin(US1_TRIG_GPIO_Port, US1_TRIG_Pin, GPIO_PIN_SET);
    delay_us_dwt(10);
    HAL_GPIO_WritePin(US1_TRIG_GPIO_Port, US1_TRIG_Pin, GPIO_PIN_RESET);

    uint32_t timeout = 200000;
    while (HAL_GPIO_ReadPin(US1_ECHO_GPIO_Port, US1_ECHO_Pin) == GPIO_PIN_RESET) {
        if (--timeout == 0) return -1.0f;
    }

    uint32_t start_cycle = DWT->CYCCNT;
    timeout = 500000;
    while (HAL_GPIO_ReadPin(US1_ECHO_GPIO_Port, US1_ECHO_Pin) == GPIO_PIN_SET) {
        if (--timeout == 0) return -1.0f;
    }

    uint32_t elapsed_cycles = DWT->CYCCNT - start_cycle;
    float duration_us = (float)elapsed_cycles / ((float)HAL_RCC_GetHCLKFreq() / 1000000.0f);
    return (duration_us * 0.0343f) / 2.0f;
}

float Sensors_ReadUltrasonicCM(void) {
    float raw = Sensors_ReadUltrasonicRawCM();
    if (raw <= 0.0f) return raw;
    float d = (raw * g_Params.us_scale) + g_Params.us_offset_cm;
    return (d > 0.0f) ? d : 0.1f;
}

float Sensors_UpdateTankKalman(void) {
    g_TankKalman.p_cov += g_TankKalman.q_process_noise;

    float dist_cm = Sensors_ReadUltrasonicCM();
    if (dist_cm > 0.0f && dist_cm <= (g_Params.tank_height_cm + 5.0f)) {
        g_TankKalman.distance_raw_cm = dist_cm;
        float level_cm = g_Params.tank_height_cm - dist_cm;
        if (level_cm < 0.0f) level_cm = 0.0f;

        float vol_meas_liters = (level_cm * g_Params.tank_area_cm2) / 1000.0f;
        float kalman_gain = g_TankKalman.p_cov / (g_TankKalman.p_cov + g_TankKalman.r_meas_noise);
        g_TankKalman.volume_est_liters += kalman_gain * (vol_meas_liters - g_TankKalman.volume_est_liters);
        g_TankKalman.p_cov = (1.0f - kalman_gain) * g_TankKalman.p_cov;
    }

    return g_TankKalman.volume_est_liters;
}

bool Sensors_IsTankEmpty(void) {
    float min_safe_vol = ((g_Params.tank_height_cm - g_Params.tank_empty_dist_cm) * g_Params.tank_area_cm2) / 1000.0f;
    return (g_TankKalman.volume_est_liters <= min_safe_vol);
}

void Sensors_RequestDoseAbort(void) {
    s_doseAbort = 1U;
}

void Sensors_ClearDoseAbort(void) {
    s_doseAbort = 0U;
}

static float GetFluidRateLps(FluidType_t fluid) {
    switch (fluid) {
        case FLUID_WATER:          return g_Params.rate_air_lps;
        case FLUID_NUTRIENT_A:     return g_Params.rate_nut_a_lps;
        case FLUID_NUTRIENT_B:     return g_Params.rate_nut_b_lps;
        case FLUID_IRRIGATION_MIX: return g_Params.rate_out_lps;
        default:                   return g_Params.rate_out_lps;
    }
}

static bool DoseByTime(float target_liters, float rate_lps, DoseResult_t *res) {
    if (rate_lps <= 0.0001f) {
        if (res != NULL) {
            res->ok               = 0U;
            res->end_reason       = DOSE_END_INVALID_RATE;
            res->duration_ms      = 0UL;
            res->est_dosed_liters = 0.0f;
            res->vol_end_liters   = g_TankKalman.volume_est_liters;
            res->dist_end_cm      = g_TankKalman.distance_raw_cm;
        }
        g_DosingProg.is_active = 0U;
        return false;
    }

    uint32_t t_start    = osKernelSysTick();
    uint32_t total_ms   = (uint32_t)((target_liters / rate_lps) * 1000.0f + 0.5f);
    uint32_t elapsed_ms = 0U;
    bool     aborted    = false;

    while (elapsed_ms < total_ms) {
        if (s_doseAbort) {
            aborted = true;
            break;
        }
        uint32_t step = (total_ms - elapsed_ms >= 100U) ? 100U : (total_ms - elapsed_ms);
        osDelay(step);
        elapsed_ms += step;

        if (s_doseAbort) {
            aborted = true;
            break;
        }

        float dosed = ((float)elapsed_ms / 1000.0f) * rate_lps;
        if (dosed > target_liters) dosed = target_liters;
        g_DosingProg.current_liters = dosed;
    }

    uint32_t dur = osKernelSysTick() - t_start;
    Sensors_UpdateTankKalman();

    float est_dosed = aborted ? (((float)dur / 1000.0f) * rate_lps) : target_liters;
    g_DosingProg.current_liters = est_dosed;
    g_DosingProg.is_active      = 0U;

    if (res != NULL) {
        res->ok               = aborted ? 0U : 1U;
        res->end_reason       = aborted ? DOSE_END_ABORTED : DOSE_END_TARGET_REACHED;
        res->duration_ms      = dur;
        res->est_dosed_liters = est_dosed;
        res->vol_end_liters   = g_TankKalman.volume_est_liters;
        res->dist_end_cm      = g_TankKalman.distance_raw_cm;
    }
    return !aborted;
}

bool Sensors_DoseFluidEx(FluidType_t fluid, float target_liters, bool force_time, DoseResult_t *out_res) {
    DoseResult_t local;
    memset(&local, 0, sizeof(local));
    local.target_liters    = target_liters;
    local.rate_lps         = GetFluidRateLps(fluid);
    local.vol_start_liters = Sensors_UpdateTankKalman();
    local.dist_start_cm    = g_TankKalman.distance_raw_cm;

    if (target_liters <= 0.0f) {
        local.ok             = 1U;
        local.end_reason     = DOSE_END_TARGET_REACHED;
        local.vol_end_liters = local.vol_start_liters;
        local.dist_end_cm    = local.dist_start_cm;
        if (out_res != NULL) *out_res = local;
        return true;
    }

    g_DosingProg.fluid_type     = (uint8_t)fluid;
    g_DosingProg.target_liters  = target_liters;
    g_DosingProg.current_liters = 0.0f;
    g_DosingProg.is_active      = 1U;

    if (fluid == FLUID_NUTRIENT_A || fluid == FLUID_NUTRIENT_B || force_time) {
        local.mode = DOSE_MODE_TIME;
        bool ok = DoseByTime(target_liters, local.rate_lps, &local);
        if (out_res != NULL) *out_res = local;
        return ok;
    }

    /* Cek ketersediaan pembacaan ultrasonik sebelum memilih mode takar tandon */
    float probe_cm = Sensors_ReadUltrasonicCM();
    if (probe_cm <= 0.0f || g_TankKalman.distance_raw_cm <= 0.0f) {
        local.mode = DOSE_MODE_TIME_FALLBACK;
        bool ok = DoseByTime(target_liters, local.rate_lps, &local);
        if (out_res != NULL) *out_res = local;
        return ok;
    }

    local.mode             = DOSE_MODE_ULTRASONIC;
    float start_vol        = Sensors_UpdateTankKalman();
    local.vol_start_liters = start_vol;
    local.dist_start_cm    = g_TankKalman.distance_raw_cm;

    uint32_t t_start    = osKernelSysTick();
    uint32_t elapsed_ms = 0U;
    float    delta      = 0.0f;
    bool     ok         = true;

    for (;;) {
        if (s_doseAbort) {
            ok = false;
            local.end_reason = DOSE_END_ABORTED;
            break;
        }
        osDelay(100);
        elapsed_ms += 100U;

        if (s_doseAbort) {
            ok = false;
            local.end_reason = DOSE_END_ABORTED;
            break;
        }

        float vol_now = Sensors_UpdateTankKalman();
        delta = (fluid == FLUID_WATER) ? (vol_now - start_vol) : (start_vol - vol_now);
        if (delta < 0.0f) delta = 0.0f;
        g_DosingProg.current_liters = (delta > target_liters) ? target_liters : delta;

        if (delta >= target_liters) {
            local.end_reason = DOSE_END_TARGET_REACHED;
            ok = true;
            break;
        }
        if (fluid == FLUID_IRRIGATION_MIX && Sensors_IsTankEmpty()) {
            local.end_reason = DOSE_END_TANK_EMPTY;
            ok = true;
            break;
        }
        if (elapsed_ms >= g_Params.dose_timeout_ms) {
            local.end_reason = DOSE_END_TIMEOUT;
            ok = false;
            printf("[ERROR] Timeout penakaran fluida #%d\n", (int)fluid);
            break;
        }
    }

    local.ok               = ok ? 1U : 0U;
    local.duration_ms      = osKernelSysTick() - t_start;
    local.est_dosed_liters = delta;
    local.vol_end_liters   = g_TankKalman.volume_est_liters;
    local.dist_end_cm      = g_TankKalman.distance_raw_cm;

    g_DosingProg.current_liters = ok ? target_liters : delta;
    g_DosingProg.is_active      = 0U;

    if (out_res != NULL) *out_res = local;
    return ok;
}

bool Sensors_DoseFluid(FluidType_t fluid, float target_liters) {
    return Sensors_DoseFluidEx(fluid, target_liters, false, NULL);
}
