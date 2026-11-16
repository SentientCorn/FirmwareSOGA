#ifndef INC_DRV_SENSORS_H_
#define INC_DRV_SENSORS_H_

#ifndef DRV_SENSORS_H
#define DRV_SENSORS_H

#include "soga_config.h"

typedef enum {
    FLUID_WATER = 0,
    FLUID_NUTRIENT_A,
    FLUID_NUTRIENT_B,
    FLUID_IRRIGATION_MIX
} FluidType_t;

typedef enum {
    DOSE_MODE_ULTRASONIC = 0,
    DOSE_MODE_TIME,
    DOSE_MODE_TIME_FALLBACK
} DoseMode_t;

typedef enum {
    DOSE_END_TARGET_REACHED = 0,
    DOSE_END_TANK_EMPTY,
    DOSE_END_TIMEOUT,
    DOSE_END_INVALID_RATE,
    DOSE_END_ABORTED
} DoseEndReason_t;

typedef struct {
    uint8_t  ok;
    uint8_t  mode;
    uint8_t  end_reason;
    uint32_t duration_ms;
    float    target_liters;
    float    est_dosed_liters;
    float    vol_start_liters;
    float    vol_end_liters;
    float    dist_start_cm;
    float    dist_end_cm;
    float    rate_lps;
} DoseResult_t;

typedef struct {
    float volume_est_liters;
    float distance_raw_cm;
    float p_cov;
    float q_process_noise;
    float r_meas_noise;
} TankKalman_t;

typedef struct {
    volatile uint8_t is_active;
    volatile uint8_t fluid_type;
    volatile float   target_liters;
    volatile float   current_liters;
} DosingProgress_t;

extern TankKalman_t      g_TankKalman;
extern DosingProgress_t  g_DosingProg;

void Sensors_Init(void);

float Sensors_ReadUltrasonicRawCM(void);
float Sensors_ReadUltrasonicCM(void);
float Sensors_UpdateTankKalman(void);
bool  Sensors_IsTankEmpty(void);
void  Sensors_RequestDoseAbort(void);
void  Sensors_ClearDoseAbort(void);
bool  Sensors_DoseFluidEx(FluidType_t fluid, float target_liters, bool force_time, DoseResult_t *out_res);
bool  Sensors_DoseFluid(FluidType_t fluid, float target_liters);

#endif /* DRV_SENSORS_H */

#endif /* INC_DRV_SENSORS_H_ */
