/*
 * ui_dashboard.c
 *
 *  Created on: Oct 17, 2026
 *      Author: SOGA Capstone
 *  Description: HMI Dashboard 320x240 Ramah Petani (versi sederhana) pada
 *               LCD TFT ILI9341 dengan Differential Dirty-Checking
 *               (Zero-Flicker).
 *
 *  Tata letak:
 *    [ Header   ] nama alat | mode | jam
 *    [ Banner   ] status mesin (huruf besar) + 1 baris keterangan
 *    [ 3 Kartu  ] TANAH | AIR TANDON | UDARA  (angka besar, 1 status)
 *    [ Footer   ] jadwal pupuk berikutnya | takaran sekali siram
 *
 *  Prinsip warna (hanya 3 warna makna, sisanya netral):
 *    HIJAU  = aman / cukup
 *    KUNING = perlu perhatian (kering, air sedikit, panas)
 *    MERAH  = bahaya (air habis, pompa bermasalah)
 *    CYAN   = aksen air, abu-abu = label, putih = angka utama
 */

#include "ui_dashboard.h"
#include "soga_params.h"
#include "drv_tft.h"
#include "drv_actuator.h"
#include "drv_sensors.h"
#include "ctrl_fertigation.h"
#include "cmsis_os.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

extern RTC_HandleTypeDef hrtc;

/* ---------------------------- Konstanta layout --------------------------- */
#define UI_CARD_Y        78U
#define UI_CARD_H        116U
#define UI_CARD_W        100U
#define UI_CARD_X_SOIL   4U
#define UI_CARD_X_TANK   110U
#define UI_CARD_X_AIR    216U

#define UI_FOOT_Y        200U
#define UI_FOOT_H        36U
#define UI_FOOT_L_X      4U
#define UI_FOOT_L_W      190U
#define UI_FOOT_R_X      200U
#define UI_FOOT_R_W      116U

#define UI_BANNER_BAR_X  236U
#define UI_BANNER_BAR_Y  34U
#define UI_BANNER_BAR_W  72U
#define UI_BANNER_BAR_H  12U

typedef enum {
    BANNER_IDLE = 0,
    BANNER_WORKING,
    BANNER_WAIT,
    BANNER_FAULT
} BannerKind_t;

/* Cache state sebelumnya agar SPI hanya menggambar ulang elemen yang berubah */
typedef struct {
    uint8_t  initialized;

    /* Header */
    uint8_t  is_auto_mode;
    uint8_t  rtc_min;
    uint8_t  rtc_hour;

    /* Banner */
    char     status_mesin[32];
    char     sub_text[52];
    int16_t  bar_pct;            /* -1 = bar tidak sedang ditampilkan */

    /* Kartu Tanah */
    uint8_t  soil_state;         /* 0 = sensor mati, 1 = kering, 2 = cukup */
    int32_t  soil_pct;
    int32_t  soil_thresh;

    /* Kartu Tandon */
    uint8_t  tank_state;         /* 0 = ok, 1 = sedikit, 2 = habis */
    int32_t  tank_pct;
    int32_t  tank_vol;
    int32_t  tank_times;

    /* Kartu Udara */
    int32_t  air_temp;
    int32_t  air_rh;
    uint8_t  air_band;

    /* Footer */
    char     sched_text[24];
    int32_t  rec_out_deci;

    /* Warna border kartu (indikator status) */
    uint16_t card_border[3];
} UiCache_t;

static UiCache_t s_cache;

/* ------------------------------ Fungsi bantu ----------------------------- */

/* Tulis teks dengan lebar tetap (dipad spasi) agar sisa teks lama terhapus */
static void DrawPad(uint16_t x, uint16_t y, const char *s,
                    uint16_t fg, uint16_t bg, uint8_t scale, uint8_t chars) {
    char b[40];
    if (chars > 39U) {
        chars = 39U;
    }
    snprintf(b, sizeof(b), "%-*.*s", (int)chars, (int)chars, s);
    TFT_DrawString(x, y, b, fg, bg, scale);
}

