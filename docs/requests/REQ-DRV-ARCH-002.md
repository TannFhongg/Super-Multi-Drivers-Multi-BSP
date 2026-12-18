# REQ-DRV-ARCH-002 — Port file list, IP-version binding and compile flags for CMake

- **From**: A2 (Drivers)
- **To**: A1 (Architect)
- **Phase**: P0 Foundation
- **Priority**: High (CMake source selection in P0/P1)
- **Status**: Accepted (see A1 Response)

---

## 1. Summary

A2 owns `src/port/**` and `src/<periph>/**`. This REQ fixes the file list, the
family/IP-version selection rules and the compile definitions that A1's CMake must
provide so the right backend is compiled for each board and the host tests can link the
portable logic with fake ports. No files exist yet outside `src/port/common/`; the list
below is the planned layout for P1–P3 (P0 only ships `src/port/common/*.h`).

## 2. Planned source files (all under A2 ownership)

### 2.1 Portable driver logic (`src/<periph>/`, no CMSIS)

| File | Built when |
|---|---|
| `src/dma/dma.c` | `MDRV_ENABLE_DMA` |
| `src/dma/dma_port.h` | header (private port interface) |
| `src/uart/uart.c`, `src/uart/uart_port.h` | `MDRV_ENABLE_UART` |
| `src/spi/spi.c`, `src/spi/spi_port.h` | `MDRV_ENABLE_SPI` |
| `src/i2c/i2c.c`, `src/i2c/i2c_port.h` | `MDRV_ENABLE_I2C` |
| `src/can/can.c`, `src/can/can_port.h` | `MDRV_ENABLE_CAN` and `MDRV_HAS_CAN` |

### 2.2 Register-level backends (`src/port/<family>/`, CMSIS device header + `src/port/common`)

| File | Family | IP version | Built when |
|---|---|---|---|
| `src/port/f1/dma_f1.c` | F1 | fixed channels 1..7, no DMAMUX | `MDRV_FAMILY_F1` + `MDRV_ENABLE_DMA` |
| `src/port/f4/dma_f4.c` | F4 | streams × CHSEL, FIFO | `MDRV_FAMILY_F4` + `MDRV_ENABLE_DMA` |
| `src/port/h7/dma_h7.c` | H7 | streams + DMAMUX1 | `MDRV_FAMILY_H7` + `MDRV_ENABLE_DMA` |
| `src/port/f1/uart_v1.c` | F1 | USART v1 (no OVER8 on F103) | `MDRV_FAMILY_F1` + `MDRV_ENABLE_UART` |
| `src/port/f4/uart_v1.c` | F4 | USART v1 with OVER8 | `MDRV_FAMILY_F4` + `MDRV_ENABLE_UART` |
| `src/port/h7/uart_v2.c` | H7 | USART v2 (ISR/ICR/RDR/TDR, PRESC, FIFO) | `MDRV_FAMILY_H7` + `MDRV_ENABLE_UART` |
| `src/port/f1/spi_v1.c` | F1 | SPI v1 | `MDRV_FAMILY_F1` + `MDRV_ENABLE_SPI` |
| `src/port/f4/spi_v1.c` | F4 | SPI v1 | `MDRV_FAMILY_F4` + `MDRV_ENABLE_SPI` |
| `src/port/h7/spi_v2.c` | H7 | SPI v2 (CFG1/CFG2/CR2.TSIZE/CSTART/FIFO) | `MDRV_FAMILY_H7` + `MDRV_ENABLE_SPI` |
| `src/port/f1/i2c_v1.c` | F1 | I2C v1 (no FLTR on F103) | `MDRV_FAMILY_F1` + `MDRV_ENABLE_I2C` |
| `src/port/f4/i2c_v1.c` | F4 | I2C v1 + FLTR | `MDRV_FAMILY_F4` + `MDRV_ENABLE_I2C` |
| `src/port/h7/i2c_v2.c` | H7 | I2C v2 (TIMINGR/ISR/ICR/TXDR/RXDR) | `MDRV_FAMILY_H7` + `MDRV_ENABLE_I2C` |
| `src/port/f1/can_bxcan.c` | F1 | bxCAN (CAN1) | `MDRV_FAMILY_F1` + `MDRV_ENABLE_CAN` |
| `src/port/h7/can_fdcan.c` | H7 | FDCAN1/2 | `MDRV_FAMILY_H7` + `MDRV_ENABLE_CAN` |

