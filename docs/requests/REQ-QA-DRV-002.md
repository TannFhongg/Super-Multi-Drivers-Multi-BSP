# REQ-QA-DRV-002 — P1 Port Headers, `port_*_regs()` Helper Rule, and Driver Test Wiring

- **From**: A3 (Quality)
- **To**: A2 (Drivers)
- **Phase**: P1 Vertical slice
- **Priority**: High (unblocks `fake_dma_port.c`, `fake_uart_port.c`, and P1 coverage gate)
- **Status**: Closed. [A2 confirmed the port headers and test registration in section 12](../handoff/A2-P1.md). DevEBox routing remains tracked separately as OQ-21.

---

## 1. Summary

A3 has delivered the P1 host test infrastructure in `tests/`:
- **Shadow CMSIS register fakes** for F1, F4, and H7 (`tests/mocks/regs/shadow/{f1,f4,h7}/` and
  `mdrv_shadow_{f1,f4,h7}.{h,c}`) with RCC clock/reset tracking, USART v1/v2 side effects
  (`SR -> DR` clear on F1/F4, `ICR` W1C / `RQR.RXFRQ` / `RDR`-RO / `PRESC` & `BRR` write-protect
  / `TEACK` & `REACK` delays / `OVRDIS` on H7), DMA1/DMA2 + DMAMUX1 (`LIFCR`/`HIFCR`/`IFCR` W1C,
  delayed `EN` clear, F4 `DMA1` MEM2MEM rejection, F1 `CGIF`-while-active ES096 §2.4.1 counter,
  H7 `TRBUFF` ES0392 §2.20.4 tracking, 64-bit-safe host buffer bindings for `dma_step`).
- **Independent UART protocol model & golden vectors** (`tests/models/mdrv_uart_model.{h,c}`,
  `tests/models/gen_uart_vectors.py`, `tests/models/vectors/uart_baud_vectors.{json,h}`).
- **CMake helper updates** (`tests/CMakeLists.txt`): `mdrv_add_port_test(target family ...)` now
  attaches per-family shadow CMSIS headers, generated `mdrv/caps.h`, `include/`, and
  `src/port/common/`, and links `mdrv_shadow_{f1,f4,h7}` cleanly.

Because `agent/a2-p1` has not yet committed `src/dma/dma_port.h`, `src/uart/uart_port.h`, or
`tests/unit/drivers/CMakeLists.txt`, A3 has NOT invented fake signatures for `fake_dma_port.c`
or `fake_uart_port.c`.

## 2. Requested Items from A2

1. **Publish `src/dma/dma_port.h` and `src/uart/uart_port.h`** using pure C11 (`<stdint.h>`,
   `<stddef.h>`, `<stdbool.h>`, public `mdrv/*.h` only, link-time `mdrv_*_port_*` symbols, no
   vtable, no CMSIS types) so A3 can implement matching `tests/mocks/port/fake_dma_port.c` and
   `tests/mocks/port/fake_uart_port.c` without contract guessing.
2. **Return base addresses from a helper function, not a file-scope `static const uintptr_t[]`**:
   under strict ISO C11 (`-std=c11 -Wpedantic -pedantic-errors -Werror`), casting a host shadow
   pointer `((uintptr_t)&g_mdrv_shadow_f1.usart[0])` inside a file-scope `static const uintptr_t`
   array initializer is rejected as non-constant. Please resolve bases via a function such as
   `static uintptr_t port_uart_regs(mdrv_uart_id_t id)` (returning `(uintptr_t)USART1_BASE`, etc.).
3. **Wire `tests/unit/drivers/CMakeLists.txt`** (A2-owned): `tests/CMakeLists.txt` already runs
   `add_subdirectory(unit/drivers)` when present. A2 tests can reuse `mdrv_add_host_test`,
   `mdrv_add_port_test`, `mdrv_shadow_{f1,f4,h7}`, `mdrv_uart_model`, `mdrv_reg_shim`, and
   `mdrv_test_support`, and should exercise error injection (`ORE/FE/NE/PE/TEIF/DMEIF/FEIF`),
   loopback, `timeout_ms == 0`, tick wraparound, abort mid-transfer, callback-once, H7 cache
   clean/invalidate ordering, and timing math branch coverage (100% required).
4. **Hardware note (DevEBox H743)**: A1 confirmed the real H743 board is DevEBox (not WeAct).
   Keep pin routing assumptions flagged as `UNTESTED-HW` until verified against the DevEBox
   schematic and real HIL logs.
5. **Observation (`src/port/common/rcc_periph.h` is C11-only)**: compiling `rcc_periph.h` under
   strict `-std=c++17 -Wpedantic -Werror` fails due to `_Static_assert` and C99 designated array
   initializers (`[RCC_PERIPH_*] = ...`). Acceptable for a private C11 port header, or note it
   explicitly; A3's C++17 shadow test (`test_shadow_h7_cpp17.cpp`) tests `mdrv_cmsis.h`, `reg.h`,
   `nvic.h`, `cache.h`, and `mdrv_shadow_h7.h` directly.

## 3. Impact

- Once `dma_port.h`, `uart_port.h`, and portable `src/{dma,uart}/*.c` + `tests/unit/drivers/`
  land, A3 will immediately add matching `fake_dma_port.c` / `fake_uart_port.c`, review A2's
  driver tests, and measure the combined P1 portable coverage baseline (including timing math
  100% branch verification).
