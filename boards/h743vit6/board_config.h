/*
 * board_config.h — H743VIT6 (STM32H743VIT6, LQFP100, Cortex-M7) board constants.
 *
 * Board assumption (ADR-0010): the H743VIT6 target is a DevEBox
 * STM32H743VIT6 (LQFP100) board: 25 MHz HSE crystal on PH0/PH1 (P0 clock
 * configuration, not measured), status LED on PE3 (driven high = LED on,
 * P0 blink user-confirmed), user key K1 on PC13, USB-C on PA11/PA12.
 *
 * Sources: RM0433 Rev 9 §8 (RCC), §4.3.8 (FLASH_ACR wait states), §6.4/§6.8
 * (PWR VOS0), §2.3.1 (memory map); DS12110 Rev 11 (HSE 4-48 MHz, max bus
 * frequencies); ADR-0010 (DevEBox board identity). DevEBox schematic pin
 * routing (including USB-UART/PA9/PA10) is an open verification item.
 * Clock tree and pin choices: docs/design/clock-tree-h743vit6.md.
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>

#define BOARD_NAME "H743VIT6"
#define BOARD_MCU "STM32H743VIT6"

/* Crystal on PH0/PH1 (25 MHz per ADR-0010 P0 configuration; not measured). */
#define BOARD_HSE_HZ 25000000UL
#define BOARD_HSE_BYPASS 0

/* PLL1: HSE 25 MHz / DIVM1 5 = 5 MHz ref (PLL1RGE = 4-8 MHz);
 * VCO = 5 MHz x DIVN1 192 = 960 MHz (wide VCO range 192-960 MHz);
 * PLL1P = /2 -> SYSCLK 480 MHz; PLL1Q = /8 -> pll1_q_ck 120 MHz. */
#define BOARD_PLL1_M 5U
#define BOARD_PLL1_N 192U
#define BOARD_PLL1_P 2U
#define BOARD_PLL1_Q 8U
#define BOARD_PLL1_RGE 2U /* 10b: ref 4-8 MHz (RM0433 §8.7.12 PLL1RGE) */

/* Bus clocks: D1CPRE /1 -> CPU 480 MHz; HPRE /2 -> HCLK 240 MHz (max 240);
 * APB1 /2 -> 120 MHz (max 120); APB2 /2 -> 120 MHz (max 120);
 * APB3 /2 -> 120 MHz; APB4 /4 -> 60 MHz (conservative vs 100 MHz diagram label). */
#define BOARD_CPU_HZ 480000000UL
#define BOARD_SYSCLK_HZ BOARD_CPU_HZ
#define BOARD_HCLK_HZ 240000000UL
#define BOARD_PCLK1_HZ 120000000UL
#define BOARD_PCLK2_HZ 120000000UL
#define BOARD_PCLK3_HZ 120000000UL
#define BOARD_PCLK4_HZ 60000000UL
#define BOARD_PLL1_Q_HZ 120000000UL /* pll1_q_ck = 960 MHz / 8; SPI1-3 and FDCAN kernel clock */

/* Flash: VOS0 range, AXI clock 240 MHz -> 4 WS, WRHIGHFREQ = 10b (RM0433 Table 17). */
#define BOARD_FLASH_LATENCY 4U
#define BOARD_FLASH_WRHIGHFREQ 2U

/* Status LED: PE3, active high (P0 blink user-confirmed on DevEBox). */
#define BOARD_LED_GPIO_PORT 4U /* index: A=0, B=1, C=2, D=3, E=4 */
#define BOARD_LED_PIN 3U
#define BOARD_LED_ACTIVE_LOW 0

/* DMA-reachable memory for DMA1/DMA2 (RM0433 §2.3.1 Table 7, §2.1.6):
 * AXI SRAM 0x24000000..0x2407FFFF (512 KB) and D2 SRAM1/2/3
 * 0x30000000..0x30047FFF (288 KB). DTCM, ITCM and SRAM4 are rejected.
 * .dma_buffer is placed in SRAM1 at 0x30000000 (128 KB) and mapped non-cacheable
 * by MPU region 0 in board_init(). */
#define BOARD_DMA_RAM_BASE 0x30000000UL
#define BOARD_DMA_RAM_END 0x30048000UL
#define BOARD_AXI_SRAM_BASE 0x24000000UL
#define BOARD_AXI_SRAM_END 0x24080000UL
#define BOARD_DMA_ALIGNMENT 32U
#define BOARD_MPU_DMA_REGION_BASE 0x30000000UL
#define BOARD_MPU_DMA_REGION_SIZE ARM_MPU_REGION_SIZE_128KB

#endif /* BOARD_CONFIG_H */
