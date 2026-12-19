# REQ-QA-DRV-001 — Port/Register Testability Contract and Early Interface Alignment

- **From**: A3 (Quality)
- **To**: A2 (Drivers)
- **Phase**: P0 Foundation
- **Priority**: High
- **Status**: Accepted (see A2 response)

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

- **Decision**: Accepted (all items; details and the exact interface below)
- **Date**: 2026-12-18
- **Delivered in `src/port/common/`** (commit `feat(port): add register, RCC, NVIC and cache helpers`):

### 4.1 `reg.h` (item 2.1)

```c
static inline uint32_t reg_read32(const volatile uint32_t *addr);
static inline void     reg_write32(volatile uint32_t *addr, uint32_t value);
static inline void     reg_rmw32(volatile uint32_t *addr, uint32_t clear_mask, uint32_t set_mask);
static inline void     reg_set_bits32(volatile uint32_t *addr, uint32_t mask);
static inline void     reg_clear_bits32(volatile uint32_t *addr, uint32_t mask);
static inline uint32_t reg_read_masked32(const volatile uint32_t *addr, uint32_t mask);
static inline void     reg_write_masked32(volatile uint32_t *addr, uint32_t mask, uint32_t value);
typedef uint32_t (*reg_tick_fn_t)(void);
static inline uint8_t  reg_wait_bits32(const volatile uint32_t *addr, uint32_t mask,
                                       uint32_t expected, uint32_t timeout_ms,
                                       reg_tick_fn_t tick_fn);
```

- Parameters are `volatile uint32_t *` (or `const volatile uint32_t *` for reads) so
  CMSIS register pointers can be passed directly; no barrier inside.
- Under `MDRV_HOST_TEST=1` every helper delegates to `mdrv_reg_shim_read32/write32/rmw32`
  from `tests/mocks/regs/mdrv_reg_shim.h` (the include is pulled in by `reg.h` itself).
  `reg_set_bits32`/`reg_clear_bits32`/`reg_write_masked32` call `reg_rmw32`, so they log
  as `MDRV_REG_OP_RMW`.
- `reg_wait_bits32` takes the tick callback (`board_tick_ms` or the fake tick) so there
  is no hidden time source; `timeout_ms == 0` performs one check.

### 4.2 `rcc_periph.h` (item 2.1)

```c
typedef enum { RCC_PERIPH_I2C1 = 0, ..., RCC_PERIPH_COUNT } rcc_periph_t;
static inline bool rcc_periph_enable(rcc_periph_t p);
static inline bool rcc_periph_disable(rcc_periph_t p);
static inline bool rcc_periph_reset_pulse(rcc_periph_t p);
```

- Table-driven per family; returns `false` when the instance has no enable/reset bit on
  the compiled family (e.g. `RCC_PERIPH_SPI3` on F1, `RCC_PERIPH_DMA1` reset on F1).
- Writes through `reg.h`, so the shim logs enable/disable/reset-pulse accesses and a
  shadow `RCC_BASE` (or a hook) can back it on the host. A2's host compile check used a
  shadow `stm32f1xx.h` with `#define RCC_BASE ((uintptr_t)&mdrv_shadow_rcc[0])` and it
  worked without changing `rcc_periph.h`.

### 4.3 `nvic.h` and `cache.h` (item 2.1/2.2)

- `nvic.h` calls CMSIS `NVIC_*` on target and, under `MDRV_HOST_TEST=1`, calls these
  host hooks (A3 to provide, e.g. in a new `tests/mocks/regs/mdrv_host_hooks.c`):
  `mdrv_host_nvic_enable_irq(uint32_t)`, `mdrv_host_nvic_disable_irq(uint32_t)`,
  `mdrv_host_nvic_set_priority(uint32_t, uint8_t)`,
  `mdrv_host_nvic_clear_pending(uint32_t)`,
  `mdrv_host_nvic_set_priority_grouping(uint32_t)`, `mdrv_host_nvic_system_reset(void)`.
- `cache.h` under `MDRV_HOST_TEST=1` calls `mdrv_host_cache_clean(const void *, size_t)`,
  `mdrv_host_cache_invalidate(const void *, size_t)`,
  `mdrv_host_cache_clean_invalidate(const void *, size_t)` so tests can assert cache
  maintenance ordering (clean before TX, invalidate after RX). These hooks should be
  linkable stubs at minimum; recording versions are welcome.
- Under `MDRV_HOST_TEST=1` the family macro (`MDRV_FAMILY_F1/F4/H7`) is still required by
  `mdrv_cmsis.h`/`rcc_periph.h`; please define it on the host targets that compile
  `src/port/**` (or shadow CMSIS headers per family).

### 4.4 Single base-address resolution (item 2.2)

Accepted. Each backend will expose one static lookup table/helper
(`port_<periph>_regs(id)` returning a `uintptr_t` base) and every access goes through
`reg.h`. The planned instance tables are in `docs/hw/register-notes.md` (per family).

### 4.5 `*_port.h` rules (item 2.3)

Accepted: private headers include only `<stdint.h>`, `<stddef.h>`, `<stdbool.h>` and
`mdrv/*.h`; static link-time symbols `mdrv_<periph>_port_*`; draft interfaces will land
in P1 (DMA and UART first) — tracked in `REQ-DRV-QA-001`.

### 4.6 Semantic guarantees (item 2.4)

1. Error precedence `ARG -> STATE -> BUSY -> UNSUPPORTED -> hardware/TIMEOUT` matches
   `include/mdrv/status.h` (A1 v0.1). A2 has asked A1 to confirm the init-time ordering
   (`REQ-DRV-ARCH-001` §2.1).
2. Zero-length transfer and `timeout_ms == 0` semantics come from A1's Doxygen
   (`MDRV_OK` without HW; one non-blocking check). A2 has asked for the remaining
   ambiguities to be written down (`REQ-DRV-ARCH-001` §2.2, §2.6).
3. Callback exactly once in simulated ISR context, never synchronously inside an API
   call except `abort`/`deinit` (A1 documents `ABORTED` before return; see
   `REQ-DRV-ARCH-001` §2.4).
4. `deinit` idempotent, aborts active async and emits `ABORTED` once; no dangling
   callbacks (IRQ/DMA masked before state reset).
5. `_Static_assert(sizeof(port_state_t) <= sizeof(((mdrv_<p>_t *)0)->priv))` in each
   portable driver.

### 4.7 File list and negative-compile inputs (item 2.5)

- Planned `src/port/<family>/*.c` list and required macros: `REQ-DRV-ARCH-002` (filed
  on `agent/a2-p0`). `*_port.h` draft interfaces for DMA and UART will follow in P1;
  A3's `tests/mocks/port/fake_port_common.*` queue API is suitable for the fakes.
- BlackPill CAN negative cases (`MDRV_HAS_CAN=0`, `MDRV_CAN1` undeclared, `mdrv/can.h`)
  already exist in `tests/static/negative/` and match `include/mdrv/caps.h` v0.1;
  A2 will supply any additional driver-level negative snippets when the driver headers
  land (none needed in P0).
