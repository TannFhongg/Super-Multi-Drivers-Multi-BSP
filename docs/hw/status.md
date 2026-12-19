# Hardware verification status (peripheral × board × mode)

**Rule**: default is `UNTESTED-HW`. `SIM-OK` is set only when host tests/model pass for
the named mode; `HIL-OK` is set only when A3 provides a real hardware log for the exact
commit and board. P0 user-confirmed blink is recorded in `baocao.md` (not a per-commit
HIL log). P1 DMA/UART code is `UNTESTED-HW`; host fake-port tests pass for F1/F4/H7
(see `tests/unit/drivers/`) so the portable logic is `SIM-OK` while register backends
remain `UNTESTED-HW` on target.

Last updated: 2026-12-19 (P1: DMA core + UART implemented; host fake-port tests green;
no HIL log for P1).

## Legend

- `UNTESTED-HW` — not run on hardware (and no host simulation yet).
- `SIM-OK` — host unit/port/model tests pass (requires P1+ driver code).
- `HIL-OK` — hardware log recorded (A3 evidence; never set by A2 alone).
- `N/A` — peripheral absent on that board.

## 1. I2C

| Board | Poll | IRQ | DMA |
|---|---|---|---|
| BluePill (F1, I2C1/2) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW |
| BlackPill (F4, I2C1/2/3) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW |
| H743VIT6 (H7, I2C1-4) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW (I2C4 DMA N/A v1.0) |

## 2. SPI

| Board | Poll | IRQ | DMA |
|---|---|---|---|
| BluePill (F1, SPI1/2) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW |
| BlackPill (F4, SPI1-5) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW |
| H743VIT6 (H7, SPI1-6) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW (SPI6 DMA N/A v1.0) |

## 3. UART

Portable `src/uart/uart.c` logic: `SIM-OK` (host fake-port tests `test_driver_uart_core_{f1,f4,h7}`,
45/45 CTest in scratch integration). Register backends `uart_v1.c`/`uart_v2.c` and IRQ glue:
`UNTESTED-HW` on target (no HIL log).

| Board | Poll | IRQ | DMA |
|---|---|---|---|
| BluePill (F1, USART1-3) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) |
| BlackPill (F4, USART1/2/6) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) |
| H743VIT6 (H7, USART1-3/6, UART4/5/7/8) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) |

## 4. DMA

Portable `src/dma/dma.c` logic: `SIM-OK` (host fake-port tests `test_driver_dma_core_{f1,f4,h7}`).
Register backends `dma_{f1,f4,h7}.c`, `dma_map_*.c` and IRQ glue: `UNTESTED-HW` on target.

| Board | MEM2MEM | MEM2PERIPH | PERIPH2MEM |
|---|---|---|---|
| BluePill (F1, DMA1 7 ch) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) |
| BlackPill (F4, DMA1/2 streams) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) |
| H743VIT6 (H7, DMA1/2 + DMAMUX1) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) | UNTESTED-HW (portable SIM-OK) |

## 5. CAN

| Board | Normal | Loopback | Silent |
|---|---|---|---|
| BluePill (F1, bxCAN CAN1) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW |
| BlackPill (F4) | N/A | N/A | N/A |
| H743VIT6 (H7, FDCAN1/2) | UNTESTED-HW | UNTESTED-HW | UNTESTED-HW |

## 6. `src/port/common/` helpers

| Helper | Target (F1/F4/H7) | Host (`MDRV_HOST_TEST`) |
|---|---|---|
| `reg.h` | UNTESTED-HW | Compile + shim smoke test passed locally (scratch, not committed) |
| `rcc_periph.h` | UNTESTED-HW | Compile + shadow-CMSIS smoke test passed locally (scratch) |
| `nvic.h` | UNTESTED-HW | Compile check with stub hooks passed locally (scratch) |
| `cache.h` | UNTESTED-HW (H7 M7 path compiled only) | Compile check with stub hooks passed locally (scratch) |

## 7. HIL evidence log

| Date | Commit | Board | Suite | Result | Evidence |
|---|---|---|---|---|---|
| — | — | — | — | — | none |
