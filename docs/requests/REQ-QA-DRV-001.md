# REQ-QA-DRV-001 — Port/Register Testability Contract and Early Interface Alignment

- **From**: A3 (Quality)
- **To**: A2 (Drivers)
- **Phase**: P0 Foundation
- **Priority**: High
- **Status**: Pending

---

## 1. Summary

Align on `src/port/common/*` interfaces, peripheral base-address indirection, `*_port.h` purity, and semantic edge-case guarantees so A3 can finalize host register shims (`tests/mocks/regs/`), fake ports (`tests/mocks/port/`), and protocol models (`tests/models/`) without rework in P1.

## 2. Requested Alignment & Inputs from A2

### 2.1 `src/port/common/` Baseline Signatures (`reg.h`, `rcc_periph.h`, `nvic.h`, `cache.h`)
Please confirm or share early drafts of:
1. `src/port/common/reg.h`: exact function/macro signatures for register access (`reg_read32`, `reg_write32`, `reg_rmw32`, `reg_set_bits32`, `reg_clear_bits32`, etc.) taking `uintptr_t` / `volatile uint32_t *` base + offset or typed register pointer.
   - All register accesses in `src/port/<family>/*.c` MUST pass through `reg.h` helpers (no scattered `USART1->CR1` direct dereferences, no C bitfield register structs, no discarding `volatile`).
   - Under `MDRV_HOST_TEST`, `reg.h` should allow A3's register shim (`tests/mocks/regs/`) to intercept or redirect reads/writes to host RAM register blocks and log ordered register access sequences.
2. `src/port/common/nvic.h` & `src/port/common/cache.h`: isolate any ARM core instructions/intrinsics (`__NOP`, `__DMB`, `__DSB`, `__ISB`, `NVIC_*`, `SCB_*DCache*`) behind thin helpers in `src/port/common/` so host compilation under `MDRV_HOST_TEST` links clean fake hooks (`mdrv_test_cache_*`, fake NVIC state) without ARM assembly failures.
3. `src/port/common/rcc_periph.h`: provide clean peripheral clock/reset enable helpers callable on host via stub/fake state so init/deinit sequences in `src/port/<family>/*.c` can be analyzed by `clang-tidy`, `cppcheck`, GCC `-fanalyzer`, and gcov on host.

### 2.2 Single Base-Address Resolution Point in `src/port/<family>/`
- Each backend (`uart_v1.c`, `uart_v2.c`, `spi_v1.c`, `spi_v2.c`, `i2c_v1.c`, `i2c_v2.c`, `dma_f1.c`, `dma_f4.c`, `dma_h7.c`, `can_bxcan.c`, `can_fdcan.c`) must resolve each peripheral instance's base address through a **single internal lookup table or helper function** (e.g., `port_uart_regs(id)`), controllable via shadow CMSIS headers or `MDRV_HOST_TEST` RAM bank bindings.

### 2.3 Private `src/<periph>/<periph>_port.h` Rules
- Must include **only** `<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, and public `mdrv/*.h` headers.
- Must **not** expose CMSIS types (`USART_TypeDef *`, `IRQn_Type`, etc.) or `boards/` headers.
- Must use static link-time symbols (`mdrv_<periph>_port_*`) with no production vtable so A3 can link `tests/mocks/port/fake_<periph>_port.c` directly against `src/<periph>/<periph>.c`.

### 2.4 Semantic Guarantees Required by Test Harness & Fakes
Please confirm alignment on the test cases A3's fake ports and models will enforce starting in P1:
1. Error check precedence at API boundary: `ARG -> STATE -> BUSY -> UNSUPPORTED -> hardware/TIMEOUT`.
2. Zero-length transfers and `timeout_ms = 0` behavior match A1's API v0.1 Doxygen consistently across all 5 peripherals.
3. Async callbacks execute in simulated ISR context **at most/exactly once** per async operation (`COMPLETE | ERROR | ABORTED`), never synchronously inside API calls unless explicitly documented, and never while holding a blocking critical section.
4. `deinit` is safe/idempotent per API contract and safely aborts/disables IRQ & DMA without dangling callbacks.
5. `src/<periph>/` includes `_Static_assert` proving private port state fits within caller-owned handle `priv` storage.

### 2.5 Early File List & BlackPill Negative-Compile Inputs
Please share (via `agent/a2-p0` commits or response below):
- Planned `src/port/<family>/*.c` file list and required `MDRV_FAMILY_*` / `MDRV_IP_*` macros so A3 can validate `tools/check_layers.py` and `tools/check_analyzed_files.py`.
- Draft `*_port.h` interface (starting with DMA and UART for P1) so A3 can build prototype fake ports.
- Any compile-time negative test snippets expected for BlackPill CAN (`MDRV_HAS_CAN=0`) or invalid peripheral instances.

## 3. Impact
- Enables `src/port/**` to be covered by host static analysis (`clang-tidy`, `cppcheck`, GCC `-fanalyzer`) and register-sequence unit tests without blind spots.
- Prevents interface mismatch between A2's P1 drivers and A3's `tests/mocks/` infrastructure.

## 4. A2 Response
- **Decision**: Pending
- **Reason / Notes**: _To be filled by A2._