/* Pemetaan status mesin -> label besar & warna banner */
static void GetBannerStyle(const char *status,
                           const char **out_label,
                           BannerKind_t *out_kind,
                           uint16_t *out_fill,
                           uint16_t *out_border,
                           uint16_t *out_fg) {
    *out_kind = BANNER_WORKING;
    *out_fill   = TFT_COLOR_DARK_BLUE;
    *out_border = TFT_COLOR_CYAN;
    *out_fg     = TFT_COLOR_WHITE;

    if (strcmp(status, "DOSING_AIR_BAKU") == 0) {
        *out_label = "ISI AIR";
    } else if (strcmp(status, "DOSING_NUTRISI_A") == 0 ||
               strcmp(status, "DOSING_NUTRISI_B") == 0) {
        *out_label = "CAMPUR PUPUK";
    } else if (strcmp(status, "MIXING_CIRCULATION") == 0) {
        *out_label = "ADUK PUPUK";
    } else if (strcmp(status, "DISTRIBUSI_LAHAN") == 0) {
        *out_label = "MENYIRAM";
    } else if (strcmp(status, "WAIT_ABSORPTION") == 0) {
        *out_label  = "AIR MERESAP";
        *out_kind   = BANNER_WAIT;
        *out_fill   = TFT_COLOR_DARK_AMBER;
        *out_border = TFT_COLOR_AMBER;
        *out_fg     = TFT_COLOR_YELLOW;
    } else if (strncmp(status, "FAULT", 5) == 0) {
        *out_label  = "CEK POMPA!";
        *out_kind   = BANNER_FAULT;
        *out_fill   = TFT_COLOR_DARK_RED;
        *out_border = TFT_COLOR_RED;
        *out_fg     = TFT_COLOR_WHITE;
    } else {
        *out_label  = "SIAP / AMAN";
        *out_kind   = BANNER_IDLE;
        *out_fill   = TFT_COLOR_DARK_GREEN;
        *out_border = TFT_COLOR_EMERALD;
        *out_fg     = TFT_COLOR_EMERALD;
    }
}

/* Bar horizontal (dengan garis batas target opsional) */
static void DrawHorizontalBar(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                              float pct, float marker_pct,
                              uint16_t fill_color, uint16_t bg_color, uint16_t marker_color) {
    if (pct < 0.0f)   pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;

    uint16_t inner_w = (w > 2U) ? (w - 2U) : w;
    uint16_t inner_h = (h > 2U) ? (h - 2U) : h;
    uint16_t fill_w  = (uint16_t)((pct * (float)inner_w) / 100.0f);

    TFT_DrawRect(x, y, w, h, TFT_COLOR_BORDER);
    if (fill_w > 0U) {
        TFT_FillRect(x + 1U, y + 1U, fill_w, inner_h, fill_color);
    }
    if (fill_w < inner_w) {
        TFT_FillRect(x + 1U + fill_w, y + 1U, inner_w - fill_w, inner_h, bg_color);
    }

    if (marker_pct > 0.0f && marker_pct <= 100.0f) {
        uint16_t mx = x + 1U + (uint16_t)((marker_pct * (float)(inner_w - 1U)) / 100.0f);
        TFT_DrawVLine(mx, y + 1U, inner_h, marker_color);
    }
}

/* Kerangka kartu: isi + judul kecil abu-abu */
static void DrawCardFrame(uint16_t x, const char *title) {
    TFT_FillRect(x, UI_CARD_Y, UI_CARD_W, UI_CARD_H, TFT_COLOR_BG_CARD);
    TFT_DrawRect(x, UI_CARD_Y, UI_CARD_W, UI_CARD_H, TFT_COLOR_BORDER);
    TFT_DrawString(x + 6U, UI_CARD_Y + 6U, title, TFT_COLOR_MUTED, TFT_COLOR_BG_CARD, 1U);
}

