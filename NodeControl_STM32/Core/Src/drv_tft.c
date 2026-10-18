/*
 * drv_tft.c
 *
 *  Created on: Oct 17, 2026
 *      Author: SOGA Capstone
 *  Description: Implementasi Driver ILI9341 SPI1 (PA5/PA6/PA7, CS=PA4, DC=PB0, RST=PB1, LED=PA1)
 */

#include "drv_tft.h"
#include <string.h>

extern SPI_HandleTypeDef hspi1;

/* Buffer statis untuk operasi blok agar hemat stack FreeRTOS & bebas flicker */
static uint8_t s_spiChunkBuf[512];
static uint8_t s_charPixelBuf[6 * 3 * 8 * 3 * 2]; /* Maks scale = 3 (18x24 px * 2 byte) */

/* Font standar 5x7 ASCII (0x20 spasi s/d 0x7E '~') */
static const uint8_t s_font5x7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, /* 0x20 ' ' */
    {0x00, 0x00, 0x5F, 0x00, 0x00}, /* 0x21 '!' */
    {0x00, 0x07, 0x00, 0x07, 0x00}, /* 0x22 '"' */
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, /* 0x23 '#' */
    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, /* 0x24 '$' */
    {0x23, 0x13, 0x08, 0x64, 0x62}, /* 0x25 '%' */
    {0x36, 0x49, 0x55, 0x22, 0x50}, /* 0x26 '&' */
    {0x00, 0x05, 0x03, 0x00, 0x00}, /* 0x27 ''' */
    {0x00, 0x1C, 0x22, 0x41, 0x00}, /* 0x28 '(' */
    {0x00, 0x41, 0x22, 0x1C, 0x00}, /* 0x29 ')' */
    {0x14, 0x08, 0x3E, 0x08, 0x14}, /* 0x2A '*' */
    {0x08, 0x08, 0x3E, 0x08, 0x08}, /* 0x2B '+' */
    {0x00, 0x50, 0x30, 0x00, 0x00}, /* 0x2C ',' */
    {0x08, 0x08, 0x08, 0x08, 0x08}, /* 0x2D '-' */
    {0x00, 0x60, 0x60, 0x00, 0x00}, /* 0x2E '.' */
    {0x20, 0x10, 0x08, 0x04, 0x02}, /* 0x2F '/' */
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, /* 0x30 '0' */
    {0x00, 0x42, 0x7F, 0x40, 0x00}, /* 0x31 '1' */
    {0x42, 0x61, 0x51, 0x49, 0x46}, /* 0x32 '2' */
    {0x21, 0x41, 0x45, 0x4B, 0x31}, /* 0x33 '3' */
    {0x18, 0x14, 0x12, 0x7F, 0x10}, /* 0x34 '4' */
    {0x27, 0x45, 0x45, 0x45, 0x39}, /* 0x35 '5' */
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, /* 0x36 '6' */
    {0x01, 0x71, 0x09, 0x05, 0x03}, /* 0x37 '7' */
    {0x36, 0x49, 0x49, 0x49, 0x36}, /* 0x38 '8' */
    {0x06, 0x49, 0x49, 0x29, 0x1E}, /* 0x39 '9' */
    {0x00, 0x36, 0x36, 0x00, 0x00}, /* 0x3A ':' */
    {0x00, 0x56, 0x36, 0x00, 0x00}, /* 0x3B ';' */
    {0x08, 0x14, 0x22, 0x41, 0x00}, /* 0x3C '<' */
    {0x14, 0x14, 0x14, 0x14, 0x14}, /* 0x3D '=' */
    {0x00, 0x41, 0x22, 0x14, 0x08}, /* 0x3E '>' */
    {0x02, 0x01, 0x51, 0x09, 0x06}, /* 0x3F '?' */
    {0x32, 0x49, 0x79, 0x41, 0x3E}, /* 0x40 '@' */
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, /* 0x41 'A' */
    {0x7F, 0x49, 0x49, 0x49, 0x36}, /* 0x42 'B' */
    {0x3E, 0x41, 0x41, 0x41, 0x22}, /* 0x43 'C' */
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, /* 0x44 'D' */
    {0x7F, 0x49, 0x49, 0x49, 0x41}, /* 0x45 'E' */
    {0x7F, 0x09, 0x09, 0x09, 0x01}, /* 0x46 'F' */
    {0x3E, 0x41, 0x49, 0x49, 0x7A}, /* 0x47 'G' */
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, /* 0x48 'H' */
    {0x00, 0x41, 0x7F, 0x41, 0x00}, /* 0x49 'I' */
    {0x20, 0x40, 0x41, 0x3F, 0x01}, /* 0x4A 'J' */
    {0x7F, 0x08, 0x14, 0x22, 0x41}, /* 0x4B 'K' */
    {0x7F, 0x40, 0x40, 0x40, 0x40}, /* 0x4C 'L' */
    {0x7F, 0x02, 0x0C, 0x02, 0x7F}, /* 0x4D 'M' */
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, /* 0x4E 'N' */
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, /* 0x4F 'O' */
    {0x7F, 0x09, 0x09, 0x09, 0x06}, /* 0x50 'P' */
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, /* 0x51 'Q' */
    {0x7F, 0x09, 0x19, 0x29, 0x46}, /* 0x52 'R' */
    {0x46, 0x49, 0x49, 0x49, 0x31}, /* 0x53 'S' */
    {0x01, 0x01, 0x7F, 0x01, 0x01}, /* 0x54 'T' */
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, /* 0x55 'U' */
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, /* 0x56 'V' */
    {0x3F, 0x40, 0x38, 0x40, 0x3F}, /* 0x57 'W' */
    {0x63, 0x14, 0x08, 0x14, 0x63}, /* 0x58 'X' */
    {0x07, 0x08, 0x70, 0x08, 0x07}, /* 0x59 'Y' */
    {0x61, 0x51, 0x49, 0x45, 0x43}, /* 0x5A 'Z' */
    {0x00, 0x7F, 0x41, 0x41, 0x00}, /* 0x5B '[' */
    {0x02, 0x04, 0x08, 0x10, 0x20}, /* 0x5C '\' */
    {0x00, 0x41, 0x41, 0x7F, 0x00}, /* 0x5D ']' */
    {0x04, 0x02, 0x01, 0x02, 0x04}, /* 0x5E '^' */
    {0x40, 0x40, 0x40, 0x40, 0x40}, /* 0x5F '_' */
    {0x00, 0x01, 0x02, 0x04, 0x00}, /* 0x60 '`' */
    {0x20, 0x54, 0x54, 0x54, 0x78}, /* 0x61 'a' */
    {0x7F, 0x48, 0x44, 0x44, 0x38}, /* 0x62 'b' */
    {0x38, 0x44, 0x44, 0x44, 0x20}, /* 0x63 'c' */
    {0x38, 0x44, 0x44, 0x48, 0x7F}, /* 0x64 'd' */
    {0x38, 0x54, 0x54, 0x54, 0x18}, /* 0x65 'e' */
    {0x08, 0x7E, 0x09, 0x01, 0x02}, /* 0x66 'f' */
    {0x0C, 0x52, 0x52, 0x52, 0x3E}, /* 0x67 'g' */
    {0x7F, 0x08, 0x04, 0x04, 0x78}, /* 0x68 'h' */
    {0x00, 0x44, 0x7D, 0x40, 0x00}, /* 0x69 'i' */
    {0x20, 0x40, 0x44, 0x3D, 0x00}, /* 0x6A 'j' */
    {0x7F, 0x10, 0x28, 0x44, 0x00}, /* 0x6B 'k' */
    {0x00, 0x41, 0x7F, 0x40, 0x00}, /* 0x6C 'l' */
    {0x7C, 0x04, 0x18, 0x04, 0x78}, /* 0x6D 'm' */
    {0x7C, 0x08, 0x04, 0x04, 0x78}, /* 0x6E 'n' */
    {0x38, 0x44, 0x44, 0x44, 0x38}, /* 0x6F 'o' */
    {0x7C, 0x14, 0x14, 0x14, 0x08}, /* 0x70 'p' */
    {0x08, 0x14, 0x14, 0x18, 0x7C}, /* 0x71 'q' */
    {0x7C, 0x08, 0x04, 0x04, 0x08}, /* 0x72 'r' */
    {0x48, 0x54, 0x54, 0x54, 0x20}, /* 0x73 's' */
    {0x04, 0x3F, 0x44, 0x40, 0x20}, /* 0x74 't' */
    {0x3C, 0x40, 0x40, 0x20, 0x7C}, /* 0x75 'u' */
    {0x1C, 0x20, 0x40, 0x20, 0x1C}, /* 0x76 'v' */
    {0x3C, 0x40, 0x30, 0x40, 0x3C}, /* 0x77 'w' */
    {0x44, 0x28, 0x10, 0x28, 0x44}, /* 0x78 'x' */
    {0x0C, 0x50, 0x50, 0x50, 0x3C}, /* 0x79 'y' */
    {0x44, 0x64, 0x54, 0x4C, 0x44}, /* 0x7A 'z' */
    {0x00, 0x08, 0x36, 0x41, 0x00}, /* 0x7B '{' */
    {0x00, 0x00, 0x7F, 0x00, 0x00}, /* 0x7C '|' */
    {0x00, 0x41, 0x36, 0x08, 0x00}, /* 0x7D '}' */
    {0x08, 0x04, 0x08, 0x10, 0x08}  /* 0x7E '~' */
};

