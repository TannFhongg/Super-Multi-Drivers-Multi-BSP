# ADR-0011 — H743 kernel clock selection defaults

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0

## Context

H7 peripherals have a kernel clock mux (RM0433 §8.5.8 Table 60). A2's
`docs/hw/clock-requirements.md` and REQ-ARCH-DRV-001 response corrected the
initial proposal: `SPI123SEL` reset default is `pll1_q_ck`, not `pclk2`.

## Decision

In `boards/h743vit6/board.c`, `board_init()` configures:
- I2C1–3 = `rcc_pclk1` (120 MHz); I2C4 = `rcc_pclk4` (60 MHz);
- SPI1–3 = `pll1_q_ck` (120 MHz); SPI4–5 = `rcc_pclk2` (120 MHz); SPI6 = `rcc_pclk4` (60 MHz);
- USART1/6 = `rcc_pclk2`; USART2/3, UART4/5/7/8 = `rcc_pclk1` (120 MHz);
- FDCAN1/2 = `pll1_q_ck` (120 MHz, `FDCANSEL=01`);
- `board_periph_clock_hz()` returns exactly these kernel clocks.

APB4 is divided by 4 (60 MHz), conservative against the 100 MHz label in the
DS12110 block diagram; D1/D2 APBs are 120 MHz (DS12110 Table 112, VOS0).

## Consequences

Drivers never hardcode H7 frequencies; a clock change only edits `board.c` and
`board_config.h` (compile-time asserts guard the PLL/bus limits).
