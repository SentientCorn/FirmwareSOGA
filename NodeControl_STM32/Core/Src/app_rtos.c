#include "app_rtos.h"
#include "soga_params.h"
#include "drv_actuator.h"
#include "drv_sensors.h"
#include "ctrl_fertigation.h"
#include "ui_dashboard.h"
#include "cmsis_os.h"
#include "usbd_cdc_if.h"
#include <stdio.h>
#include <string.h>

extern UART_HandleTypeDef huart2;
extern RTC_HandleTypeDef  hrtc;
extern osThreadId         TaskTelemetryHandle;
extern osThreadId         TaskIrrigationHandle;

static uint8_t           s_rxByte = 0;
static char              s_rxIsrBuf[512];
static char              s_rxReadyBuf[512];
static volatile uint16_t s_rxIndex = 0;

static char s_ctrlStateBuf[256];
static char s_jsonTxBuffer[384];

typedef struct {
    volatile uint8_t pending;
    FluidType_t      fluid;
    float            target_liters;
    uint8_t          force_time;
    char             jalur[12];
} DoseTestReq_t;

static DoseTestReq_t s_doseTestReq = {0};

int _write(int file, char *ptr, int len) {
    (void)file;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        CDC_Transmit_FS((uint8_t *)ptr, len);
        osDelay(2);
    }
    return len;
}

const char *Json_FindValuePtr(const char *json, const char *key) {
    if (!json || !key) return NULL;
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);

    const char *p = strstr(json, pattern);
    if (p) {
        p += strlen(pattern);
    } else {
        size_t klen = strlen(key);
        const char *scan = json;
        while ((scan = strstr(scan, key)) != NULL) {
            char next_c = scan[klen];
            if (next_c == ':' || next_c == ' ' || next_c == '\t') {
                p = scan + klen;
                break;
            }
            scan += klen;
        }
        if (!p) return NULL;
    }

    while (*p == ' ' || *p == '\t') p++;
    if (*p != ':') return NULL;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

bool Json_ParseFloat(const char *json, const char *key, float *out_val) {
    const char *p = Json_FindValuePtr(json, key);
    if (!p) return false;
    if (*p == '"') p++;
    float v = 0.0f;
    if (sscanf(p, "%f", &v) == 1) {
        *out_val = v;
        return true;
    }
    return false;
}

bool Json_ParseInt(const char *json, const char *key, int *out_val) {
    const char *p = Json_FindValuePtr(json, key);
    if (!p) return false;
    if (*p == '"') p++;
    if (strncmp(p, "true", 4) == 0) {
        *out_val = 1;
        return true;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out_val = 0;
        return true;
    }
    int v = 0;
    if (sscanf(p, "%d", &v) == 1) {
        *out_val = v;
        return true;
    }
    return false;
}

bool Json_ParseString(const char *json, const char *key, char *out, size_t max_len) {
    const char *p = Json_FindValuePtr(json, key);
    if (!p || *p != '"' || max_len < 2U) return false;
    p++;
    const char *end = strchr(p, '"');
    if (!end) return false;
    size_t len = (size_t)(end - p);
    if (len >= max_len) len = max_len - 1U;
    memcpy(out, p, len);
    out[len] = '\0';
    return true;
}

void App_SendLine(const char *line) {
    if (!line) return;
    uint16_t len = (uint16_t)strlen(line);
    for (int attempt = 0; attempt < 5; attempt++) {
        if (HAL_UART_Transmit(&huart2, (uint8_t *)line, len, 200) == HAL_OK) {
            break;
        }
        osDelay(10);
    }
    printf("[TX] %s", line);
}