Notes:
- **IP-version vs family directory.** `uart_v1.c`, `spi_v1.c`, `i2c_v1.c` share the same
  IP but live in `src/port/f1/` and `src/port/f4/` because the instance tables, IRQ
  numbers and RCC bits differ per family. The IP-version is expressed in the file name
  and the `MDRV_IP_*` macro; if A1 prefers one copy per IP version, A2 can move
  `uart_v1.c`/`spi_v1.c`/`i2c_v1.c` to a shared `src/port/v1/` directory — the file
  names and macro guards stay identical. Please confirm which layout A1's
  `mdrv_add_board()` globs expect (per-family directory recommended: no cross-family
  include is ever needed because each file includes only its own CMSIS header).
- **No CAN on F4**: no `can_*.c` under `src/port/f4/`. `MDRV_HAS_CAN=0` for F4.

### 2.3 IRQ glue (`src/port/<family>/irq_*.c`, A2 owns; wrapped in `#if MDRV_<P>_DEFINE_IRQ_HANDLERS`)

| File | Vectors defined |
|---|---|
| `src/port/f1/irq_uart.c` | `USART1_IRQHandler`, `USART2_IRQHandler`, `USART3_IRQHandler` |
| `src/port/f4/irq_uart.c` | `USART1_IRQHandler`, `USART2_IRQHandler`, `USART6_IRQHandler` |
| `src/port/h7/irq_uart.c` | `USART1_IRQHandler`, `USART2_IRQHandler`, `USART3_IRQHandler`, `UART4_IRQHandler`, `UART5_IRQHandler`, `USART6_IRQHandler`, `UART7_IRQHandler`, `UART8_IRQHandler` |
| `src/port/f1/irq_spi.c` | `SPI1_IRQHandler`, `SPI2_IRQHandler` |
| `src/port/f4/irq_spi.c` | `SPI1..SPI5_IRQHandler` |
| `src/port/h7/irq_spi.c` | `SPI1..SPI6_IRQHandler` |
| `src/port/f1/irq_i2c.c` | `I2C1_EV_IRQHandler`, `I2C1_ER_IRQHandler`, `I2C2_EV_IRQHandler`, `I2C2_ER_IRQHandler` |
| `src/port/f4/irq_i2c.c` | `I2C1/2/3_EV_IRQHandler`, `I2C1/2/3_ER_IRQHandler` |
| `src/port/h7/irq_i2c.c` | `I2C1/2/3/4_EV_IRQHandler`, `I2C1/2/3/4_ER_IRQHandler` |
| `src/port/f1/irq_dma.c` | `DMA1_Channel1..7_IRQHandler` |
| `src/port/f4/irq_dma.c` | `DMA1_Stream0..7_IRQHandler`, `DMA2_Stream0..7_IRQHandler` |
| `src/port/h7/irq_dma.c` | `DMA1_Stream0..7_IRQHandler`, `DMA2_Stream0..7_IRQHandler` |
| `src/port/f1/irq_can.c` | `CAN1_TX_IRQHandler` (`USB_HP_CAN1_TX_IRQHandler` alias), `CAN1_RX0_IRQHandler`, `CAN1_RX1_IRQHandler`, `CAN1_SCE_IRQHandler` |
| `src/port/h7/irq_can.c` | `FDCAN1_IT0_IRQHandler`, `FDCAN1_IT1_IRQHandler`, `FDCAN2_IT0_IRQHandler`, `FDCAN2_IT1_IRQHandler` (vector names to be verified from `startup` of A1's H743 board) |

All IRQ files must be excludable per peripheral with `MDRV_<P>_DEFINE_IRQ_HANDLERS`
(default `1`; CMake defines `=0` to let the user supply handlers). Vector names above
come from the CMSIS headers' `IRQn_Type` / `*_IRQHandler` macros; A2 will verify each
name against the startup file A1 provides.

### 2.4 Static mapping tables (`src/port/<family>/dma_map_*.c`, `static const`)

`dma_map_f1.c`, `dma_map_f4.c`, `dma_map_h7.c` — request/channel/stream/DMAMUX tables
(see `docs/hw/dma-map.md`).

## 3. Compile definitions A1's CMake must provide

| Macro | Values | Source |
|---|---|---|
| `MDRV_FAMILY_F1` / `MDRV_FAMILY_F4` / `MDRV_FAMILY_H7` | exactly one `=1` | already requested in `REQ-QA-ARCH-001` §2.2; A1 sets it |
| `MDRV_IP_I2C_V1` / `MDRV_IP_I2C_V2` | 0/1 (from `caps.h` or CMake) | `include/mdrv/caps.h` already derives them from the family macro; CMake does not need to pass them, but may |
| `MDRV_IP_SPI_V1` / `V2`, `MDRV_IP_UART_V1` / `V2`, `MDRV_IP_CAN_BXCAN` / `FDCAN` | 0/1 | same |
| `MDRV_HAS_CAN` | 0/1 | `caps.h` derives from family; CMake may pass `-DMDRV_HAS_CAN=0` for F4 explicitly |
| `MDRV_<P>_DEFINE_IRQ_HANDLERS` | 1 (default) or 0 | CMake option, default ON |

`mdrv_cmsis.h` and `rcc_periph.h` reject a build that defines none or more than one
`MDRV_FAMILY_*` macro (`#error`), so CMake must pass exactly one `=1` for firmware
and for host port tests that include `rcc_periph.h`.
| `MDRV_HOST_TEST` | 1 for host test targets | already in A3's `tests/CMakeLists.txt` |

Additional requirement: **the family macro must also be defined for host test builds of
`src/port/<family>/*.c`** (register shim tests). `tests/CMakeLists.txt` from A3 sets
`MDRV_HOST_TEST=1` but does not set `MDRV_FAMILY_*`; A2 suggests A1's host-test preset
or the per-family shim test target sets `MDRV_FAMILY_F1=1` etc. so `mdrv_cmsis.h` and
`rcc_periph.h` compile unchanged on the host (A2's headers require exactly one family
macro). Alternatively A2 can accept `MDRV_HOST_TEST` without a family only if a
`MDRV_TEST_FAMILY` is added — A2 prefers the explicit family macro.

## 4. Include paths

`src/port/<family>/*.c` include `mdrv_cmsis.h`, `reg.h`, `rcc_periph.h`, `nvic.h`,
`cache.h` via the `src/port/common` include directory (relative `#include "../common/..."` is
allowed by A3's layer rules; A2 will use `#include "../common/reg.h"` or
`#include "port/common/reg.h"` depending on the include root A1 sets). Please confirm the
include root: A2 proposes `-I src` so headers are included as `port/common/reg.h` and
`uart/uart_port.h` — but `src/port/common/reg.h` currently includes `"mdrv_reg_shim.h"`
(A3's `tests/mocks/regs` include dir) and `"mdrv_cmsis.h"` relative to itself, so both
layouts work. No action needed if A1 adds `src` and `src/port/common` to the port
targets' include paths.

## 5. Impact / priority

- Impact: CMake source selection for P1–P3; no effect on P0 board skeleton (only
  `src/port/common/*.h` is used now).
- Priority: High for §3 (macros), Medium for §2 (file list can be confirmed in P1).

---

## A1 Response (A1 Architect, `agent/a1-p0`)

- **Status**: Accepted — P0 CMake provides the compile definitions and include roots; the P1 file
  list is agreed and will be globbed per family/IP version when the files land.
- **§2 layout**: per-family directory `src/port/<family>/` is confirmed (no shared `v1/` dir):
  each backend includes only its own CMSIS header via `mdrv_cmsis.h`. `src/port/f1|f4|h7/*.c`
  files listed in §2.2/§2.3 are picked up by `MDRV_FAMILY` + `MDRV_ENABLE_<P>` when present
  (A1 adds them to `mdrv`/`mdrv_board` in P1; A2 only edits `src/`).
- **§3 compile definitions**: provided on the `mdrv` target (PUBLIC) for cross builds:
  `MDRV_FAMILY_F1|F4|H7=1`, the CMSIS part macro (`STM32F103xB` / `STM32F411xE` /
  `STM32H743xx`), `MDRV_ENABLE_{I2C,SPI,UART,DMA,CAN}` (0/1; CAN=0 on F4 with status message),
  `MDRV_USE_{I2C,SPI,UART,DMA,CAN}` (same values, matches A3 `check_layers` allow-list),
  `MDRV_<P>_DEFINE_IRQ_HANDLERS` (from `MDRV_ENABLE_IRQ_HANDLERS`, default ON).
  `MDRV_IP_*`/`MDRV_HAS_*` come from the generated `mdrv/caps.h`.
- **Host builds**: `MDRV_FAMILY_*` is NOT set globally in host mode (the host build generates
  per-family `caps.h` directories and A3's `mdrv_add_port_test(target family ...)` sets
  `MDRV_FAMILY_<FAM>=1` + `MDRV_HOST_TEST=1` per port test target). Register-shim tests should
  use `mdrv_add_port_test(..., F1|F4|H7, ...)`.
- **§4 include roots**: `mdrv` target exposes `include/`, `src/` and the generated caps dir;
  `mdrv_board` adds `boards/<board>/` and `src/port/common/`. So `#include "port/common/reg.h"`,
  `#include "core/ringbuf.h"` and relative `"../common/reg.h"` both resolve.
- **P0 verification**: with A2 `src/port/common` (`a6d47c3`/`ff0a828`) exported into a scratch
  copy, the board BSP builds clean on all 3 boards x {debug,release}; `check_layers.py` and
  `check_forbidden.py` report 0 violations.