static inline void TFT_Select(void) {
    /* Pastikan Touch CS (PB3) selalu HIGH agar tidak bentrok di bus SPI1 */
    HAL_GPIO_WritePin(T_CS_GPIO_Port, T_CS_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TFT_CS_GPIO_Port, TFT_CS_Pin, GPIO_PIN_RESET);
}

static inline void TFT_Unselect(void) {
    HAL_GPIO_WritePin(TFT_CS_GPIO_Port, TFT_CS_Pin, GPIO_PIN_SET);
}

static void TFT_WriteCmd(uint8_t cmd) {
    HAL_GPIO_WritePin(TFT_DC_GPIO_Port, TFT_DC_Pin, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 10);
}

static void TFT_WriteData(const uint8_t *data, uint16_t len) {
    HAL_GPIO_WritePin(TFT_DC_GPIO_Port, TFT_DC_Pin, GPIO_PIN_SET);
    HAL_SPI_Transmit(&hspi1, (uint8_t *)data, len, 50);
}

static void TFT_WriteDataByte(uint8_t val) {
    HAL_GPIO_WritePin(TFT_DC_GPIO_Port, TFT_DC_Pin, GPIO_PIN_SET);
    HAL_SPI_Transmit(&hspi1, &val, 1, 10);
}

static void TFT_SetAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    uint8_t buf[4];

    TFT_WriteCmd(0x2AU); /* CASET (Column Address Set) */
    buf[0] = (uint8_t)(x0 >> 8);
    buf[1] = (uint8_t)(x0 & 0xFFU);
    buf[2] = (uint8_t)(x1 >> 8);
    buf[3] = (uint8_t)(x1 & 0xFFU);
    TFT_WriteData(buf, 4);

    TFT_WriteCmd(0x2BU); /* PASET (Page Address Set) */
    buf[0] = (uint8_t)(y0 >> 8);
    buf[1] = (uint8_t)(y0 & 0xFFU);
    buf[2] = (uint8_t)(y1 >> 8);
    buf[3] = (uint8_t)(y1 & 0xFFU);
    TFT_WriteData(buf, 4);

    TFT_WriteCmd(0x2CU); /* RAMWR (Memory Write) */
}

