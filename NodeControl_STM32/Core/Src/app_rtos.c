/*
 * app_rtos.c
 *
 *  Created on: Oct 14, 2026
 *      Author: lenov
 */

#include "app_rtos.h"
#include "drv_actuator.h"
#include "drv_sensors.h"
#include "ctrl_fertigation.h"
#include "ui_dashboard.h"
#include "cmsis_os.h"
#include "usbd_cdc_if.h"
#include <stdio.h>
#include <string.h>

/* Handle dari main.c hasil generate .ioc */
extern UART_HandleTypeDef huart2;
extern RTC_HandleTypeDef  hrtc;
extern osThreadId         TaskTelemetryHandle;
extern osThreadId         TaskIrrigationHandle;

static uint8_t           s_rxByte = 0;
static char              s_rxIsrBuf[512];
static char              s_rxReadyBuf[512];
static volatile uint16_t s_rxIndex = 0;

/* Buffer statis di .bss agar tidak membebani stack FreeRTOS TaskTelemetry */
static char s_ctrlStateBuf[256];
static char s_jsonTxBuffer[384];

/* Redirect printf ke USB Type-C Virtual COM Port (aman sebelum/sesudah scheduler aktif) */
int _write(int file, char *ptr, int len) {
    (void)file;
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        CDC_Transmit_FS((uint8_t *)ptr, len);
        osDelay(2);
    }
    return len;
}