/* Warna border kartu = indikator status (hijau/kuning/merah) */
static void SetCardBorder(uint8_t card_idx, uint16_t x, uint16_t color) {
    if (s_cache.card_border[card_idx] != color) {
        s_cache.card_border[card_idx] = color;
        TFT_DrawRect(x, UI_CARD_Y, UI_CARD_W, UI_CARD_H, color);
    }
}

/* ---------------------------------- Init --------------------------------- */
void UI_Dashboard_Init(void) {
    memset(&s_cache, 0xFF, sizeof(s_cache));
    s_cache.initialized     = 1U;
    s_cache.status_mesin[0] = '\0';
    s_cache.sub_text[0]     = '\0';
    s_cache.sched_text[0]   = '\0';
    s_cache.bar_pct         = -1;

    TFT_Init();
    TFT_FillScreen(TFT_COLOR_BG_MAIN);

    /* 1. Header statis */
    TFT_FillRect(0U, 0U, TFT_WIDTH, 22U, TFT_COLOR_BG_HEADER);
    TFT_DrawHLine(0U, 22U, TFT_WIDTH, TFT_COLOR_BORDER);
    TFT_DrawString(6U, 7U, "SOGA SMART FARM", TFT_COLOR_CYAN, TFT_COLOR_BG_HEADER, 1U);

    /* 2. Tiga kartu utama */
    DrawCardFrame(UI_CARD_X_SOIL, "TANAH");
    DrawCardFrame(UI_CARD_X_TANK, "AIR TANDON");
    DrawCardFrame(UI_CARD_X_AIR,  "UDARA");
    TFT_DrawString(UI_CARD_X_AIR + 6U, UI_CARD_Y + 74U, "KELEMBAPAN",
                   TFT_COLOR_MUTED, TFT_COLOR_BG_CARD, 1U);

    /* 3. Footer */
    TFT_FillRect(UI_FOOT_L_X, UI_FOOT_Y, UI_FOOT_L_W, UI_FOOT_H, TFT_COLOR_BG_CARD);
    TFT_DrawRect(UI_FOOT_L_X, UI_FOOT_Y, UI_FOOT_L_W, UI_FOOT_H, TFT_COLOR_BORDER);
    TFT_DrawString(UI_FOOT_L_X + 6U, UI_FOOT_Y + 5U, "PUPUK BERIKUTNYA",
                   TFT_COLOR_MUTED, TFT_COLOR_BG_CARD, 1U);

    TFT_FillRect(UI_FOOT_R_X, UI_FOOT_Y, UI_FOOT_R_W, UI_FOOT_H, TFT_COLOR_BG_CARD);
    TFT_DrawRect(UI_FOOT_R_X, UI_FOOT_Y, UI_FOOT_R_W, UI_FOOT_H, TFT_COLOR_BORDER);
    TFT_DrawString(UI_FOOT_R_X + 6U, UI_FOOT_Y + 5U, "SEKALI SIRAM",
                   TFT_COLOR_MUTED, TFT_COLOR_BG_CARD, 1U);

    UI_Dashboard_Update();
}

