# ADR-0010 — Board identity and HSE/LED assumptions

- **Status:** Proposed
- **Date:** 2026-12-18
- **Phase:** P0

## Context

The repo targets three concrete boards, but only the MCU parts were fixed in
`00_SHARED_CONTEXT.md`. HSE crystal frequency, LED pin/polarity and the H743
board variant must be pinned for the BSP; they can be verified only on hardware.

## Decision (proposed)

| Board | Board variant assumed | HSE | LED |
|---|---|---|---|
| BluePill | Classic STM32F103C8T6 BluePill (8 MHz crystal) | 8 MHz on OSC_IN/OSC_OUT | PC13, active low |
| BlackPill | WeAct Studio STM32F411CEU6 BlackPill | 25 MHz | PC13, active low |
| H743VIT6 | WeAct Studio STM32H7xx CoreBoard V1.2 (STM32H743VIT6, LQFP100) | 25 MHz (schematic X1 "25Mhz") | PE3, active high (NPN driver) |

- If a physical board differs (e.g. 8 MHz HSE or F401CC 84 MHz variant), change
  `boards/<board>/board_config.h` and record it here; the compile-time
  `_Static_assert`s re-verify the clock tree for the new crystal.
- Pin/AF choices follow A2's `docs/hw/pinmap-<board>.md` defaults (USART1
  PA9/PA10, SPI1 PA5/6/7, I2C1 PB6/PB7, FDCAN1 PA11/PA12).

## Consequences

All P0 board code is `UNTESTED-HW`; the LED blink and clock tree must be
confirmed on real hardware before any HIL-OK claim.
