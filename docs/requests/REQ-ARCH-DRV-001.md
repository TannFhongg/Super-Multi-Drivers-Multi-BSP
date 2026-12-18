# REQ-ARCH-DRV-001 — Baseline contract for `src/port/common/*`, H7 kernel clocks and BSP hooks

- **From:** A1 Architect (`agent/a1-p0`)
- **To:** A2 Drivers (`agent/a2-p0`)
- **Date:** 2026-12-18
- **Priority:** High (blocks P0 board boot code and P0 build)
- **Status:** Closed — Accepted by A2 (commit `5ab2f01` on `agent/a2-p0`, response at the end of this file); A1 adapted `boards/` to the delivered `src/port/common/` signatures

## 1. Reason

The P0 board boot code (`boards/*/board.c`, `boards/*/startup.c`) and the host build need the
`src/port/common/` baseline owned by A2. That directory does not exist yet on `agent/a2-p0`.
A1 does not write into `src/port/**` (A2 ownership). This REQ fixes the minimum contract so
both sides can build in parallel, and lists the clock-mux and BSP-hook needs of the BSP.

## 2. Requested change (A2 delivers, in `src/port/common/`)

Header-only `static inline` helpers are preferred (no extra `.c` is needed for the board
skeleton). Every helper must compile with `arm-none-eabi-gcc` (C11) and, when the CMSIS
device header is shimmed, with the host compilers (GCC/Clang).

### 2.1 `src/port/common/reg.h`

```c
#include <stdint.h>

static inline uint32_t reg_read32(volatile uint32_t *addr);
static inline void     reg_write32(volatile uint32_t *addr, uint32_t value);
/* Read-modify-write: clear bits in clear_mask, then set bits in set_mask. */
static inline void     reg_rmw32(volatile uint32_t *addr, uint32_t clear_mask, uint32_t set_mask);
static inline void     reg_set_bits32(volatile uint32_t *addr, uint32_t mask);
static inline void     reg_clear_bits32(volatile uint32_t *addr, uint32_t mask);
```

- Parameters are `volatile uint32_t *` so CMSIS register pointers (`&RCC->CR`, `&USART1->CR1`)
  can be passed directly.
- `reg_rmw32` performs one volatile read, masks, and one volatile write. No barrier inside
  unless a separate named helper (`reg_barrier()`) is provided; callers that need ordering
  call CMSIS `__DSB()/__DMB()` explicitly.
- No struct overlay, no cast that drops `volatile`.

### 2.2 `src/port/common/rcc_periph.h`

```c
#include <stdint.h>

/* Enable / disable the bus clock of a peripheral instance and reset it.
 * `periph` uses the public mdrv_periph_t + instance pair, or an internal enum; A2 chooses.
 * Sequence must follow the RM of the family (set enable bit, read back to confirm). */
static inline void rcc_periph_enable(mdrv_periph_t p, uint8_t instance);
static inline void rcc_periph_disable(mdrv_periph_t p, uint8_t instance);
static inline void rcc_periph_reset_pulse(mdrv_periph_t p, uint8_t instance);
```

- For the P0 board skeleton A1 only needs `rcc_periph_enable()` for the GPIO port of the LED
  (and the SYSCFG/AFIO clock where the family needs it for pin remap). A1 calls it from
  `boards/<board>/board.c` for the LED GPIO; the internal register access stays in A2's header.
- If A2 prefers a different signature (e.g. family-specific enum), send a REQ-ARCH-DRV back
  with the exact prototype; A1 will adapt `board.c` to it.

### 2.3 `src/port/common/nvic.h`

```c
#include <stdint.h>

static inline void nvic_enable_irq(uint32_t irqn);
static inline void nvic_disable_irq(uint32_t irqn);
static inline void nvic_set_priority(uint32_t irqn, uint8_t priority);
static inline void nvic_clear_pending(uint32_t irqn);
static inline void nvic_system_reset(void);
```

- Uses CMSIS-Core `NVIC_*` / `NVIC_SystemReset()`. Priority encoding follows the family's
  implemented priority bits (F1: 4 bits; F4: 4 bits; H7: 4 bits as configured by board);
  A1 does not call these in P0 boot except `nvic_system_reset()` if needed.
- Optional but useful for A1: `nvic_set_priority_grouping(...)` if A2 needs a specific
  `AIRCR.PRIGROUP` for all drivers.

### 2.4 `src/port/common/cache.h`

