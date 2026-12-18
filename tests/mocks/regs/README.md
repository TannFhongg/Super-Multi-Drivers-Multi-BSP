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
