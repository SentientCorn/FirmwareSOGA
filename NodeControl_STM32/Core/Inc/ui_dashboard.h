/*
 * ui_dashboard.h
 *
 *  Created on: Oct 17, 2026
 *      Author: SOGA Capstone
 *  Description: Antarmuka HMI SCADA Dashboard pada LCD TFT 320x240
 *               untuk NodeControl_STM32 (Irigasi, Fertigasi AB Mix & Kalman Tank).
 */

#ifndef INC_UI_DASHBOARD_H_
#define INC_UI_DASHBOARD_H_

#include "soga_config.h"

/* Inisialisasi layar TFT & gambar kerangka statis SCADA */
void UI_Dashboard_Init(void);

/* Update diferensial (anti-flicker) untuk me-refresh elemen yang berubah */
void UI_Dashboard_Update(void);

#endif /* INC_UI_DASHBOARD_H_ */

