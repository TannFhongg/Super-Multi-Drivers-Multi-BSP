# ADR-0010 — Board identity and HSE/LED assumptions

- **Status:** Accepted (revised in P1: H743 board is DevEBox, not WeAct)
- **Date:** 2026-12-18 (updated 2026-12-19)
- **Phase:** P0 / P1

## Context

The repo targets three concrete boards, but only the MCU parts were fixed in
`00_SHARED_CONTEXT.md`. HSE crystal frequency, LED pin/polarity and the H743
board variant must be pinned for the BSP; they can be verified only on hardware
or against the board schematic.

The P0 validation report (`baocao.md`) records user-confirmed boot/blink checks
on BluePill, BlackPill and the real H743 board, and identifies the H743 board
as a **DevEBox STM32H743VIT6** board. The P0 BSP had assumed a WeAct Studio
STM32H7xx CoreBoard V1.2. No schematic is vendored in this repository; the
exact HSE crystal frequency and board-level pin routing have not been measured
from a HIL log.

## Decision

| Board | Board variant | HSE | LED |
|---|---|---|---|
| BluePill | Classic STM32F103C8T6 BluePill | 8 MHz on OSC_IN/OSC_OUT | PC13, active low |
| BlackPill | WeAct Studio STM32F411CEU6 BlackPill | 25 MHz | PC13, active low |
| H743VIT6 | **DevEBox STM32H743VIT6** dev board (LQFP100) | 25 MHz on PH0/PH1 (P0 clock configuration; target 480 MHz; crystal not measured) | PE3, active high (P0 blink user-confirmed) |

- P0 hardware confirmation: the blink firmware built from the P0 tree ran on
  the DevEBox H743 board with the 25 MHz/PLL1 480 MHz configuration and PE3
  active-high LED (user-confirmed; see `baocao.md`). Keep these values until a
  DevEBox schematic or frequency measurement shows otherwise; any changed
  crystal frequency must pass the `_Static_assert` clock-tree checks in
  `boards/h743vit6/board.c` and the matching `docs/design/clock-tree-h743vit6.md`.
- Pin/AF choices follow A2's `docs/hw/pinmap-<board>.md` LQFP100 defaults:
  USART1 PA9/PA10 (AF7), SPI1 PA5/PA6/PA7 (AF5), I2C1 PB6/PB7 (AF4), FDCAN1
  PA11/PA12 (AF9). P1 UART review: PA9/PA10 are the LQFP100 default USART1
  pins and match BluePill/BlackPill, so no P0 pin table change is made. DevEBox
  header routing (including whether an on-board USB-UART bridge shares PA9/PA10)
  must be confirmed against the DevEBox schematic before any UART HIL claim.
- If a physical board differs (e.g. 8 MHz HSE, F401CC 84 MHz variant, another
  H743 LED pin/routing), change `boards/<board>/board_config.h` (and the H743
  pin table in `board.c` if routing requires it) and record it here.

## Consequences

- All P0 board code remains `UNTESTED-HW` in the strict sense: the P0 check is
  a user report without a per-commit HIL log. P1 UART/DMA work is `UNTESTED-HW`.
- The DevEBox schematic (HSE value, LED pin/polarity, UART/USB bridge routing,
  header pinout) is an open verification item tracked with A2's
  `docs/hw/open-questions.md` (OQ-21).
- Board identity differs from earlier WeAct comments; the binary configuration
  is unchanged from P0 so P0 behavior is preserved.
