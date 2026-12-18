/*
 * board_config.h — BluePill (STM32F103C8T6, Cortex-M3) board constants.
 *
 * Sources: RM0008 Rev 21 §7 (RCC), §9 (GPIO/AFIO); DS5319 Rev 20 (HSE 4-16 MHz,
 * 64 KB flash / 20 KB RAM for STM32F103x8); BluePill board schematic (8 MHz HSE
 * crystal on OSC_IN/OSC_OUT, PC13 user LED, active low).
 * Clock tree and pin choices: docs/design/clock-tree-bluepill.md.
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>

#define BOARD_NAME "BluePill"
#define BOARD_MCU "STM32F103C8T6"

/* Crystal on OSC_IN/OSC_OUT. */
#define BOARD_HSE_HZ 8000000UL
#define BOARD_HSE_BYPASS 0

/* Clock tree: HSE 8 MHz -> PLL x9 -> SYSCLK 72 MHz, AHB /1 = 72 MHz,
 * APB1 /2 = 36 MHz (RM0008 §7.2 APB1 max 36 MHz), APB2 /1 = 72 MHz. */
#define BOARD_PLL_MUL 9U
#define BOARD_SYSCLK_HZ 72000000UL
#define BOARD_HCLK_HZ 72000000UL
#define BOARD_PCLK1_HZ 36000000UL
#define BOARD_PCLK2_HZ 72000000UL
#define BOARD_FLASH_LATENCY 2U /* RM0008 §3.3.3 Table: 48 MHz < SYSCLK <= 72 MHz -> 2 WS */

/* Status LED: PC13, active low (BluePill board schematic). */
#define BOARD_LED_GPIO_PORT 2U /* index: A=0, B=1, C=2 */
#define BOARD_LED_PIN 13U
#define BOARD_LED_ACTIVE_LOW 1

/* DMA-reachable SRAM: single 20 KB region at 0x20000000. */
#define BOARD_DMA_RAM_BASE 0x20000000UL
#define BOARD_DMA_RAM_END 0x20005000UL
#define BOARD_DMA_ALIGNMENT 1U

/* Pinmux table (RM0008 §9.3 default mappings, DS5319 Table 5):
 *   USART1: PA9 TX (AF PP 50 MHz), PA10 RX (input floating)
 *   USART2: PA2 TX, PA3 RX
 *   USART3: PB10 TX, PB11 RX
 *   SPI1:   PA5 SCK, PA6 MISO (input floating), PA7 MOSI
 *   SPI2:   PB13 SCK, PB14 MISO, PB15 MOSI
 *   I2C1:   PB6 SCL, PB7 SDA (AF open-drain 50 MHz, external pull-ups)
 *   I2C2:   PB10 SCL, PB11 SDA (conflicts with USART3; configure one only)
 *   CAN1:   PA11 RX (input floating), PA12 TX (AF PP) — shares pins with USB.
 */
#define BOARD_PIN_COUNT_MAX 4U

typedef struct {
    uint8_t port;    /* 0=A, 1=B, 2=C, 3=D */
    uint8_t pin;     /* 0..15 */
    uint8_t mode_cfg;/* F1 4-bit CNF:MODE nibble value for CRL/CRH */
} board_pin_cfg_t;

#endif /* BOARD_CONFIG_H */
