#ifndef INC_SOGA_CONFIG_H_
#define INC_SOGA_CONFIG_H_

#ifndef SOGA_CONFIG_H
#define SOGA_CONFIG_H

#include "main.h"
#include <stdbool.h>
#include <stdint.h>

/* Kalibrasi laju alir berbasis waktu (Liter/detik) */
#define DEFAULT_RATE_AIR_LPS    0.050f
#define DEFAULT_RATE_NUT_A_LPS  0.015f
#define DEFAULT_RATE_NUT_B_LPS  0.015f
#define DEFAULT_RATE_OUT_LPS    0.080f

/* Geometri tandon */
#define TANK_HEIGHT_CM          30.0f
#define TANK_EMPTY_DIST_CM      27.0f
#define TANK_AREA_CM2           706.86f

/* Parameter kontrol */
#define DWELL_TIME_MS           900000UL
#define MIXING_CIRC_TIME_MS     10000UL
#define VALVE_SETTLE_DELAY_MS   250UL
#define DOSE_TIMEOUT_MS         180000UL

#define DEADBAND_PCT            5.0f
#define SP_BASE_PCT             70.0f
#define SP_VPD_GAIN             5.0f
#define SP_MIN_PCT              70.0f
#define SP_MAX_PCT              80.0f

/* Resep dasar (kapasitas racik & referensi perbandingan nutrisi A/B) */
#define DEFAULT_RECIPE_AIR_L    4.00f
#define DEFAULT_RECIPE_NUT_A_L  0.10f
#define DEFAULT_RECIPE_NUT_B_L  0.10f
#define DEFAULT_RECIPE_OUT_L    1.50f
#define DEFAULT_LITER_PER_PCT   0.50f

#endif /* SOGA_CONFIG_H */

#endif /* INC_SOGA_CONFIG_H_ */
