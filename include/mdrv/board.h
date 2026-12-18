/**
 * @file mdrv/board.h
 * @brief Board support package contract implemented by `boards/<board>/`.
 *
 * Drivers never hardcode clock frequencies: they ask the board through
 * @ref board_periph_clock_hz at init time. The BSP owns clock-tree setup,
 * flash latency, cache/MPU (H7), SysTick, pinmux and the status LED.
 */
#ifndef MDRV_BOARD_H
#define MDRV_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/caps.h"
#include "mdrv/compiler.h"
#include "mdrv/types.h"

MDRV_EXTERN_C_BEGIN

/** @brief System clocks reported by @ref board_clock_hz. */
typedef enum {
    BOARD_CLK_SYSCLK = 0, /**< System clock (CPU clock source before D1CPRE on H7). */
    BOARD_CLK_HCLK = 1,   /**< AHB / core clock (rcc_hclk3 on H7, HCLK on F1/F4). */
    BOARD_CLK_PCLK1 = 2,  /**< APB1 peripheral clock (rcc_pclk1). */
    BOARD_CLK_PCLK2 = 3,  /**< APB2 peripheral clock (rcc_pclk2). */
    BOARD_CLK_PCLK3 = 4,  /**< APB3 peripheral clock (H7 only; 0 on F1/F4). */
    BOARD_CLK_PCLK4 = 5,  /**< APB4 peripheral clock (H7 only; 0 on F1/F4). */
    BOARD_CLK_COUNT = 6
} board_clk_t;

/** @brief Status LED identifier implemented by each board. */
typedef enum {
    BOARD_LED_STATUS = 0 /**< On-board user/status LED. */
} board_led_t;

/**
 * @brief Initialise the board: flash latency, clock tree, cache/MPU, SysTick.
 *
 * Called by `Reset_Handler` before `main()`. Never returns an error; a board
 * that cannot start its HSE falls back to the HSI-based safe clock and still
 * brings up SysTick so the application can run. Idempotent enough to be called
 * again from `main()` if the application wants to re-assert it.
 *
 * @note task-safe (call from thread mode with interrupts masked), not ISR-safe.
 */
void board_init(void);

/**
 * @brief Return a system clock frequency in Hz.
 *
 * @param clk Clock selector.
 * @return Frequency in Hz; 0 for clocks that do not exist on this family.
 * @note ISR-safe, task-safe, reentrant.
 */
uint32_t board_clock_hz(board_clk_t clk);

/**
 * @brief Return the true kernel clock frequency of a peripheral instance.
 *
 * On H743 this is the clock after the kernel-clock mux configured in
 * @ref board_init (e.g. `i2c_ker_ck`, `spi_ker_ck`, `usart_ker_ck`,
 * `fdcan_ker_ck`). On F1/F4 it is the APB clock feeding the peripheral.
 *
 * @param p        Peripheral class.
 * @param instance Peripheral instance number (1-based, e.g. 1 for USART1).
 * @return Frequency in Hz; 0 if the peripheral does not exist on this board.
 * @note ISR-safe, task-safe, reentrant.
 */
uint32_t board_periph_clock_hz(mdrv_periph_t p, uint8_t instance);

/**
 * @brief Return a free-running millisecond tick derived from SysTick.
 *
 * Wraps at 2^32 ms (~49.7 days); callers must use unsigned subtraction.
 *
 * @return Milliseconds since @ref board_init.
 * @note ISR-safe, task-safe, reentrant.
 */
uint32_t board_tick_ms(void);

/**
 * @brief Configure the pins and alternate functions of a peripheral instance.
 *
 * The pin/AF table lives in `boards/<board>/board.c`. Calling this for an
 * instance that does not exist on the board is a no-op.
 *
 * @param p        Peripheral class.
 * @param instance Peripheral instance number (1-based).
 * @note task-safe, not ISR-safe.
 */
void board_pinmux(mdrv_periph_t p, uint8_t instance);

/**
 * @brief Drive the board status LED.
 *
 * @param led LED identifier.
 * @param on  `true` = LED lit.
 * @note ISR-safe, task-safe, reentrant.
 */
void board_led(board_led_t led, bool on);

/**
 * @brief Early boot hook called by `Reset_Handler` before `.data`/`.bss` setup.
 *
 * H743 only: programs the PWR_CR3 supply configuration (LDO) and waits for
 * ACTVOSRDY so that RAM writes are permitted (RM0433 §6.4.2, §6.8.4). On F1/F4
 * it is an empty inline. Must not touch RAM or depend on initialised data.
 *
 * @note task-safe (called once at reset with interrupts masked), not ISR-safe.
 */
void board_early_init(void);

/**
 * @brief Check whether a memory range may be used as a DMA1/DMA2 buffer.
 *
 * Board-specific memory-map rule used by @ref mdrv_dma_buf_check:
 * - F1/F4: any range inside on-chip SRAM is accepted (no alignment rule).
 * - H743: the range must be 32-byte aligned and lie in AXI SRAM
 *   (0x24000000..0x2407FFFF) or D2 SRAM1/2/3 (0x30000000..0x30047FFF);
 *   DTCM, ITCM and SRAM4 are rejected for DMA1/DMA2. `.dma_buffer` is placed in
 *   D2 SRAM1 and mapped non-cacheable by the MPU in @ref board_init.
 *
 * @param addr Start address.
 * @param len  Length in bytes.
 * @return `true` when the range is DMA-reachable and correctly aligned.
 * @note ISR-safe, task-safe, reentrant.
 */
bool board_dma_addr_ok(const void *addr, size_t len);

/**
 * @brief Bus-recovery hook for I2C: emit 9 SCL pulses then a STOP condition.
 *
 * Implemented by the BSP with GPIO bit-banging; the I2C driver calls it through
 * its port hook when SDA is stuck low. On H743 the pins are restored to their
 * AF configuration before returning.
 *
 * @param instance I2C instance number (1-based).
 * @return `true` if the bus was released (SDA high), `false` otherwise.
 * @note task-safe, not ISR-safe.
 */
bool board_i2c_recover(uint8_t instance);

MDRV_EXTERN_C_END

#endif /* MDRV_BOARD_H */
