#include "stm8_board.h"
#include "drv_soft_uart.h"
#include "drv_adc_vmc.h"

static void SystemClock_16MHz_Init(void) {
    CLK_CKDIVR  = 0x00;
    CLK_PCKENR1 = 0xFF;
    CLK_PCKENR2 = 0xFF;
}

static void RGB_LED_Init(void) {
    PC_ODR &= (uint8_t)(~(PIN_LED_R | PIN_LED_G));
    PC_DDR |= (PIN_LED_R | PIN_LED_G);
    PC_CR1 |= (PIN_LED_R | PIN_LED_G);

    PD_ODR &= (uint8_t)(~PIN_LED_B);
    PD_DDR |= PIN_LED_B;
    PD_CR1 |= PIN_LED_B;
}

static void RGB_LED_Set(bool r, bool g, bool b) {
    if (r) PC_ODR |= PIN_LED_R; else PC_ODR &= (uint8_t)(~PIN_LED_R);
    if (g) PC_ODR |= PIN_LED_G; else PC_ODR &= (uint8_t)(~PIN_LED_G);
    if (b) PD_ODR |= PIN_LED_B; else PD_ODR &= (uint8_t)(~PIN_LED_B);
}

void main(void) {
    uint16_t vmc_decideg[VMC_CHANNEL_COUNT];
    uint16_t adc_raw[VMC_CHANNEL_COUNT];

    SystemClock_16MHz_Init();
    SoftUART_Init(); /* Pastikan jalur TX tetap HIGH sebelum boot ESP32 selesai */
    RGB_LED_Init();
    VMC_ADC_Init();

    RGB_LED_Set(0, 1, 0);
    SoftUART_DelayMs(1000);

    while (1) {
        RGB_LED_Set(0, 0, 1);
        VMC_ADC_SampleAll(vmc_decideg, adc_raw);
        SoftUART_SendVmcFrame(vmc_decideg, adc_raw);

        SoftUART_DelayMs(80);
        RGB_LED_Set(0, 1, 0);

        SoftUART_DelayMs(PUBLISH_PERIOD_MS - 80U);
    }
}