/* --------------------------------- Update -------------------------------- */
void UI_Dashboard_Update(void) {
    if (!s_cache.initialized) {
        UI_Dashboard_Init();
        return;
    }

    char buf[56];

    /* Nilai bersama */
    float   thresh   = g_SysState.dynamic_sp - g_Params.deadband_pct;
    int32_t thresh_i = (int32_t)(thresh + 0.5f);
    uint16_t on_cnt  = g_SysState.vmc_online_count;
    uint8_t is_dry   = (on_cnt > 0U && Fertigation_GetMoisturePV() < thresh) ? 1U : 0U;

    /* ====================================================================
     * 1. HEADER: MODE + JAM (tanpa detik agar layar lebih tenang)
     * ==================================================================== */
    if (s_cache.is_auto_mode != g_SysState.is_auto_mode) {
        s_cache.is_auto_mode = g_SysState.is_auto_mode;
        if (s_cache.is_auto_mode) {
            TFT_DrawBadge(108U, 3U, 68U, 15U,
                          TFT_COLOR_DARK_GREEN, TFT_COLOR_EMERALD,
                          "OTOMATIS", TFT_COLOR_WHITE, 1U);
        } else {
            TFT_DrawBadge(108U, 3U, 68U, 15U,
                          TFT_COLOR_DARK_AMBER, TFT_COLOR_AMBER,
                          "MANUAL", TFT_COLOR_WHITE, 1U);
        }
        s_cache.sched_text[0] = '\0';   /* paksa refresh footer */
        s_cache.sub_text[0]   = '\0';   /* paksa refresh keterangan banner */
    }

    RTC_TimeTypeDef sTime = {0};
    RTC_DateTypeDef sDate = {0};
    HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
    HAL_RTC_GetDate(&hrtc, &sDate, RTC_FORMAT_BIN);   /* wajib setelah GetTime */

    if (sTime.Minutes != s_cache.rtc_min || sTime.Hours != s_cache.rtc_hour) {
        s_cache.rtc_min  = sTime.Minutes;
        s_cache.rtc_hour = sTime.Hours;
        snprintf(buf, sizeof(buf), "%02u:%02u WIB",
                 (unsigned int)sTime.Hours, (unsigned int)sTime.Minutes);
        TFT_DrawString(260U, 7U, buf, TFT_COLOR_WHITE, TFT_COLOR_BG_HEADER, 1U);
    }

    /* ====================================================================
     * 2. BANNER STATUS (label besar + 1 baris keterangan)
     * ==================================================================== */
    const char  *label = NULL;
    BannerKind_t kind  = BANNER_IDLE;
    uint16_t b_fill = 0, b_border = 0, b_fg = 0;
    GetBannerStyle(g_SysState.status_mesin, &label, &kind, &b_fill, &b_border, &b_fg);

    if (strcmp(s_cache.status_mesin, g_SysState.status_mesin) != 0) {
        strncpy(s_cache.status_mesin, g_SysState.status_mesin, sizeof(s_cache.status_mesin) - 1U);
        s_cache.status_mesin[sizeof(s_cache.status_mesin) - 1U] = '\0';

        TFT_FillRect(5U, 27U, 310U, 44U, b_fill);
        TFT_DrawRect(4U, 26U, 312U, 46U, b_border);
        DrawPad(12U, 30U, label, b_fg, b_fill, 3U, 12U);

        s_cache.sub_text[0] = '\0';
        s_cache.bar_pct     = -1;   /* banner digambar ulang -> bar hilang */
    }

    /* Susun keterangan sesuai situasi */
    uint8_t  dosing_act = g_DosingProg.is_active;
    uint16_t sub_fg     = TFT_COLOR_WHITE;
    char     sub[52];

    if (kind == BANNER_FAULT) {
        snprintf(sub, sizeof(sub), "Periksa pompa, selang, dan sumber air");
    } else if (dosing_act) {
        snprintf(sub, sizeof(sub), "Takaran: %4.1f dari %4.1f liter",
                 g_DosingProg.current_liters, g_DosingProg.target_liters);
    } else if (kind == BANNER_WAIT) {
        uint16_t rem_m = g_SysState.dwell_remaining_sec / 60U;
        uint16_t rem_s = g_SysState.dwell_remaining_sec % 60U;
        snprintf(sub, sizeof(sub), "Menunggu air meresap, cek lagi %02u:%02u",
                 (unsigned int)rem_m, (unsigned int)rem_s);
        sub_fg = TFT_COLOR_YELLOW;
    } else if (kind == BANNER_WORKING) {
        snprintf(sub, sizeof(sub), "Sedang bekerja, mohon tunggu");
    } else if (!g_SysState.is_auto_mode) {
        snprintf(sub, sizeof(sub), "Mode manual: kontrol dari tombol / aplikasi");
        sub_fg = TFT_COLOR_YELLOW;
    } else if (on_cnt == 0U) {
        snprintf(sub, sizeof(sub), "Sensor tanah tidak terbaca");
        sub_fg = TFT_COLOR_MUTED;
    } else if (is_dry) {
        snprintf(sub, sizeof(sub), "Tanah kering, penyiraman segera dimulai");
        sub_fg = TFT_COLOR_YELLOW;
    } else {
        snprintf(sub, sizeof(sub), "Tanah masih cukup air, tidak perlu disiram");
    }

    if (strcmp(s_cache.sub_text, sub) != 0) {
        strncpy(s_cache.sub_text, sub, sizeof(s_cache.sub_text) - 1U);
        s_cache.sub_text[sizeof(s_cache.sub_text) - 1U] = '\0';
        DrawPad(12U, 60U, sub, sub_fg, b_fill, 1U, 47U);
    }

    /* Bar progres takaran hanya saat sedang menakar */
    if (dosing_act) {
        float targ = (g_DosingProg.target_liters > 0.001f) ? g_DosingProg.target_liters : 1.0f;
        float pct  = (g_DosingProg.current_liters / targ) * 100.0f;
        if (pct < 0.0f)   pct = 0.0f;
        if (pct > 100.0f) pct = 100.0f;
        int16_t pct_i = (int16_t)(pct + 0.5f);
        if (s_cache.bar_pct != pct_i) {
            s_cache.bar_pct = pct_i;
            DrawHorizontalBar(UI_BANNER_BAR_X, UI_BANNER_BAR_Y,
                              UI_BANNER_BAR_W, UI_BANNER_BAR_H,
                              pct, 0.0f,
                              TFT_COLOR_CYAN, TFT_COLOR_BG_MAIN, TFT_COLOR_WHITE);
        }
    } else if (s_cache.bar_pct != -1) {
        s_cache.bar_pct = -1;
        TFT_FillRect(UI_BANNER_BAR_X, UI_BANNER_BAR_Y,
                     UI_BANNER_BAR_W, UI_BANNER_BAR_H, b_fill);
    }

    /* ====================================================================
     * 3. KARTU TANAH
     * ==================================================================== */
    {
        const uint16_t cx = UI_CARD_X_SOIL;
        const uint16_t cy = UI_CARD_Y;

        uint8_t  st     = (on_cnt == 0U) ? 0U : (is_dry ? 1U : 2U);
        int32_t  soil_i = (int32_t)(g_SysState.current_moisture + 0.5f);

        if (s_cache.soil_state  != st     ||
            s_cache.soil_pct    != soil_i ||
            s_cache.soil_thresh != thresh_i) {
            s_cache.soil_state  = st;
            s_cache.soil_pct    = soil_i;
            s_cache.soil_thresh = thresh_i;

            uint16_t col = (st == 0U) ? TFT_COLOR_MUTED
                         : (st == 1U) ? TFT_COLOR_AMBER
                                      : TFT_COLOR_EMERALD;

            if (st == 0U) {
                snprintf(buf, sizeof(buf), "--");
            } else {
                snprintf(buf, sizeof(buf), "%ld%%", (long)soil_i);
            }
            DrawPad(cx + 6U, cy + 22U, buf, col, TFT_COLOR_BG_CARD, 3U, 5U);

            const char *txt = (st == 0U) ? "SENSOR MATI"
                            : (st == 1U) ? "PERLU SIRAM!"
                                         : "TANAH CUKUP";
            DrawPad(cx + 6U, cy + 54U, txt, col, TFT_COLOR_BG_CARD, 1U, 14U);

            DrawHorizontalBar(cx + 6U, cy + 70U, 88U, 12U,
                              (st == 0U) ? 0.0f : g_SysState.current_moisture,
                              thresh, col, TFT_COLOR_BG_MAIN, TFT_COLOR_WHITE);

            snprintf(buf, sizeof(buf), "Batas siram %ld%%", (long)thresh_i);
            DrawPad(cx + 6U, cy + 90U, buf, TFT_COLOR_MUTED, TFT_COLOR_BG_CARD, 1U, 15U);

            SetCardBorder(0U, cx, (st == 1U) ? TFT_COLOR_AMBER
                                : (st == 2U) ? TFT_COLOR_EMERALD
                                             : TFT_COLOR_BORDER);
        }
    }

    /* ====================================================================
     * 4. KARTU AIR TANDON
     * ==================================================================== */
    {
        const uint16_t cx = UI_CARD_X_TANK;
        const uint16_t cy = UI_CARD_Y;

        float level_cm = g_Params.tank_height_cm - g_TankKalman.distance_raw_cm;
        if (level_cm < 0.0f)           level_cm = 0.0f;
        if (level_cm > g_Params.tank_height_cm) level_cm = g_Params.tank_height_cm;
        float   tank_pct_f = (level_cm / g_Params.tank_height_cm) * 100.0f;
        int32_t pct_i      = (int32_t)(tank_pct_f + 0.5f);
        int32_t vol_i      = (int32_t)(g_TankKalman.volume_est_liters + 0.5f);
        uint8_t empty      = Sensors_IsTankEmpty() ? 1U : 0U;
        uint8_t st         = empty ? 2U : ((tank_pct_f < 25.0f) ? 1U : 0U);

        int32_t times = -1;
        if (g_SysState.recipe_out_L > 0.1f) {
            times = (int32_t)(g_TankKalman.volume_est_liters / g_SysState.recipe_out_L);
            if (times < 0)  times = 0;
            if (times > 99) times = 99;
        }

        if (s_cache.tank_state != st    ||
            s_cache.tank_pct   != pct_i ||
            s_cache.tank_vol   != vol_i ||
            s_cache.tank_times != times) {
            s_cache.tank_state = st;
            s_cache.tank_pct   = pct_i;
            s_cache.tank_vol   = vol_i;
            s_cache.tank_times = times;

            uint16_t col = (st == 2U) ? TFT_COLOR_RED
                         : (st == 1U) ? TFT_COLOR_AMBER
                                      : TFT_COLOR_CYAN;

            snprintf(buf, sizeof(buf), "%ldL", (long)vol_i);
            DrawPad(cx + 6U, cy + 22U, buf, col, TFT_COLOR_BG_CARD, 3U, 5U);

            const char *txt = (st == 2U) ? "AIR HABIS!"
                            : (st == 1U) ? "AIR SEDIKIT"
                                         : "AIR CUKUP";
            DrawPad(cx + 6U, cy + 54U, txt, col, TFT_COLOR_BG_CARD, 1U, 14U);

            DrawHorizontalBar(cx + 6U, cy + 70U, 88U, 12U,
                              tank_pct_f, 0.0f,
                              col, TFT_COLOR_BG_MAIN, TFT_COLOR_WHITE);

            if (times >= 0) {
                snprintf(buf, sizeof(buf), "Cukup %ldx siram", (long)times);
            } else {
                buf[0] = '\0';
            }
            DrawPad(cx + 6U, cy + 90U, buf, TFT_COLOR_MUTED, TFT_COLOR_BG_CARD, 1U, 15U);

            SetCardBorder(1U, cx, (st == 2U) ? TFT_COLOR_RED
                                : (st == 1U) ? TFT_COLOR_AMBER
                                             : TFT_COLOR_EMERALD);
        }
    }

    /* ====================================================================
     * 5. KARTU UDARA (suhu besar + kelembapan)
     * ==================================================================== */
    {
        const uint16_t cx = UI_CARD_X_AIR;
        const uint16_t cy = UI_CARD_Y;

        int32_t temp_i = (int32_t)lroundf(g_SysState.current_temp);
        int32_t rh_i   = (int32_t)lroundf(g_SysState.current_rh);

        uint8_t band = 1U;   /* 0 = terlalu lembap, 1 = ideal, 2 = panas/kering */
        if (g_SysState.current_vpd < 0.5f) {
            band = 0U;
        } else if (g_SysState.current_vpd > 1.5f) {
            band = 2U;
        }

        if (s_cache.air_temp != temp_i ||
            s_cache.air_rh   != rh_i   ||
            s_cache.air_band != band) {
            s_cache.air_temp = temp_i;
            s_cache.air_rh   = rh_i;
            s_cache.air_band = band;

            uint16_t t_col = (g_SysState.current_temp > 33.0f) ? TFT_COLOR_AMBER
                                                               : TFT_COLOR_WHITE;
            snprintf(buf, sizeof(buf), "%ldC", (long)temp_i);
            DrawPad(cx + 6U, cy + 22U, buf, t_col, TFT_COLOR_BG_CARD, 3U, 5U);

            uint16_t b_col = (band == 1U) ? TFT_COLOR_EMERALD : TFT_COLOR_AMBER;
            const char *txt = (band == 0U) ? "TERLALU LEMBAP"
                            : (band == 2U) ? "PANAS & KERING"
                                           : "SEJUK & IDEAL";
            DrawPad(cx + 6U, cy + 54U, txt, b_col, TFT_COLOR_BG_CARD, 1U, 14U);

            snprintf(buf, sizeof(buf), "%ld%%", (long)rh_i);
            DrawPad(cx + 6U, cy + 88U, buf, TFT_COLOR_CYAN, TFT_COLOR_BG_CARD, 2U, 7U);

            SetCardBorder(2U, cx, b_col);
        }
    }

    /* ====================================================================
     * 6. FOOTER: JADWAL PUPUK BERIKUTNYA + TAKARAN SEKALI SIRAM
     * ==================================================================== */
    {
        char sched[24];
        if (g_SysState.is_auto_mode) {
            /* Pemberian nutrisi tiap g_Params.nutrient_interval_min menit (berbasis menit-dalam-hari) */
            uint32_t iv      = (g_Params.nutrient_interval_min < 1U) ? 30U : g_Params.nutrient_interval_min;
            uint32_t now_min = ((uint32_t)sTime.Hours * 60U) + sTime.Minutes;
            uint32_t nxt_min = ((now_min / iv) + 1U) * iv;
            uint32_t rem_m   = nxt_min - now_min;
            uint32_t next_h  = (nxt_min / 60U) % 24U;
            uint32_t next_m  = nxt_min % 60U;
            snprintf(sched, sizeof(sched), "%02u:%02u - %2u mnt",
                     (unsigned int)next_h, (unsigned int)next_m, (unsigned int)rem_m);
        } else {
            snprintf(sched, sizeof(sched), "TIDAK AKTIF");
        }

        if (strcmp(s_cache.sched_text, sched) != 0) {
            strncpy(s_cache.sched_text, sched, sizeof(s_cache.sched_text) - 1U);
            s_cache.sched_text[sizeof(s_cache.sched_text) - 1U] = '\0';
            DrawPad(UI_FOOT_L_X + 6U, UI_FOOT_Y + 17U, sched,
                    g_SysState.is_auto_mode ? TFT_COLOR_WHITE : TFT_COLOR_MUTED,
                    TFT_COLOR_BG_CARD, 2U, 14U);
        }

        int32_t r_out = (int32_t)(g_SysState.recipe_out_L * 10.0f + 0.5f);
        if (s_cache.rec_out_deci != r_out) {
            s_cache.rec_out_deci = r_out;
            snprintf(buf, sizeof(buf), "%4.1f L", g_SysState.recipe_out_L);
            DrawPad(UI_FOOT_R_X + 6U, UI_FOOT_Y + 17U, buf,
                    TFT_COLOR_CYAN, TFT_COLOR_BG_CARD, 2U, 8U);
        }
    }
}