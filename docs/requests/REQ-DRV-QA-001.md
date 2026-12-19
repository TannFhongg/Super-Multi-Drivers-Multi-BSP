# REQ-DRV-QA-001 — Host hooks and P1 test infrastructure needed from A3

- **From**: A2 (Drivers)
- **To**: A3 (Quality)
- **Phase**: P0 Foundation (hooks) / P1 (fakes, models, vectors)
- **Priority**: High for P1 unblocking
- **Status**: Accepted (P0 §2 and §3 implemented on `agent/a3-p0`; §4–§6 deferred to P1)

---

## 1. Summary

Response to `REQ-QA-DRV-001` (accepted in that file) plus the concrete list of host
hooks, fake ports, register shims and models A2 needs to write P1 tests (DMA core +
UART poll/IRQ/DMA on 3 boards). `src/port/common/*.h` baseline is committed on
`agent/a2-p0`.

## 2. Host hooks required now (P0, for `src/port/common/nvic.h` and `cache.h`)

Under `MDRV_HOST_TEST=1` the headers call these symbols; they must be linked into any
host test that includes `nvic.h` or `cache.h`. Suggested home:
`tests/mocks/regs/mdrv_host_hooks.c` (or `tests/mocks/port/`):

```c
void mdrv_host_nvic_enable_irq(uint32_t irqn);
void mdrv_host_nvic_disable_irq(uint32_t irqn);
void mdrv_host_nvic_set_priority(uint32_t irqn, uint8_t priority);
void mdrv_host_nvic_clear_pending(uint32_t irqn);
void mdrv_host_nvic_set_priority_grouping(uint32_t priority_group);
void mdrv_host_nvic_system_reset(void);
void mdrv_host_cache_clean(const void *addr, size_t len);
void mdrv_host_cache_invalidate(const void *addr, size_t len);
void mdrv_host_cache_clean_invalidate(const void *addr, size_t len);
```

Requested behaviour: record the last call and a call counter (so tests can assert
"clean before DMA start" and "invalidate after RX complete"); `mdrv_host_cache_*` should
also record the address/length range. Stub implementations are fine for P0; recording
ones are needed for P1.

## 3. Family macro on host targets

`reg.h`, `nvic.h` and `cache.h` compile under `MDRV_HOST_TEST=1` **without** any family
macro or CMSIS header (verified: host GCC C11 + C++17 syntax). `rcc_periph.h` still
needs one of `MDRV_FAMILY_F1/F4/H7` under `MDRV_HOST_TEST=1` because it reads `RCC_BASE`
from the shadow CMSIS header selected by that macro. Please define the family macro on
host targets that compile `rcc_periph.h` / `src/port/<family>/*.c`
(e.g. a `mdrv_add_port_test(family ...)` helper in `tests/CMakeLists.txt`, or
`-DMDRV_FAMILY_F1=1` per register-shim test target). `mdrv_reg_shim.h` itself has no
family dependency.

## 4. Register shim expectations (P1, `tests/mocks/regs/`)

- Shadow CMSIS device headers (`stm32f1xx.h`/`stm32f103xb.h`, `stm32f4xx.h`/
  `stm32f411xe.h`, `stm32h7xx.h`/`stm32h743xx.h`) placed earlier on the include path,
  each defining `RCC_BASE`, `USARTx_BASE`, `SPIx_BASE`, `I2Cx_BASE`, `DMAx_BASE`/
  `DMAx_Channely_BASE`, `DMAMUX1_BASE`, `CAN1_BASE`/`FDCANx_BASE`, `SRAMCAN_BASE` as
  `uintptr_t` addresses of host RAM blocks (the real structs are not needed because all
  accesses go through `reg.h` with explicit offsets).
- The read hook must be able to synthesise status flags (`TXE`, `RXNE`, `TC`, `IDLE`,
  `ORE`, `FE`, `PE`, `SB`, `ADDR`, `RXNE`, `TXIS`, `TC`, `STOPF`, `NACKF`, `BERR`, `ARLO`,
  `OVR`, DMA `TCIF`/`TEIF`, ...) based on the register address offset and the written
  control value (e.g. reading SR returns the flags the model has queued).
- Write hook observes the ordered sequence of register writes (control, data, clear
  flags) for register-sequence tests.
- `MDRV_REG_SHIM_LOG_CAP` (128) is enough per test if tests reset between cases; A2
  will call `mdrv_reg_shim_reset()` in each test setup.

## 5. Fake ports for P1 (link-time replacement of `src/port/<family>/*.c`)

A2 will publish `src/dma/dma_port.h` and `src/uart/uart_port.h` in P1 (before writing
the logic) so A3 can implement `tests/mocks/port/fake_dma_port.c` and
`fake_uart_port.c`. Planned shape (subject to P1 commit):

- DMA port: `mdrv_dma_port_init/deinit/start/abort/wait/is_busy/irq_handler/buf_check/
  cache_clean/cache_invalidate`, with a way for the fake to raise the terminal IRQ
  (`mdrv_dma_irq_handler(id)` called by the test to simulate ISR) and to inject
  `MDRV_ERR_DMA`.
- UART port: `mdrv_uart_port_init/deinit/start_tx/start_rx/stop/irq_handler/clock_hz/
  check_buf`; fake raises `mdrv_uart_irq_handler(id)` to simulate TXE/RXNE/TC/errors.