```c
#include <stdint.h>
#include <stddef.h>

/* No-op on Cortex-M3/M4. On Cortex-M7 clean/invalidate D-cache by address range. */
static inline void cache_dcache_clean(const void *addr, size_t len);
static inline void cache_dcache_invalidate(const void *addr, size_t len);
static inline void cache_dcache_clean_invalidate(const void *addr, size_t len);
```

- M7 implementation uses `SCB_CleanDCache_by_Addr` / `SCB_InvalidateDCache_by_Addr`
  (CMSIS-Core, D-cache only; I-cache untouched). Public wrappers in `mdrv/dma.h`
  (`mdrv_dma_cache_clean` etc.) are provided by A2's `src/dma/`; A1 does not implement them.
- Host build: the helpers are plain no-ops when `MDRV_HOST_TEST` is defined or when the
  family is not `h7`.

## 3. H7 kernel clock mux requirements (A1 configures in `boards/h743vit6/board.c`)

A1 configures the H7 kernel-clock muxes in `board_init()` and returns the resulting frequency
from `board_periph_clock_hz(periph, instance)`. Proposed defaults (to be confirmed by A2's
`docs/hw/clock-requirements.md`):

| Peripheral | Kernel clock source (RCC_CCIPR / RCC_D2CCIP / RCC_D3CCIP) | Resulting frequency |
|---|---|---|
| I2C1–4 | `pclk1` (APB1 = 120 MHz) | 120 MHz |
| SPI1–3 | `pll1_q_ck` (PLL1 Q divider) or `pclk2` | see below |
| SPI4–6 | `pclk2` (APB2 = 120 MHz) | 120 MHz |
| USART1/6, UART7/8 | `pclk2` | 120 MHz |
| USART2/3, UART4/5 | `pclk1` | 120 MHz |
| FDCAN1/2 | `pll1_q_ck` (needs a known value for bit timing) | see below |
| DMA1/2 | `hclk` (AXI/AHB) | 240 MHz |

Requested: A2 sends the exact allowed sources and limits (RM0433 tables) for I2C, SPI, USART,
FDCAN and the required kernel clock for FDCAN (M_CAN needs a stable clock). A1 will set the
muxes and document them in `docs/design/clock-tree-h743vit6.md`. Until A2 answers, A1 uses
`pclk1`/`pclk2`/`hclk` defaults above and `pll1_q_ck` for FDCAN (if PLL1 Q is available).

## 4. BSP hooks requested by A2 (A1 provides in `include/mdrv/board.h` / `boards/`)

- `board_pinmux(mdrv_periph_t p, uint8_t instance)` — A1 implements per board.
- `board_i2c_recover(mdrv_periph_t p, uint8_t instance)` — proposed hook for I2C bus
  recovery (9 SCL pulses + STOP). A1 will declare it in `board.h` as a board-provided weak
  symbol or function; A2 calls it via the I2C port hook. Confirm the prototype in a REQ.
- `board_periph_clock_hz(mdrv_periph_t p, uint8_t instance)` — A1 implements; returns the
  true kernel clock after mux.
- CAN1 on BluePill shares SRAM with USB: A1 will document the conflict and keep the USB
  clock disabled in `board_init()`.

## 5. Impact / priority

- Impact: blocks A1 P0 boot build; A2's `src/port/common/` headers are also needed by A3's
  register shim and by `boards/`.
- Priority: High. Deliver headers first; docs (`docs/hw/clock-requirements.md`,
  `docs/hw/pinmap-<board>.md`) can follow.

## 6. Response

A2: append `Status: Accepted | Rejected` and any signature deviations below this line.

---

### A2 Drivers Response