/* Helper mencari nilai kunci JSON yang toleran terhadap spasi setelah titik dua ':' */
static const char *Find_JsonValuePtr(const char *json, const char *key) {
    if (!json || !key) return NULL;
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);

    const char *p = strstr(json, pattern);
    if (p) {
        p += strlen(pattern);
    } else {
        /* Fallback jika key dikirim tanpa tanda kutip, pastikan bukan prefix dari key lain */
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

static bool Parse_JsonFloat(const char *json, const char *key, float *out_val) {
    const char *p = Find_JsonValuePtr(json, key);
    if (!p) return false;
    if (*p == '"') p++;
    float v = 0.0f;
    if (sscanf(p, "%f", &v) == 1) {
        *out_val = v;
        return true;
    }
    return false;
}

static bool Parse_JsonInt(const char *json, const char *key, int *out_val) {
    const char *p = Find_JsonValuePtr(json, key);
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

/* Menentukan nomor index node (1..N) dari "c_idx", "vmc_slot", atau akhiran nama "node" */
static uint16_t Parse_NodeIndex(const char *json) {
    int idx = 0;
    if (Parse_JsonInt(json, "c_idx", &idx) && idx >= 1) {
        return (uint16_t)idx;
    }
    if (Parse_JsonInt(json, "vmc_slot", &idx) && idx >= 1) {
        return (uint16_t)idx;
    }

    const char *pn = Find_JsonValuePtr(json, "node");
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

/* Helper untuk mem-parsing paket Node VPD (1..N) beserta ringkasan cluster c_vpd */
static bool Parse_VpdPacket(const char *json) {
    float vpd = g_SysState.current_vpd;
    if (!Parse_JsonFloat(json, "vpd", &vpd)) return false;

    float temp = g_SysState.current_temp;
    float rh   = g_SysState.current_rh;
    Parse_JsonFloat(json, "temp", &temp);
    Parse_JsonFloat(json, "humidity", &rh);

    float c_vpd = vpd, c_temp = temp, c_rh = rh;
    int   c_cnt = 0;
    bool  has_hdr = false;

    if (Parse_JsonInt(json, "c_vpd_cnt", &c_cnt) && c_cnt > 0) {
        has_hdr = true;
        Parse_JsonFloat(json, "c_vpd",  &c_vpd);
        Parse_JsonFloat(json, "c_temp", &c_temp);
        Parse_JsonFloat(json, "c_rh",   &c_rh);
    }

    uint16_t node_idx = Parse_NodeIndex(json);
    Fertigation_UpdateVpdNode(node_idx, vpd, temp, rh,
                              has_hdr, c_vpd, c_temp, c_rh,
                              (uint16_t)c_cnt, osKernelSysTick());
    return true;
}

/* Helper untuk mem-parsing paket 5 sensor Node VMC (1..N) beserta ringkasan cluster c_vmc_avg */
static bool Parse_SoilMoisturePacket(const char *json) {
    const char *p = Find_JsonValuePtr(json, "soil_moisture");
    if (!p || *p != '[') return false;
    p++;

    int act_cnt = -1;
    if (Parse_JsonInt(json, "active_cnt", &act_cnt) && act_cnt == 0) {
        return false;
    }

    float v[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    int count = sscanf(p, "%f,%f,%f,%f,%f",
                       &v[0], &v[1], &v[2], &v[3], &v[4]);
    if (count <= 0) return false;

    /* Utamakan field "vmc_avg" yang sudah dihitung murni dari slot probe aktif oleh NodeVMC */
    float node_avg = 0.0f;
    if (!Parse_JsonFloat(json, "vmc_avg", &node_avg)) {
        int act[5] = {1, 1, 1, 1, 1};
        const char *pa = Find_JsonValuePtr(json, "active_probes");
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

    if (Parse_JsonInt(json, "c_vmc_cnt", &c_cnt) && c_cnt > 0) {
        has_hdr = true;
        Parse_JsonFloat(json, "c_vmc_avg", &c_avg);
        Parse_JsonFloat(json, "c_vmc_min", &c_min);
    }

    uint16_t node_idx = Parse_NodeIndex(json);
    Fertigation_UpdateVmcNode(node_idx, v, node_avg,
                              has_hdr, c_avg, c_min,
                              (uint16_t)c_cnt, osKernelSysTick());
    return true;
}

static void Process_InboundJSON(const char *json) {
    g_SysState.rx_packet_count++;

    /* 1. Sinkronisasi RTC dari ESP32-C3 */
    if (strstr(json, "sync_rtc") != NULL) {
        int jam = 0, menit = 0, detik = 0;
        Parse_JsonInt(json, "h", &jam);
        Parse_JsonInt(json, "m", &menit);
        Parse_JsonInt(json, "s", &detik);

        RTC_TimeTypeDef sTime = {0};
        sTime.Hours      = (uint8_t)jam;
        sTime.Minutes    = (uint8_t)menit;
        sTime.Seconds    = (uint8_t)detik;
        sTime.TimeFormat = RTC_HOURFORMAT_24;
        HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
        printf("[RTC] Sync sukses -> %02d:%02d:%02d\n", jam, menit, detik);
    }

    /* 2. Baca Data Cluster Iklim Mikro (1..N Node VPD) & Cluster Tanah (1..N Node VMC) */
    bool got_vpd  = Parse_VpdPacket(json);
    bool got_soil = Parse_SoilMoisturePacket(json);

    if (got_vpd || got_soil) {
        g_SysState.dynamic_sp = Fertigation_ComputeDynamicSP(g_SysState.current_vpd);
        float error = g_SysState.dynamic_sp - g_SysState.current_moisture;
        const char *action = "idle";

        if (g_SysState.latch_dosing_event) {
            action = "watering";
            g_SysState.latch_dosing_event = 0;
        } else if (g_SysState.latch_nutrient_event) {
            action = "nutrient_dosing";
            g_SysState.latch_nutrient_event = 0;
        } else if (strcmp(g_SysState.status_mesin, "WAIT_ABSORPTION") == 0) {
            action = "within_deadband";
        } else if (error > DEADBAND_PCT) {
            action = "ready_to_water";
        } else {
            action = "within_deadband";
        }

        Report_ControlState(g_SysState.current_vpd, g_SysState.dynamic_sp,
                            g_SysState.current_moisture, error, action);
    }

    /* 3. Update Resep Dinamis (Jika dikirim dari Dashboard) */
    Parse_JsonFloat(json, "vol_air", &g_SysState.recipe_air_L);
    Parse_JsonFloat(json, "vol_a",   &g_SysState.recipe_nut_a_L);
    Parse_JsonFloat(json, "vol_b",   &g_SysState.recipe_nut_b_L);
    Parse_JsonFloat(json, "vol_out", &g_SysState.recipe_out_L);

    /* 4. Perintah Eksekusi Manual & Pergantian Mode (toleran spasi: "siram":1 atau "siram": 1) */
    int cmd_val = 0;
    if (Parse_JsonInt(json, "siram", &cmd_val) && cmd_val == 1) {
        g_SysState.flag_manual_air = 1;
        printf("[CMD] Trigger Manual Siram Air diterima!\n");
    }
    if (Parse_JsonInt(json, "siram_nutrisi", &cmd_val) && cmd_val == 1) {
        g_SysState.flag_manual_nutrisi = 1;
        printf("[CMD] Trigger Manual Siram Nutrisi diterima!\n");
    }
    if (Parse_JsonInt(json, "auto_mode", &cmd_val)) {
        g_SysState.is_auto_mode = (cmd_val != 0) ? 1U : 0U;
        printf("[MODE] Beralih ke %s\n", g_SysState.is_auto_mode ? "OTOMATIS" : "MANUAL");
    }
}

void App_System_Init(void) {
    Actuator_Init();
    Sensors_Init();
    Fertigation_Init();
    UI_Dashboard_Init();
}

void App_TaskTelemetry_Run(void) {
    uint32_t last_tx_time = osKernelSysTick();
    uint32_t last_ui_time = osKernelSysTick();

    HAL_UART_Receive_IT(&huart2, &s_rxByte, 1);
    printf("[SYSTEM] TaskTelemetry Siap di USART2!\n");

    for (;;) {
        /* Pastikan interrupt RX USART2 selalu aktif (auto-recovery jika sempat terkunci saat TX) */
        if (huart2.RxState == HAL_UART_STATE_READY) {
            __HAL_UART_CLEAR_OREFLAG(&huart2);
            huart2.Lock = HAL_UNLOCKED;
            HAL_UART_Receive_IT(&huart2, &s_rxByte, 1);
        }

        uint32_t rx_notif = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
        if (rx_notif > 0) {
            Process_InboundJSON(s_rxReadyBuf);
        }

        /* Evaluasi timeout cluster VPD/VMC & refresh diferensial HMI TFT tiap 250 ms */
        if ((osKernelSysTick() - last_ui_time) >= 250U) {
            Fertigation_RefreshClusterTimeouts(osKernelSysTick());
            UI_Dashboard_Update();
            last_ui_time = osKernelSysTick();
        }

        if ((osKernelSysTick() - last_tx_time) >= 5000U) {
            float vol_kalman = Sensors_UpdateTankKalman(FLUID_WATER);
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

void App_TaskIrrigation_Run(void) {
    static uint8_t  last_minute_triggered = 60;
    static uint8_t  is_waiting_absorption = 0;
    static uint32_t time_start_absorption = 0;

    Actuator_StopAll();

    for (;;) {
        RTC_TimeTypeDef sTime;
        RTC_DateTypeDef sDate;
        HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
        HAL_RTC_GetDate(&hrtc, &sDate, RTC_FORMAT_BIN);

        g_SysState.dynamic_sp = Fertigation_ComputeDynamicSP(g_SysState.current_vpd);

        /* ========================================================
         * RULE 1: TRIGGER NUTRISI AB MIX + SIRKULASI + DISTRIBUSI
         * ======================================================== */
        if (((g_SysState.is_auto_mode && (sTime.Minutes % 30 == 0)) &&
             (sTime.Minutes != last_minute_triggered)) || g_SysState.flag_manual_nutrisi) {

            last_minute_triggered = sTime.Minutes;
            g_SysState.latch_nutrient_event = 1;

            /* Jika tandon mixing kosong, racik Air + Nutrisi A + Nutrisi B terlebih dahulu */
            bool need_refill = Sensors_IsTankEmpty();
            float fill_air   = need_refill ? g_SysState.recipe_air_L   : 0.0f;
            float fill_a     = need_refill ? g_SysState.recipe_nut_a_L : 0.0f;
            float fill_b     = need_refill ? g_SysState.recipe_nut_b_L : 0.0f;

            bool ok = Fertigation_RunCycle(fill_air, fill_a, fill_b, g_SysState.recipe_out_L);

            if (g_SysState.flag_manual_nutrisi) {
                const char *ack = ok
                    ? "{\"type\":\"ack\",\"node\":\"SOGA-CTRL-01\",\"status\":\"DONE\",\"keterangan\":\"Siram Nutrisi AB Sukses\"}\n"
                    : "{\"type\":\"ack\",\"node\":\"SOGA-CTRL-01\",\"status\":\"ERROR\",\"keterangan\":\"Aliran Mampet atau Tandon Kosong\"}\n";
                HAL_UART_Transmit(&huart2, (uint8_t *)ack, strlen(ack), 100);
                g_SysState.flag_manual_nutrisi = 0;
            }

            if (ok) {
                strcpy(g_SysState.status_mesin, is_waiting_absorption ? "WAIT_ABSORPTION" : "STANDBY");
            }
        }

        /* ========================================================
         * RULE 2: TRIGGER PENYIRAMAN BERBASIS VMC & VPD (DWELL TIME)
         * ======================================================== */
        /* Perintah manual "siram":1 langsung mem-bypass masa tunggu resapan (Dwell Time) */
        if (g_SysState.flag_manual_air) {
            is_waiting_absorption          = 0;
            g_SysState.dwell_remaining_sec = 0;
        }

        if (is_waiting_absorption) {
            uint32_t elapsed_ms = osKernelSysTick() - time_start_absorption;
            if (elapsed_ms >= DWELL_TIME_MS) {
                is_waiting_absorption          = 0;
                g_SysState.dwell_remaining_sec = 0;
                strcpy(g_SysState.status_mesin, "STANDBY");
                printf("[IRIGASI] Masa resapan selesai, siap evaluasi sensor kembali.\n");
            } else {
                g_SysState.dwell_remaining_sec = (uint16_t)((DWELL_TIME_MS - elapsed_ms) / 1000UL);
            }
        } else {
            g_SysState.dwell_remaining_sec = 0;
            float threshold = g_SysState.dynamic_sp - DEADBAND_PCT;
            if ((g_SysState.is_auto_mode && (g_SysState.current_moisture < threshold)) ||
                g_SysState.flag_manual_air) {

                g_SysState.latch_dosing_event = 1;
                float topup_air = Sensors_IsTankEmpty() ? g_SysState.recipe_air_L : 0.0f;

                bool ok = Fertigation_RunCycle(topup_air, 0.0f, 0.0f, g_SysState.recipe_out_L);

                if (g_SysState.flag_manual_air) {
                    const char *ack = ok
                        ? "{\"type\":\"ack\",\"node\":\"SOGA-CTRL-01\",\"status\":\"DONE\",\"keterangan\":\"Siram Air Sukses\"}\n"
                        : "{\"type\":\"ack\",\"node\":\"SOGA-CTRL-01\",\"status\":\"ERROR\",\"keterangan\":\"Aliran Mampet atau Tandon Kosong\"}\n";
                    HAL_UART_Transmit(&huart2, (uint8_t *)ack, strlen(ack), 100);
                    g_SysState.flag_manual_air = 0;
                }

                if (ok) {
                    is_waiting_absorption          = 1;
                    time_start_absorption          = osKernelSysTick();
                    g_SysState.dwell_remaining_sec = (uint16_t)(DWELL_TIME_MS / 1000UL);
                    strcpy(g_SysState.status_mesin, "WAIT_ABSORPTION");
                }
            }
        }

        osDelay(1000);
    }
}

/* ============================================================================
 * INTERRUPT CALLBACKS (USART2 & EXTI FLOW SENSOR PB9 / PB10)
 * ============================================================================ */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    if (GPIO_Pin == FLOW1_Pin) {          // PB9: Flow 1 (Percabangan Inlet Mixing)
        Sensors_Flow1_ISR();
    } else if (GPIO_Pin == FLOW2_Pin) {   // PB10: Flow 2 (Jalur Distribusi Irigasi)
        Sensors_Flow2_ISR();
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart) {
    if (huart->Instance == USART2) {
        if (s_rxByte == '\r') {
            /* Abaikan carriage return */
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