void TFT_SetBacklight(bool on) {
    HAL_GPIO_WritePin(TFT_LED_GPIO_Port, TFT_LED_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void TFT_Init(void) {
    HAL_GPIO_WritePin(T_CS_GPIO_Port, T_CS_Pin, GPIO_PIN_SET);
    TFT_Unselect();
    TFT_SetBacklight(true);

    /* Hardware Reset ILI9341 */
    HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_SET);
    HAL_Delay(5);
    HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_RESET);
    HAL_Delay(20);
    HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_SET);
    HAL_Delay(120);

    TFT_Select();

    /* Software Reset */
    TFT_WriteCmd(0x01U);
    TFT_Unselect();
    HAL_Delay(120);
    TFT_Select();

    /* Power Control A */
    {
        const uint8_t seq[] = {0x39U, 0x2CU, 0x00U, 0x34U, 0x02U};
        TFT_WriteCmd(0xCBU);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* Power Control B */
    {
        const uint8_t seq[] = {0x00U, 0xC1U, 0x30U};
        TFT_WriteCmd(0xCFU);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* Driver Timing Control A */
    {
        const uint8_t seq[] = {0x85U, 0x00U, 0x78U};
        TFT_WriteCmd(0xE8U);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* Driver Timing Control B */
    {
        const uint8_t seq[] = {0x00U, 0x00U};
        TFT_WriteCmd(0xEAU);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* Power On Sequence Control */
    {
        const uint8_t seq[] = {0x64U, 0x03U, 0x12U, 0x81U};
        TFT_WriteCmd(0xEDU);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* Pump Ratio Control */
    TFT_WriteCmd(0xF7U);
    TFT_WriteDataByte(0x20U);

    /* Power Control VRH[5:0] */
    TFT_WriteCmd(0xC0U);
    TFT_WriteDataByte(0x23U);

    /* Power Control SAP[2:0]; BT[3:0] */
    TFT_WriteCmd(0xC1U);
    TFT_WriteDataByte(0x10U);

    /* VCM Control 1 */
    {
        const uint8_t seq[] = {0x3EU, 0x28U};
        TFT_WriteCmd(0xC5U);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* VCM Control 2 */
    TFT_WriteCmd(0xC7U);
    TFT_WriteDataByte(0x86U);

    /* Memory Access Control (Landscape 320x240 BGR) */
    TFT_WriteCmd(0x36U);
    TFT_WriteDataByte(TFT_MADCTL_LANDSCAPE);

    /* Pixel Format Set: 16-bit RGB565 */
    TFT_WriteCmd(0x3AU);
    TFT_WriteDataByte(0x55U);

    /* Frame Rate Control (Normal Mode) */
    {
        const uint8_t seq[] = {0x00U, 0x18U};
        TFT_WriteCmd(0xB1U);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* Display Function Control */
    {
        const uint8_t seq[] = {0x08U, 0x82U, 0x27U};
        TFT_WriteCmd(0xB6U);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* 3Gamma Function Disable */
    TFT_WriteCmd(0xF2U);
    TFT_WriteDataByte(0x00U);

    /* Gamma Curve Selected */
    TFT_WriteCmd(0x26U);
    TFT_WriteDataByte(0x01U);

    /* Positive Gamma Correction */
    {
        const uint8_t seq[] = {
            0x0FU, 0x31U, 0x2BU, 0x0CU, 0x0EU, 0x08U, 0x4EU, 0xF1U,
            0x37U, 0x07U, 0x10U, 0x03U, 0x0EU, 0x09U, 0x00U
        };
        TFT_WriteCmd(0xE0U);
        TFT_WriteData(seq, sizeof(seq));
    }
    /* Negative Gamma Correction */
    {
        const uint8_t seq[] = {
            0x00U, 0x0EU, 0x14U, 0x03U, 0x11U, 0x07U, 0x31U, 0xC1U,
            0x48U, 0x08U, 0x0FU, 0x0CU, 0x31U, 0x36U, 0x0FU
        };
        TFT_WriteCmd(0xE1U);
        TFT_WriteData(seq, sizeof(seq));
    }

    /* Exit Sleep */
    TFT_WriteCmd(0x11U);
    TFT_Unselect();
    HAL_Delay(120);

    /* Display ON */
    TFT_Select();
    TFT_WriteCmd(0x29U);
    TFT_Unselect();
    HAL_Delay(20);
}

void TFT_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    if (x >= TFT_WIDTH || y >= TFT_HEIGHT || w == 0 || h == 0) return;
    if ((x + w) > TFT_WIDTH)  w = TFT_WIDTH - x;
    if ((y + h) > TFT_HEIGHT) h = TFT_HEIGHT - y;

    uint8_t hi = (uint8_t)(color >> 8);
    uint8_t lo = (uint8_t)(color & 0xFFU);

    uint32_t total_pixels = (uint32_t)w * (uint32_t)h;
    uint32_t chunk_pixels = sizeof(s_spiChunkBuf) / 2U;
    uint32_t fill_cnt     = (total_pixels < chunk_pixels) ? total_pixels : chunk_pixels;

    for (uint32_t i = 0; i < fill_cnt; i++) {
        s_spiChunkBuf[2U * i]      = hi;
        s_spiChunkBuf[2U * i + 1U] = lo;
    }

    TFT_Select();
    TFT_SetAddrWindow(x, y, x + w - 1U, y + h - 1U);
    HAL_GPIO_WritePin(TFT_DC_GPIO_Port, TFT_DC_Pin, GPIO_PIN_SET);

    while (total_pixels > 0U) {
        uint32_t send_px = (total_pixels > chunk_pixels) ? chunk_pixels : total_pixels;
        HAL_SPI_Transmit(&hspi1, s_spiChunkBuf, (uint16_t)(send_px * 2U), 100);
        total_pixels -= send_px;
    }

    TFT_Unselect();
}

void TFT_FillScreen(uint16_t color) {
    TFT_FillRect(0, 0, TFT_WIDTH, TFT_HEIGHT, color);
}

void TFT_DrawHLine(uint16_t x, uint16_t y, uint16_t w, uint16_t color) {
    TFT_FillRect(x, y, w, 1, color);
}

void TFT_DrawVLine(uint16_t x, uint16_t y, uint16_t h, uint16_t color) {
    TFT_FillRect(x, y, 1, h, color);
}

void TFT_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    if (w == 0 || h == 0) return;
    TFT_DrawHLine(x, y, w, color);
    TFT_DrawHLine(x, y + h - 1U, w, color);
    TFT_DrawVLine(x, y, h, color);
    TFT_DrawVLine(x + w - 1U, y, h, color);
}

void TFT_DrawChar(uint16_t x, uint16_t y, char c, uint16_t fg, uint16_t bg, uint8_t scale) {
    if (scale == 0U) scale = 1U;
    if (scale > 3U)  scale = 3U;

    uint16_t char_w = 6U * scale;
    uint16_t char_h = 8U * scale;
    if ((x + char_w) > TFT_WIDTH || (y + char_h) > TFT_HEIGHT) return;

    if (c < 0x20 || c > 0x7E) c = '?';
    const uint8_t *glyph = s_font5x7[(uint8_t)c - 0x20U];

    uint8_t fg_hi = (uint8_t)(fg >> 8);
    uint8_t fg_lo = (uint8_t)(fg & 0xFFU);
    uint8_t bg_hi = (uint8_t)(bg >> 8);
    uint8_t bg_lo = (uint8_t)(bg & 0xFFU);

    uint32_t idx = 0;
    for (uint8_t row = 0; row < 8U; row++) {
        for (uint8_t sy = 0; sy < scale; sy++) {
            for (uint8_t col = 0; col < 6U; col++) {
                bool pixel_on = false;
                if (col < 5U && row < 7U) {
                    pixel_on = ((glyph[col] >> row) & 0x01U) != 0U;
                }
                uint8_t hi = pixel_on ? fg_hi : bg_hi;
                uint8_t lo = pixel_on ? fg_lo : bg_lo;
                for (uint8_t sx = 0; sx < scale; sx++) {
                    s_charPixelBuf[idx++] = hi;
                    s_charPixelBuf[idx++] = lo;
                }
            }
        }
    }

    TFT_Select();
    TFT_SetAddrWindow(x, y, x + char_w - 1U, y + char_h - 1U);
    HAL_GPIO_WritePin(TFT_DC_GPIO_Port, TFT_DC_Pin, GPIO_PIN_SET);
    HAL_SPI_Transmit(&hspi1, s_charPixelBuf, (uint16_t)idx, 50);
    TFT_Unselect();
}

void TFT_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale) {
    if (str == NULL) return;
    if (scale == 0U) scale = 1U;
    uint16_t step_x = 6U * scale;

    while (*str) {
        if ((x + step_x) > TFT_WIDTH) break;
        TFT_DrawChar(x, y, *str, fg, bg, scale);
        x += step_x;
        str++;
    }
}

void TFT_DrawBadge(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                   uint16_t fill_color, uint16_t border_color,
                   const char *label, uint16_t text_color, uint8_t scale) {
    if (scale == 0U) scale = 1U;
    TFT_FillRect(x + 1U, y + 1U, (w > 2U) ? (w - 2U) : w, (h > 2U) ? (h - 2U) : h, fill_color);
    TFT_DrawRect(x, y, w, h, border_color);

    if (label != NULL) {
        uint16_t len    = (uint16_t)strlen(label);
        uint16_t text_w = len * 6U * scale;
        uint16_t text_h = 8U * scale;
        uint16_t tx     = (w > text_w) ? (x + (w - text_w) / 2U) : (x + 2U);
        uint16_t ty     = (h > text_h) ? (y + (h - text_h) / 2U) : (y + 1U);
        TFT_DrawString(tx, ty, label, text_color, fill_color, scale);
    }
}

