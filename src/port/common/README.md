# `src/port/common/` — shared register-level helpers (A2 owned)

Header-only helpers used by `src/port/<family>/**`, `boards/**` and the host
register shim. No `.c` file is required for the P0 baseline.

| Header | Purpose |
|---|---|
| `mdrv_cmsis.h` | Single include point for the CMSIS device header of the compiled family. Exactly one of `MDRV_FAMILY_F1/F4/H7` must be defined to 1: none or more than one is a compile error (`#error`). Selects `STM32F103xB`, `STM32F411xE`, `STM32H743xx` when the build does not define the device macro. |
| `reg.h` | `reg_read32`, `reg_write32`, `reg_rmw32(addr, clear_mask, set_mask)`, `reg_set_bits32`, `reg_clear_bits32`, `reg_read_masked32`, `reg_write_masked32`, `reg_wait_bits32`. All accesses keep `volatile`; no barrier is implicit. Under `MDRV_HOST_TEST=1` the helpers delegate to Agent 3's `mdrv_reg_shim_*` (`tests/mocks/regs/mdrv_reg_shim.h`). |
| `rcc_periph.h` | `rcc_periph_enable`, `rcc_periph_disable`, `rcc_periph_reset_pulse` over an `rcc_periph_t` enum. Table-driven per family; unavailable instances return `false`. Register offsets are `offsetof(RCC_TypeDef, field)` and bit positions are the CMSIS `RCC_*_Pos` macros (no numeric literals), with `_Static_assert` checks on the offsets, so a CMSIS header change that moves a register or bit fails at build time. RM section references in the header. |
| `nvic.h` | `nvic_enable_irq`, `nvic_disable_irq`, `nvic_set_priority`, `nvic_clear_pending`, `nvic_set_priority_grouping`, `nvic_system_reset`. Thin wrappers over CMSIS-Core `NVIC_*`; under `MDRV_HOST_TEST=1` they call `mdrv_host_nvic_*` test hooks (declared `extern "C"` for C++17 callers) and do not include any CMSIS header. `nvic_set_priority()` takes the unshifted logical priority `0..2^__NVIC_PRIO_BITS-1` (0 = highest); CMSIS `NVIC_SetPriority()` shifts it into the IPR/SHPR byte internally. |
| `cache.h` | `cache_dcache_clean`, `cache_dcache_invalidate`, `cache_dcache_clean_invalidate`. No-op on M3/M4; on M7 call CMSIS-Core `SCB_*DCache_by_Addr`. Under `MDRV_HOST_TEST=1` they call `mdrv_host_cache_*` test hooks (declared `extern "C"`) and do not include any CMSIS header. Invalidation discards whole 32-byte cache lines: the caller must own every line touched by the range (32-byte-aligned buffer such as `.dma_buffer`, or clean boundary lines first). |

## Conventions

- Family selection: exactly one of `MDRV_FAMILY_F1`, `MDRV_FAMILY_F4`, `MDRV_FAMILY_H7`
  must be defined to 1 by the build (CMake). None or more than one is a compile
  error. `MDRV_HOST_TEST=1` additionally routes the hardware-touching helpers to
  host hooks; `rcc_periph.h` still needs the family macro plus a shadow CMSIS header
  that defines `RCC_BASE`, `RCC_TypeDef` (with the named `*ENR`/`*RSTR` fields) and
  the `RCC_*_Pos` bit macros (see `REQ-DRV-QA-001` §9). `reg.h`, `nvic.h` and
  `cache.h` compile under `MDRV_HOST_TEST=1` without any family macro or CMSIS
  header.
- `rcc_periph_reset_pulse()` returns `false` for `RCC_PERIPH_DMA1` on F1: RM0008 has no
  AHB peripheral reset register on the F1 family.
- On H7, `DMAMUX1` shares the `DMA1EN`/`DMA2EN` enable bits and `DMAMUX2` shares `BDMAEN`
  (RM0433 §8.7.41, §8.7.43); there is no separate DMAMUX enable bit.
- `reg_wait_bits32()` takes a tick callback (`board_tick_ms` or a fake tick in tests) so
  no helper contains a wait loop without a time source.
- Host test hooks required by `nvic.h` / `cache.h` (to be provided by A3's shim, see
  `REQ-DRV-QA-001`): `mdrv_host_nvic_enable_irq`, `mdrv_host_nvic_disable_irq`,
  `mdrv_host_nvic_set_priority`, `mdrv_host_nvic_clear_pending`,
  `mdrv_host_nvic_set_priority_grouping`, `mdrv_host_nvic_system_reset`,
  `mdrv_host_cache_clean`, `mdrv_host_cache_invalidate`,
  `mdrv_host_cache_clean_invalidate`.
