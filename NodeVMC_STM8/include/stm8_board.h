#ifndef STM8_BOARD_H
#define STM8_BOARD_H

#include <stdint.h>
#include <stdbool.h>

#define REG8(addr)              (*(volatile uint8_t *)(addr))

/* Clock */
#define CLK_CKDIVR              REG8(0x50C6)
#define CLK_PCKENR1             REG8(0x50C7)
#define CLK_PCKENR2             REG8(0x50CA)

/* Port C & D */
#define PC_ODR                  REG8(0x500A)
#define PC_IDR                  REG8(0x500B)
#define PC_DDR                  REG8(0x500C)
#define PC_CR1                  REG8(0x500D)
#define PC_CR2                  REG8(0x500E)

#define PD_ODR                  REG8(0x500F)
#define PD_IDR                  REG8(0x5010)
#define PD_DDR                  REG8(0x5011)
#define PD_CR1                  REG8(0x5012)
#define PD_CR2                  REG8(0x5013)

/* ADC1 */
#define ADC_DB0RH               REG8(0x53E0)
#define ADC_CSR                 REG8(0x5400)
#define ADC_CR1                 REG8(0x5401)
#define ADC_CR2                 REG8(0x5402)
#define ADC_CR3                 REG8(0x5403)
#define ADC_DRH                 REG8(0x5404)
#define ADC_DRL                 REG8(0x5405)
#define ADC_TDRL                REG8(0x5407)

/* TIM4 */
#define TIM4_CR1                REG8(0x5340)
#define TIM4_IER                REG8(0x5343)
#define TIM4_SR                 REG8(0x5344)
#define TIM4_EGR                REG8(0x5345)
#define TIM4_CNTR               REG8(0x5346)
#define TIM4_PSCR               REG8(0x5347)
#define TIM4_ARR                REG8(0x5348)

#define DISABLE_INTERRUPTS()    __asm__("sim")
#define ENABLE_INTERRUPTS()     __asm__("rim")
#define NOP()                   __asm__("nop")

/* Pin hardware */
#define PIN_LED_R               (1U << 3)
#define PIN_LED_G               (1U << 5)
#define PIN_LED_B               (1U << 4)

#define PIN_SUART_TX            (1U << 6)
#define PIN_SUART_RX            (1U << 7)

#define VMC_CHANNEL_COUNT       5U
#define ADC_CH_VMC1             2U
#define ADC_CH_VMC2             3U
#define ADC_CH_VMC3             4U
#define ADC_CH_VMC4             5U
#define ADC_CH_VMC5             6U

/* Batas default kalibrasi ADC 10-bit */
#define VMC_ADC_DRY_RAW         820U
#define VMC_ADC_WET_RAW         380U

/* Parameter komunikasi & sampling */
#define SUART_BIT_US            104U
#define PUBLISH_PERIOD_MS       10000U

#endif /* STM8_BOARD_H */