static void Report_ControlState(float vpd, float sp, float pv, float error, const char *action) {
    snprintf(s_ctrlStateBuf, sizeof(s_ctrlStateBuf),
             "{\"type\":\"control_state\",\"vpd\":%.2f,\"vpd_online\":%u,"
             "\"sp\":%.1f,\"pv\":%.1f,\"vmc_min\":%.1f,\"vmc_online\":%u,"
             "\"error\":%.1f,\"action\":\"%s\"}\n",
             vpd, (unsigned int)g_SysState.vpd_online_count,
             sp, pv, g_SysState.min_moisture, (unsigned int)g_SysState.vmc_online_count,
             error, action);
    HAL_UART_Transmit(&huart2, (uint8_t *)s_ctrlStateBuf, strlen(s_ctrlStateBuf), 100);
}

static uint16_t Parse_NodeIndex(const char *json) {
    int idx = 0;
    if (Json_ParseInt(json, "c_idx", &idx) && idx >= 1) {
        return (uint16_t)idx;
    }
    if (Json_ParseInt(json, "vmc_slot", &idx) && idx >= 1) {
        return (uint16_t)idx;
    }

    const char *pn = Json_FindValuePtr(json, "node");
    if (pn && *pn == '"') {
        pn++;
        const char *end = strchr(pn, '"');
        if (end && end > pn) {
            const char *p = end - 1;
            while (p >= pn && *p >= '0' && *p <= '9') {
                p--;
            }
            p++;
            if (p < end) {
                int parsed = 0;
                if (sscanf(p, "%d", &parsed) == 1 && parsed >= 1) {
                    return (uint16_t)parsed;
                }
            }
        }
    }
    return 1U;
}

static bool Parse_VpdPacket(const char *json) {
    float vpd = g_SysState.current_vpd;
    if (!Json_ParseFloat(json, "vpd", &vpd)) return false;

    float temp = g_SysState.current_temp;
    float rh   = g_SysState.current_rh;
    Json_ParseFloat(json, "temp", &temp);
    Json_ParseFloat(json, "humidity", &rh);

    float c_vpd = vpd, c_temp = temp, c_rh = rh;
    int   c_cnt = 0;
    bool  has_hdr = false;

    if (Json_ParseInt(json, "c_vpd_cnt", &c_cnt) && c_cnt > 0) {
        has_hdr = true;
        Json_ParseFloat(json, "c_vpd",  &c_vpd);
        Json_ParseFloat(json, "c_temp", &c_temp);
        Json_ParseFloat(json, "c_rh",   &c_rh);
    }

    uint16_t node_idx = Parse_NodeIndex(json);
    Fertigation_UpdateVpdNode(node_idx, vpd, temp, rh,
                              has_hdr, c_vpd, c_temp, c_rh,
                              (uint16_t)c_cnt, osKernelSysTick());
    return true;
}

