# Register Shim Infrastructure (`tests/mocks/regs/`)

Owned by Agent 3 (Quality).

Provides deterministic host RAM register backing (`mdrv_reg_shim.h/.c`) for
register-level port testing (`src/port/<family>/*.c`) and static analysis under
`MDRV_HOST_TEST=1`.

## Integration Contract with A2 (`src/port/common/reg.h`)

1. All register reads/writes in `src/port/<family>/*.c` route through
   `reg_read32`, `reg_write32`, `reg_rmw32`, `reg_set_bits32`, and
   `reg_clear_bits32` (`REQ-QA-DRV-001` / `REQ-ARCH-DRV-001`).
2. Each peripheral backend resolves instance base pointers through a single
   lookup helper so shadow CMSIS headers under `tests/mocks/regs/` can map
   peripheral registers to host RAM blocks.
3. Under `MDRV_HOST_TEST=1`, `reg.h` delegates to `mdrv_reg_shim_*` to log
   ordered accesses and trigger optional read/write hardware simulation hooks.
4. Under `MDRV_HOST_TEST=1`, `nvic.h` and `cache.h` delegate to the recording
   hooks in `mdrv_host_hooks.h/.c` (linked directly into `mdrv_reg_shim`),
   capturing per-operation counters, last NVIC/cache call metadata, cache address
   ranges, and ordered call sequences (`mdrv_host_hooks_reset()` between cases).
5. Host port test targets that consume `rcc_periph.h` or `src/port/<family>/*.c`
   should be registered with `mdrv_add_port_test(target_name family ...)` in
   `tests/CMakeLists.txt` so `MDRV_FAMILY_<FAM>=1` and `MDRV_HOST_TEST=1` are
   applied uniformly.
