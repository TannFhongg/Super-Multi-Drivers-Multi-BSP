/*
 * board_config.h — BlackPill (STM32F411CEU6, Cortex-M4F) board constants.
 *
 * Sources: RM0383 Rev 4 §6 (RCC), §3.4 (FLASH_ACR wait states), §5.4 (PWR_CR VOS),
 * §8 (GPIO/AF); DS10314 Rev 8 (HSE 4-26 MHz, UFQFPN48); WeAct BlackPill board
 * schematic: 25 MHz HSE crystal, PC13 user LED active low, USB on PA11/PA12.
 * Clock tree and pin choices: docs/design/clock-tree-blackpill.md.
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>

#define BOARD_NAME "BlackPill"
#define BOARD_MCU "STM32F411CEU6"

/* Crystal on OSC_IN/OSC_OUT (WeAct BlackPill). */
#define BOARD_HSE_HZ 25000000UL
#define BOARD_HSE_BYPASS 0

/* Clock tree: HSE 25 MHz / PLLM 25 = 1 MHz; VCO = 1 MHz x 200 = 200 MHz
 * (RM0383 §6.3.2: VCO 100..432 MHz, VCO input 1..2 MHz); PLLP = /2 -> 100 MHz.
 * AHB /1 = 100 MHz, APB1 /2 = 50 MHz (max 50 MHz), APB2 /1 = 100 MHz.
 * PWR_CR.VOS = Scale 1 (<= 100 MHz); flash latency 3 WS at 90 < HCLK <= 100 MHz. */
#define BOARD_PLL_M 25U
#define BOARD_PLL_N 200U
#define BOARD_PLL_P 2U
#define BOARD_PLL_Q 4U /* 200 MHz / 4 = 50 MHz (not used by the BSP) */
#define BOARD_SYSCLK_HZ 100000000UL
#define BOARD_HCLK_HZ 100000000UL
#define BOARD_PCLK1_HZ 50000000UL
#define BOARD_PCLK2_HZ 100000000UL
#define BOARD_FLASH_LATENCY 3U /* RM0383 §3.4.1 Table 5: 90 < HCLK <= 100 MHz -> 3 WS at 2.7-3.6 V */
#define BOARD_VOS_SCALE1 1U    /* PWR_CR.VOS = 0b11 (RM0383 §5.4.1) */

/* Status LED: PC13, active low (WeAct BlackPill schematic). */
#define BOARD_LED_GPIO_PORT 2U /* index: A=0, B=1, C=2 */
#define BOARD_LED_PIN 13U
#define BOARD_LED_ACTIVE_LOW 1

/* DMA-reachable SRAM: 128 KB at 0x20000000. */
#define BOARD_DMA_RAM_BASE 0x20000000UL
#define BOARD_DMA_RAM_END 0x20020000UL
#define BOARD_DMA_ALIGNMENT 1U

#endif /* BOARD_CONFIG_H */
