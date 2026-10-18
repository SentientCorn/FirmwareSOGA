/*
 * drv_tft.h
 *
 *  Created on: Oct 17, 2026
 *      Author: SOGA Capstone
 *  Description: Driver LCD TFT SPI ILI9341 (320x240 Landscape RGB565)
 *               dengan rendering karakter berbasis blok anti-flicker.
 */

#ifndef INC_DRV_TFT_H_
#define INC_DRV_TFT_H_

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

/* Resolusi layar dalam orientasi Landscape */
#define TFT_WIDTH               320
#define TFT_HEIGHT              240

/* Orientasi MADCTL (0x28 = Landscape Normal BGR, 0xE8 = Landscape Flip 180 BGR) */
#define TFT_MADCTL_LANDSCAPE    0x28U

/* Palet Warna Industrial SCADA (RGB565) */
#define TFT_COLOR_BG_MAIN       0x0862U  /* Deep Slate Navy (#080C10) */
#define TFT_COLOR_BG_CARD       0x10E4U  /* Card Panel Dark (#101C20) */
#define TFT_COLOR_BG_HEADER     0x18E6U  /* Header Bar Navy (#181C30) */
#define TFT_COLOR_BG_MUTED      0x2124U  /* Inactive Pill Fill      */
#define TFT_COLOR_BORDER        0x2987U  /* Panel Steel Border      */

#define TFT_COLOR_WHITE         0xFFFFU
#define TFT_COLOR_BLACK         0x0000U
#define TFT_COLOR_MUTED         0x9CD3U  /* Muted Gray Label        */
#define TFT_COLOR_CYAN          0x07FFU  /* Electric Cyan Accent    */
#define TFT_COLOR_EMERALD       0x07E8U  /* Active / Normal Green   */
#define TFT_COLOR_DARK_GREEN    0x03E4U  /* Dark Green Badge Fill   */
#define TFT_COLOR_AMBER         0xFD20U  /* Warning / Manual Amber  */
#define TFT_COLOR_DARK_AMBER    0x82C0U  /* Dark Amber Badge Fill   */
#define TFT_COLOR_RED           0xF986U  /* Fault / Empty Alarm Red */
#define TFT_COLOR_DARK_RED      0x7800U  /* Dark Red Alarm Fill     */
#define TFT_COLOR_BLUE          0x2D7FU  /* Water / Dosing Blue     */
#define TFT_COLOR_DARK_BLUE     0x1210U  /* Dark Blue Badge Fill    */
#define TFT_COLOR_PURPLE        0xC99FU  /* Mixing Circulation      */
#define TFT_COLOR_DARK_PURPLE   0x5090U  /* Dark Purple Badge Fill  */
#define TFT_COLOR_YELLOW        0xFFE0U

void TFT_Init(void);
void TFT_SetBacklight(bool on);
void TFT_FillScreen(uint16_t color);
void TFT_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void TFT_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void TFT_DrawHLine(uint16_t x, uint16_t y, uint16_t w, uint16_t color);
void TFT_DrawVLine(uint16_t x, uint16_t y, uint16_t h, uint16_t color);

/* Rendering teks anti-flicker (langsung menulis foreground & background per karakter) */
void TFT_DrawChar(uint16_t x, uint16_t y, char c, uint16_t fg, uint16_t bg, uint8_t scale);
void TFT_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale);

/* Helper menggambar teks rata-tengah di dalam kotak (badge/pill) */
void TFT_DrawBadge(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                   uint16_t fill_color, uint16_t border_color,
                   const char *label, uint16_t text_color, uint8_t scale);

#endif /* INC_DRV_TFT_H_ */