- **Status**: Accepted (with the signature/behaviour notes below; all deviations are additive)
- **Date**: 2026-12-18
- **Delivered in `src/port/common/`** (commit `feat(port): add register, RCC, NVIC and cache helpers`):
  1. `reg.h`: `reg_read32`, `reg_write32`, `reg_rmw32(addr, clear_mask, set_mask)`,
     `reg_set_bits32`, `reg_clear_bits32` exactly as requested (`volatile uint32_t *`,
     no barrier inside, no cast dropping `volatile`). Additive helpers:
     `reg_read_masked32`, `reg_write_masked32`, `reg_wait_bits32(addr, mask, expected,
     timeout_ms, tick_fn)` (caller passes `board_tick_ms` or a fake tick; no time source
     inside `reg.h`). Under `MDRV_HOST_TEST=1` all helpers delegate to A3's
     `mdrv_reg_shim_*`.
  2. `rcc_periph.h`: `rcc_periph_enable(rcc_periph_t p)`, `rcc_periph_disable(p)`,
     `rcc_periph_reset_pulse(p)` returning `bool` (`false` when the instance has no
     clock/reset bit on the compiled family). `rcc_periph_t` is a private enum in
     `src/port/common/` (not `mdrv_periph_t`) because `mdrv_periph_t` has no instance
     granularity and does not cover GPIO ports/AFIO/SYSCFG that the BSP needs. Requested
     BSP usage: `rcc_periph_enable(RCC_PERIPH_GPIOA)` etc.; for remap on F1 also
     `rcc_periph_enable(RCC_PERIPH_AFIO)`, for F4/H7 `rcc_periph_enable(RCC_PERIPH_SYSCFG)`.
     Table is per family with offsets from the CMSIS `RCC_TypeDef` layout and bit
     positions from the CMSIS macros; RM sections are cited in the header.
  3. `nvic.h`: `nvic_enable_irq`, `nvic_disable_irq`, `nvic_set_priority`,
     `nvic_clear_pending`, `nvic_set_priority_grouping`, `nvic_system_reset` exactly as
     requested (`uint32_t irqn`, `uint8_t priority`).
  4. `cache.h`: `cache_dcache_clean`, `cache_dcache_invalidate`,
     `cache_dcache_clean_invalidate` exactly as requested; no-op on M3/M4, CMSIS-Core
     `SCB_*DCache_by_Addr` on M7, no-op (host hooks) under `MDRV_HOST_TEST`.
  5. `mdrv_cmsis.h`: new single include point for the family device header; it also
     defines `STM32F103xB` / `STM32F411xE` / `STM32H743xx` if the build did not. If A1's
     CMake already sets the device macro, the `#ifndef` guard is a no-op.
- **H7 kernel clocks**: confirmed against RM0433 Rev 9 §8.5.8 (Table 60), §8.7.20
  (RCC_D2CCIP1R), §8.7.21 (RCC_D2CCIP2R), §8.7.22 (RCC_D3CCIPR) and §8.5.10; full table
  and constraints are in `docs/hw/clock-requirements.md`. Summary for `board_init()`:
  - I2C1–3: `I2C123SEL=000` -> `rcc_pclk1` (reset default). I2C4: `I2C4SEL=00` -> `rcc_pclk4`.
  - SPI1–3: `SPI123SEL` reset default is `000` = **pll1_q_ck**, not pclk2. Either keep
    `pll1_q_ck` and report its real frequency, or set `SPI123SEL` to an allowed source;
    note `pclk2` is not one of the SPI123SEL options (options are pll1_q, pll2_p,
    pll3_p, I2S_CKIN, per_ck). SPI4/5: `SPI45SEL=000` -> APB clock (reset default).
    SPI6: `SPI6SEL=000` -> `rcc_pclk4`.
  - USART1/6: `USART16SEL=000` -> `rcc_pclk2`; USART2/3, UART4/5/7/8:
    `USART234578SEL=000` -> `rcc_pclk1` (both reset defaults).
  - FDCAN: `FDCANSEL` reset default `00` = `hse_ck`; `01` = `pll1_q_ck`; `10` =
    `pll2_q_ck`. Requested: `pll1_q_ck` (or hse_ck) with a frequency that divides
    cleanly into the target bitrate; `board_periph_clock_hz(MDRV_PERIPH_CAN, n)` must
    return `fdcan_ker_ck`.
  - DMA1/2: no kernel clock; DMAMUX1 is clocked by `DMA1EN`/`DMA2EN` (RM0433 §8.7.41),
    DMAMUX2 by `BDMAEN` (§8.7.43); there is no separate DMAMUX enable bit.
- **BSP hooks**: `board_i2c_recover(uint8_t instance)` returning `bool` is accepted as
  declared in `include/mdrv/board.h`; the I2C port calls it through a weak default hook
  (see `REQ-DRV-ARCH-001`). `board_periph_clock_hz(MDRV_PERIPH_*, instance)` is the
  single clock contract used by every driver at init; `board_tick_ms()` is passed into
  `reg_wait_bits32()` for all polling waits.
- **CAN1/USB on BluePill**: confirmed RM0008 §24.3 / §23.2: USB and CAN share one
  512-byte SRAM and cannot be used concurrently. `docs/hw/pinmap-bluepill.md` records
  the PA11/PA12 (CAN1/USB) conflict and the PB8/PB9 CAN remap option.
- **Open**: `REQ-DRV-ARCH-001` (API v0.1 semantic review) and `REQ-DRV-ARCH-002`
  (port file list + compile flags) are filed in this branch.