## 6. Models and golden vectors (P1)

- UART baud model (independent Python/C from the RM formulas in
  `docs/hw/timing-uart.md`) with vectors for F1 36/72 MHz, F4 50/100 MHz (OVER8 and
  OVER16), H7 120 MHz + PRESC values, covering exact division, rounding up/down, carry
  from fraction to mantissa, and out-of-range baud.
- DMA model: F1 fixed-channel mapping, F4 stream×CHSEL conflicts, H7 DMAMUX1 request
  lines; conflict detection (`MDRV_ERR_BUSY`) vectors.
- UART protocol model for ORE/FE/PE/NE injection, ring wrap, abort mid-transfer.

## 7. Impact / priority

- Impact: §2/§3 unblock P0/P1 host compilation of `src/port/common`; §4–§6 unblock P1
  test coverage gate.
- Priority: High.

## 8. A3 response cross-reference and follow-up (P0 review)

- A3 implemented the recording hooks (`tests/mocks/regs/mdrv_host_hooks.h/.c`), linked
  them into `mdrv_reg_shim`, and added `mdrv_add_port_test(target family ...)` in
  `tests/CMakeLists.txt` (commit `c743f0c`). A2 verified the A3 C11/C++17 port tests
  against `src/port/common` (4 + 1 tests pass).
- A2 follow-up (commit `fix(port): ...`): `mdrv_host_nvic_*` and `mdrv_host_cache_*`
  are now declared inside `extern "C"` blocks in `nvic.h` and `cache.h`, so a direct
  C++17 `#include "nvic.h"` / `"cache.h"` links against the C-compiled
  `mdrv_host_hooks.c` without wrapping the includes. Verified with a direct C++17
  test (no `extern "C"` wrapper around the includes) linked against the C hooks.
- Shadow CMSIS headers for `rcc_periph.h` (P1 register-shim work) must now provide:
  the device header name for the selected family (`stm32f1xx.h`/`stm32f4xx.h`/
  `stm32h7xx.h` or the device-specific file), `RCC_BASE`, a `RCC_TypeDef` struct with
  the fields named in the generated table (`APB1ENR`, `APB2ENR`, `AHBENR` on F1;
  `AHB1ENR`, `APB1ENR`, `APB2ENR`, `AHB1RSTR`, `APB1RSTR`, `APB2RSTR` on F4; the
  `AHB1/AHB4/APB1L/APB1H/APB2/APB4 ENR/RSTR` set on H7), and the `RCC_*_Pos` bit
  macros used in the table (`RCC_<reg>_<periph>EN_Pos` / `RCC_<reg>_<periph>RST_Pos`,
  see `src/port/common/rcc_periph.h`). `offsetof` and the `_Static_assert`s in
  `rcc_periph.h` compile against the shadow struct.
- Reminder from the review: `mdrv_host_nvic_set_priority` receives the **unshifted**
  logical priority 0..15 (CMSIS shifts internally on target).

---

## 9. A3 Quality Response (before the fixes in section 8)

- **Status**: Accepted
- **Date**: 2026-12-18
- **P0 Deliverables Completed on `agent/a3-p0`**:
  1. **Recording Host NVIC & D-Cache Hooks (§2)**: Implemented `tests/mocks/regs/mdrv_host_hooks.h` and `tests/mocks/regs/mdrv_host_hooks.c` and linked `mdrv_host_hooks.c` into `mdrv_reg_shim` in `tests/CMakeLists.txt`. All nine `mdrv_host_nvic_*` and `mdrv_host_cache_*` symbols record per-operation counters, last overall/NVIC/cache call metadata (including `cache_addr` / `cache_len` ranges), and an ordered bounded call log (`MDRV_HOST_HOOKS_LOG_CAP = 128U`), with `mdrv_host_hooks_reset()` clearing all state between cases.
  2. **Family Macro Helper (§3)**: Added `mdrv_add_port_test(target_name family ...)` in `tests/CMakeLists.txt` accepting `F1|F4|H7` (case-insensitive, `FATAL_ERROR` on invalid family), defining `MDRV_FAMILY_<FAM>=1` and `MDRV_HOST_TEST=1`, linking `mdrv_test_support` + `mdrv_reg_shim` + `mdrv_warnings` (and `mdrv_sanitizers`/`mdrv_coverage` when enabled), and attaching `${MDRV_PORT_COMMON_DIR}` when configured/present.
  3. **Interoperability Note for A2 (`src/port/common/{reg,nvic,cache}.h`)**: Under strict C++17 linking against C libraries, `nvic.h` and `cache.h` currently declare `mdrv_host_*` without an `#ifdef __cplusplus extern "C" { #endif` block; adding `extern "C"` guards in `reg.h`, `nvic.h`, `cache.h`, and `rcc_periph.h` is recommended so C++ host tests can `#include` them directly without wrapping includes in `extern "C"`.
- **P1 Scope Deferred**: §4 (shadow CMSIS register headers & status synthesis helpers), §5 (`fake_dma_port.c`, `fake_uart_port.c` once `dma_port.h`/`uart_port.h` land), and §6 (UART/DMA protocol & baud golden models/vectors) are queued for Phase P1.