static bool Parse_SoilMoisturePacket(const char *json) {
    const char *p = Json_FindValuePtr(json, "soil_moisture");
    if (!p || *p != '[') return false;
    p++;

    int act_cnt = -1;
    if (Json_ParseInt(json, "active_cnt", &act_cnt) && act_cnt == 0) {
        return false;
    }

    float v[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    int count = sscanf(p, "%f,%f,%f,%f,%f",
                       &v[0], &v[1], &v[2], &v[3], &v[4]);
    if (count <= 0) return false;

    float node_avg = 0.0f;
    if (!Json_ParseFloat(json, "vmc_avg", &node_avg)) {
        int act[5] = {1, 1, 1, 1, 1};
        const char *pa = Json_FindValuePtr(json, "active_probes");
        if (pa && *pa == '[') {
            sscanf(pa + 1, "%d,%d,%d,%d,%d", &act[0], &act[1], &act[2], &act[3], &act[4]);
        }

        float sum = 0.0f;
        int valid_cnt = 0;
        for (int i = 0; i < count && i < 5; i++) {
            if (act[i] != 0) {
                sum += v[i];
                valid_cnt++;
            }
        }
        node_avg = (valid_cnt > 0) ? (sum / (float)valid_cnt) : 0.0f;
    }

    float c_avg = node_avg, c_min = node_avg;
    int   c_cnt = 0;
    bool  has_hdr = false;

    if (Json_ParseInt(json, "c_vmc_cnt", &c_cnt) && c_cnt > 0) {
        has_hdr = true;
        Json_ParseFloat(json, "c_vmc_avg", &c_avg);
        Json_ParseFloat(json, "c_vmc_min", &c_min);
    }

    uint16_t node_idx = Parse_NodeIndex(json);
    Fertigation_UpdateVmcNode(node_idx, v, node_avg,
                              has_hdr, c_avg, c_min,
                              (uint16_t)c_cnt, osKernelSysTick());
    return true;
}

static bool Handle_TestDoseCmd(const char *json) {
    char cmd[20] = {0};
    if (!Json_ParseString(json, "cmd", cmd, sizeof(cmd))) {
        return false;
    }

    if (strcmp(cmd, "stop_test") == 0) {
        Sensors_RequestDoseAbort();
        s_doseTestReq.pending = 0U;
        App_SendLine("{\"type\":\"dose_test\",\"event\":\"aborted\",\"cmd\":\"stop_test\",\"ok\":1}\n");
        return true;
    }

    if (strcmp(cmd, "test_dose") != 0) {
        return false;
    }

    char jalur_in[16] = {0};
    if (!Json_ParseString(json, "jalur", jalur_in, sizeof(jalur_in))) {
        App_SendLine("{\"type\":\"dose_test\",\"event\":\"error\",\"ok\":0,\"note\":\"jalur wajib air/nut_a/nut_b/out\"}\n");
        return true;
    }

    FluidType_t fluid;
    const char *jalur_norm = NULL;
    if (strcmp(jalur_in, "air") == 0) {
        fluid = FLUID_WATER;
        jalur_norm = "air";
    } else if (strcmp(jalur_in, "nut_a") == 0 || strcmp(jalur_in, "a") == 0) {
        fluid = FLUID_NUTRIENT_A;
        jalur_norm = "nut_a";
    } else if (strcmp(jalur_in, "nut_b") == 0 || strcmp(jalur_in, "b") == 0) {
        fluid = FLUID_NUTRIENT_B;
        jalur_norm = "nut_b";
    } else if (strcmp(jalur_in, "out") == 0 || strcmp(jalur_in, "irigasi") == 0) {
        fluid = FLUID_IRRIGATION_MIX;
        jalur_norm = "out";
    } else {
        App_SendLine("{\"type\":\"dose_test\",\"event\":\"error\",\"ok\":0,\"note\":\"jalur wajib air/nut_a/nut_b/out\"}\n");
        return true;
    }

    float target_ml = 0.0f;
    float liters    = 0.0f;
    if (Json_ParseFloat(json, "target_ml", &target_ml)) {
        liters = target_ml / 1000.0f;
    } else {
        float target_l = 0.0f;
        if (Json_ParseFloat(json, "target_l", &target_l)) {
            liters = target_l;
        }
    }

    if (!(liters >= 0.001f && liters <= 50.0f)) {
        App_SendLine("{\"type\":\"dose_test\",\"event\":\"error\",\"ok\":0,\"note\":\"target_ml wajib 1..50000\"}\n");
        return true;
    }

    char mode_in[16] = {0};
    uint8_t force_time = 0U;
    if (Json_ParseString(json, "mode", mode_in, sizeof(mode_in)) && strcmp(mode_in, "time") == 0) {
        force_time = 1U;
    }

    bool is_idle = !s_doseTestReq.pending && !g_DosingProg.is_active &&
                   (strcmp(g_SysState.status_mesin, "STANDBY") == 0 ||
                    strcmp(g_SysState.status_mesin, "WAIT_ABSORPTION") == 0 ||
                    strcmp(g_SysState.status_mesin, "FAULT_TANK_EMPTY") == 0);
    if (!is_idle) {
        App_SendLine("{\"type\":\"dose_test\",\"event\":\"error\",\"ok\":0,\"note\":\"mesin sibuk\"}\n");
        return true;
    }

    s_doseTestReq.fluid         = fluid;
    s_doseTestReq.target_liters = liters;
    s_doseTestReq.force_time    = force_time;
    strncpy(s_doseTestReq.jalur, jalur_norm, sizeof(s_doseTestReq.jalur) - 1U);
    s_doseTestReq.jalur[sizeof(s_doseTestReq.jalur) - 1U] = '\0';
    s_doseTestReq.pending = 1U;

    static char startMsg[160];
    snprintf(startMsg, sizeof(startMsg),
             "{\"type\":\"dose_test\",\"event\":\"started\",\"jalur\":\"%s\",\"target_ml\":%.1f,\"mode_req\":\"%s\"}\n",
             s_doseTestReq.jalur, liters * 1000.0f, force_time ? "time" : "auto");
    App_SendLine(startMsg);
    return true;
}

static void Process_InboundJSON(const char *json) {
    g_SysState.rx_packet_count++;

    if (Params_HandleCommand(json)) {
        return;
    }
    if (Handle_TestDoseCmd(json)) {
        return;
    }

    if (strstr(json, "sync_rtc") != NULL) {
        int jam = 0, menit = 0, detik = 0;
        Json_ParseInt(json, "h", &jam);
        Json_ParseInt(json, "m", &menit);
        Json_ParseInt(json, "s", &detik);

        RTC_TimeTypeDef sTime = {0};
        sTime.Hours      = (uint8_t)jam;
        sTime.Minutes    = (uint8_t)menit;
        sTime.Seconds    = (uint8_t)detik;
        sTime.TimeFormat = RTC_HOURFORMAT_24;
        HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
        printf("[RTC] Sync -> %02d:%02d:%02d\n", jam, menit, detik);
    }

    bool got_vpd  = Parse_VpdPacket(json);
    bool got_soil = Parse_SoilMoisturePacket(json);

    if (got_vpd || got_soil) {
        g_SysState.dynamic_sp = Fertigation_ComputeDynamicSP(g_SysState.current_vpd);
        float pv_moist = Fertigation_GetMoisturePV();
        float error    = g_SysState.dynamic_sp - pv_moist;
        const char *action = "idle";

        if (g_SysState.latch_dosing_event) {
            action = "watering";
            g_SysState.latch_dosing_event = 0;
        } else if (g_SysState.latch_nutrient_event) {
            action = "nutrient_dosing";
            g_SysState.latch_nutrient_event = 0;
        } else if (strcmp(g_SysState.status_mesin, "WAIT_ABSORPTION") == 0) {
            action = "within_deadband";
        } else if (error > g_Params.deadband_pct) {
            action = "ready_to_water";
        } else {
            action = "within_deadband";
        }

        Report_ControlState(g_SysState.current_vpd, g_SysState.dynamic_sp,
                            pv_moist, error, action);
    }

    Params_ApplyJson(json, PGRP_RECIPE);

    int cmd_val = 0;
    if (Json_ParseInt(json, "siram", &cmd_val) && cmd_val == 1) {
        g_SysState.flag_manual_air = 1;
        printf("[CMD] Manual siram air.\n");
    }
    if (Json_ParseInt(json, "siram_nutrisi", &cmd_val) && cmd_val == 1) {
        g_SysState.flag_manual_nutrisi = 1;
        printf("[CMD] Manual siram nutrisi.\n");
    }
    if (Json_ParseInt(json, "auto_mode", &cmd_val)) {
        g_SysState.is_auto_mode = (cmd_val != 0) ? 1U : 0U;
        printf("[MODE] %s\n", g_SysState.is_auto_mode ? "OTOMATIS" : "MANUAL");
    }
}

void App_System_Init(void) {
    Params_Init();
    Actuator_Init();
    Sensors_Init();
    Fertigation_Init();
    g_SysState.is_auto_mode = g_Params.auto_on_boot ? 1U : 0U;
    UI_Dashboard_Init();
}

void App_TaskTelemetry_Run(void) {
    uint32_t last_tx_time = osKernelSysTick();
    uint32_t last_ui_time = osKernelSysTick();

    HAL_UART_Receive_IT(&huart2, &s_rxByte, 1);

    for (;;) {
        if (huart2.RxState == HAL_UART_STATE_READY) {
            __HAL_UART_CLEAR_OREFLAG(&huart2);
            huart2.Lock = HAL_UNLOCKED;
            HAL_UART_Receive_IT(&huart2, &s_rxByte, 1);
        }

        uint32_t rx_notif = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
        if (rx_notif > 0) {
            Process_InboundJSON(s_rxReadyBuf);
        }

        if ((osKernelSysTick() - last_ui_time) >= 250U) {
            Fertigation_RefreshClusterTimeouts(osKernelSysTick());
            UI_Dashboard_Update();
            last_ui_time = osKernelSysTick();
        }

        if ((osKernelSysTick() - last_tx_time) >= 5000U) {
            float vol_kalman = Sensors_UpdateTankKalman();
            uint32_t uptime  = osKernelSysTick() / 1000;
            uint32_t heap    = xPortGetFreeHeapSize();

            snprintf(s_jsonTxBuffer, sizeof(s_jsonTxBuffer),
                     "{\"type\":\"heartbeat\",\"node\":\"SOGA-CTRL-01\",\"status\":\"%s\","
                     "\"tank_vol_L\":%.2f,\"tank_dist_cm\":%.1f,\"is_tank_empty\":%d,"
                     "\"vpd\":%.2f,\"vpd_online\":%u,\"sp\":%.1f,"
                     "\"vmc\":%.1f,\"vmc_min\":%.1f,\"vmc_online\":%u,"
                     "\"is_auto_mode\":%d,\"uptime\":%lu,\"free_heap\":%lu}\n",
                     g_SysState.status_mesin, vol_kalman, g_TankKalman.distance_raw_cm,
                     Sensors_IsTankEmpty() ? 1 : 0, g_SysState.current_vpd,
                     (unsigned int)g_SysState.vpd_online_count,
                     g_SysState.dynamic_sp, g_SysState.current_moisture,
                     g_SysState.min_moisture, (unsigned int)g_SysState.vmc_online_count,
                     g_SysState.is_auto_mode, uptime, heap);

            HAL_UART_Transmit(&huart2, (uint8_t *)s_jsonTxBuffer, strlen(s_jsonTxBuffer), 100);
            last_tx_time = osKernelSysTick();
        }

        osDelay(10);
    }
}

static uint8_t  s_faultBlockActive = 0;
static uint32_t s_faultBlockUntil  = 0;

static bool Fault_InCooldown(void) {
    if (!s_faultBlockActive) return false;
    if ((int32_t)(s_faultBlockUntil - osKernelSysTick()) > 0) return true;
    s_faultBlockActive = 0;
    if (strcmp(g_SysState.status_mesin, "FAULT_TANK_EMPTY") == 0) {
        strcpy(g_SysState.status_mesin, "STANDBY");
    }
    return false;
}

static void Fault_StartCooldown(void) {
    s_faultBlockActive = 1;
    s_faultBlockUntil  = osKernelSysTick() + (g_Params.fault_retry_s * 1000UL);
}

static const char *DoseModeStr(uint8_t mode) {
    switch (mode) {
        case DOSE_MODE_TIME:          return "time";
        case DOSE_MODE_TIME_FALLBACK: return "time_fallback";
        default:                      return "ultrasonic";
    }
}

static const char *DoseEndStr(uint8_t reason) {
    switch (reason) {
        case DOSE_END_TARGET_REACHED: return "target";
        case DOSE_END_TANK_EMPTY:     return "tank_empty";
        case DOSE_END_TIMEOUT:        return "timeout";
        case DOSE_END_INVALID_RATE:   return "invalid_rate";
        case DOSE_END_ABORTED:        return "aborted";
        default:                      return "unknown";
    }
}

static void Run_DoseTest(const DoseTestReq_t *req) {
    DoseResult_t res;
    memset(&res, 0, sizeof(res));
    bool force_time = (req->force_time != 0U);

    Sensors_ClearDoseAbort();
    Actuator_SetRGB(0, 0, 1);

    switch (req->fluid) {
        case FLUID_WATER:
            strcpy(g_SysState.status_mesin, "TEST_DOSE_AIR");
            Actuator_SetInletValve(1, 0, 0);
            Sensors_DoseFluidEx(FLUID_WATER, req->target_liters, force_time, &res);
            Actuator_SetInletValve(0, 0, 0);
            break;

        case FLUID_NUTRIENT_A:
            strcpy(g_SysState.status_mesin, "TEST_DOSE_NUT_A");
            Actuator_SetInletValve(0, 1, 0);
            Sensors_DoseFluidEx(FLUID_NUTRIENT_A, req->target_liters, force_time, &res);
            Actuator_SetInletValve(0, 0, 0);
            break;

        case FLUID_NUTRIENT_B:
            strcpy(g_SysState.status_mesin, "TEST_DOSE_NUT_B");
            Actuator_SetInletValve(0, 0, 1);
            Sensors_DoseFluidEx(FLUID_NUTRIENT_B, req->target_liters, force_time, &res);
            Actuator_SetInletValve(0, 0, 0);
            break;

        case FLUID_IRRIGATION_MIX:
        default:
            Sensors_UpdateTankKalman();
            if (!force_time && Sensors_IsTankEmpty()) {
                res.ok               = 0U;
                res.mode             = DOSE_MODE_ULTRASONIC;
                res.end_reason       = DOSE_END_TANK_EMPTY;
                res.target_liters    = req->target_liters;
                res.rate_lps         = g_Params.rate_out_lps;
                res.vol_start_liters = g_TankKalman.volume_est_liters;
                res.vol_end_liters   = g_TankKalman.volume_est_liters;
                res.dist_start_cm    = g_TankKalman.distance_raw_cm;
                res.dist_end_cm      = g_TankKalman.distance_raw_cm;
            } else {
                strcpy(g_SysState.status_mesin, "TEST_DOSE_OUT");
                Actuator_StartIrrigationPump();
                Sensors_DoseFluidEx(FLUID_IRRIGATION_MIX, req->target_liters, force_time, &res);
                Actuator_StopPumpSafe();
            }
            break;
    }

    res.vol_end_liters = Sensors_UpdateTankKalman();
    res.dist_end_cm    = g_TankKalman.distance_raw_cm;

    strcpy(g_SysState.status_mesin, "STANDBY");
    Actuator_SetRGB(0, 1, 0);

    static char doneMsg[320];
    snprintf(doneMsg, sizeof(doneMsg),
             "{\"type\":\"dose_test\",\"event\":\"done\",\"ok\":%d,\"jalur\":\"%s\",\"mode\":\"%s\","
             "\"end\":\"%s\",\"target_ml\":%.1f,\"est_ml\":%.1f,\"dur_ms\":%lu,\"rate_lps\":%.4f,"
             "\"vol_start_l\":%.3f,\"vol_end_l\":%.3f,\"dist_start_cm\":%.1f,\"dist_end_cm\":%.1f}\n",
             res.ok ? 1 : 0, req->jalur, DoseModeStr(res.mode), DoseEndStr(res.end_reason),
             res.target_liters * 1000.0f, res.est_dosed_liters * 1000.0f,
             (unsigned long)res.duration_ms, res.rate_lps,
             res.vol_start_liters, res.vol_end_liters,
             res.dist_start_cm, res.dist_end_cm);
    App_SendLine(doneMsg);
}

void App_TaskIrrigation_Run(void) {
    static uint16_t last_slot_minute      = 0xFFFFU;
    static uint8_t  nutrient_pending      = 0U;
    static uint8_t  is_waiting_absorption = 0U;
    static uint32_t time_start_absorption = 0UL;
    static uint8_t  has_prev_dose         = 0U;
    static float    vmc_before_dose       = 0.0f;
    static float    last_dosed_vol        = 0.0f;

    Actuator_StopAll();

    for (;;) {
        RTC_TimeTypeDef sTime;
        RTC_DateTypeDef sDate;
        HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
        HAL_RTC_GetDate(&hrtc, &sDate, RTC_FORMAT_BIN);

        g_SysState.dynamic_sp = Fertigation_ComputeDynamicSP(g_SysState.current_vpd);

        if (s_doseTestReq.pending) {
            DoseTestReq_t req = s_doseTestReq;
            strcpy(g_SysState.status_mesin, "TEST_DOSE_BUSY");
            s_doseTestReq.pending          = 0U;
            is_waiting_absorption          = 0U;
            g_SysState.dwell_remaining_sec = 0U;
            Run_DoseTest(&req);
            osDelay(100);
            continue;
        }

        uint16_t minute_of_day = (uint16_t)((uint16_t)sTime.Hours * 60U + sTime.Minutes);
        uint32_t nut_iv = g_Params.nutrient_interval_min;
        if (nut_iv < 1U) nut_iv = 30U;

        /* Tandai kebutuhan nutrisi saat jadwal tercapai; eksekusi menunggu tanah butuh air */
        if (g_SysState.is_auto_mode &&
            ((minute_of_day % nut_iv) == 0U) &&
            (minute_of_day != last_slot_minute)) {
            last_slot_minute = minute_of_day;
            nutrient_pending = 1U;
        }

        bool is_manual_nut = (g_SysState.flag_manual_nutrisi != 0U);
        bool is_manual_air = (g_SysState.flag_manual_air != 0U);

        if (is_manual_nut || is_manual_air) {
            is_waiting_absorption          = 0U;
            g_SysState.dwell_remaining_sec = 0U;
        }

        if (is_waiting_absorption) {
            uint32_t elapsed_ms = osKernelSysTick() - time_start_absorption;
            if (elapsed_ms >= g_Params.dwell_time_ms) {
                is_waiting_absorption          = 0U;
                g_SysState.dwell_remaining_sec = 0U;
                strcpy(g_SysState.status_mesin, "STANDBY");

                if (has_prev_dose && Fertigation_HasMoistureData() && g_Params.liter_per_pct > 0.01f) {
                    float delta_vmc = Fertigation_GetMoisturePV() - vmc_before_dose;
                    if (delta_vmc >= 1.0f && last_dosed_vol > 0.0f) {
                        float measured = last_dosed_vol / delta_vmc;
                        float updated  = (0.8f * g_Params.liter_per_pct) + (0.2f * measured);
                        if (updated < 0.1f)  updated = 0.1f;
                        if (updated > 10.0f) updated = 10.0f;
                        g_Params.liter_per_pct = updated;
                    }
                }
                has_prev_dose = 0U;
            } else {
                g_SysState.dwell_remaining_sec = (uint16_t)((g_Params.dwell_time_ms - elapsed_ms) / 1000UL);
            }
        } else {
            g_SysState.dwell_remaining_sec = 0U;

            float pv_now    = Fertigation_GetMoisturePV();
            float error_pct = g_SysState.dynamic_sp - pv_now;
            float threshold = g_SysState.dynamic_sp - g_Params.deadband_pct;

            bool moisture_valid = (!g_Params.vmc_failsafe) || Fertigation_HasMoistureData();
            bool auto_due = g_SysState.is_auto_mode && moisture_valid && !Fault_InCooldown() &&
                            (pv_now < threshold);

            if (is_manual_nut || is_manual_air || auto_due) {
                bool manual        = (is_manual_nut || is_manual_air);
                bool with_nutrient = is_manual_nut || (auto_due && (nutrient_pending != 0U));

                g_SysState.latch_nutrient_event = with_nutrient ? 1U : 0U;
                g_SysState.latch_dosing_event   = with_nutrient ? 0U : 1U;

                float target_vol = Fertigation_CalcWaterVolume(error_pct);

                Sensors_UpdateTankKalman();
                float min_safe = ((g_Params.tank_height_cm - g_Params.tank_empty_dist_cm) * g_Params.tank_area_cm2) / 1000.0f;
                if (min_safe < 0.0f) min_safe = 0.0f;

                float usable_vol = g_TankKalman.volume_est_liters - min_safe;
                if (usable_vol < 0.0f) usable_vol = 0.0f;

                float fill_air = (target_vol > usable_vol) ? (target_vol - usable_vol) : 0.0f;
                float fill_a   = 0.0f;
                float fill_b   = 0.0f;

                if (with_nutrient) {
                    float base_air = (g_SysState.recipe_air_L > 0.1f) ? g_SysState.recipe_air_L : target_vol;
                    float scale    = target_vol / base_air;
                    fill_a         = g_SysState.recipe_nut_a_L * scale;
                    fill_b         = g_SysState.recipe_nut_b_L * scale;
                }

                float vol_out = target_vol + fill_a + fill_b;
                g_SysState.recipe_out_L = vol_out;

                bool  had_vmc    = Fertigation_HasMoistureData();
                float vmc_before = pv_now;

                bool ok = Fertigation_RunCycle(fill_air, fill_a, fill_b, vol_out);

                if (manual) {
                    const char *ack = ok
                        ? (with_nutrient
                           ? "{\"type\":\"ack\",\"node\":\"SOGA-CTRL-01\",\"status\":\"DONE\",\"keterangan\":\"Siram Nutrisi AB Sukses\"}\n"
                           : "{\"type\":\"ack\",\"node\":\"SOGA-CTRL-01\",\"status\":\"DONE\",\"keterangan\":\"Siram Air Sukses\"}\n")
                        : "{\"type\":\"ack\",\"node\":\"SOGA-CTRL-01\",\"status\":\"ERROR\",\"keterangan\":\"Aliran Mampet atau Tandon Kosong\"}\n";
                    HAL_UART_Transmit(&huart2, (uint8_t *)ack, strlen(ack), 100);
                    g_SysState.flag_manual_air     = 0U;
                    g_SysState.flag_manual_nutrisi = 0U;
                }

                if (ok) {
                    if (with_nutrient) {
                        nutrient_pending = 0U;
                    }
                    has_prev_dose                  = had_vmc ? 1U : 0U;
                    vmc_before_dose                = vmc_before;
                    last_dosed_vol                 = vol_out;
                    is_waiting_absorption          = 1U;
                    time_start_absorption          = osKernelSysTick();
                    g_SysState.dwell_remaining_sec = (uint16_t)(g_Params.dwell_time_ms / 1000UL);
                    strcpy(g_SysState.status_mesin, "WAIT_ABSORPTION");
                } else if (!manual) {
                    Fault_StartCooldown();
                }
            }
        }

        osDelay(1000);
    }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    (void)GPIO_Pin;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
    if (huart->Instance == USART2) {
        if (s_rxByte == '\r') {
        } else if (s_rxByte == '\n') {
            if (s_rxIndex > 0U) {
                s_rxIsrBuf[s_rxIndex] = '\0';
                memcpy(s_rxReadyBuf, s_rxIsrBuf, s_rxIndex + 1U);
                s_rxIndex = 0U;

                if (TaskTelemetryHandle != NULL) {
                    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
                    vTaskNotifyGiveFromISR(TaskTelemetryHandle, &xHigherPriorityTaskWoken);
                    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
                }
            }
        } else {
            if (s_rxIndex < (sizeof(s_rxIsrBuf) - 1U)) {
                s_rxIsrBuf[s_rxIndex++] = (char)s_rxByte;
            } else {
                s_rxIndex = 0U;
            }
        }
        huart->Lock = HAL_UNLOCKED;
        HAL_UART_Receive_IT(&huart2, &s_rxByte, 1);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {
    if (huart->Instance == USART2) {
        __HAL_UART_CLEAR_OREFLAG(huart);
        __HAL_UART_CLEAR_NEFLAG(huart);
        __HAL_UART_CLEAR_FEFLAG(huart);
        huart->Lock = HAL_UNLOCKED;
        HAL_UART_Receive_IT(&huart2, &s_rxByte, 1);
    }
}
