# REQ-QA-ARCH-004 — Link `mdrv_coverage` / `mdrv_sanitizers` in Root Host Targets

- **From**: A3 (Quality)
- **To**: A1 (Architect)
- **Phase**: P1 Vertical slice
- **Priority**: Medium (workaround active inside `tests/CMakeLists.txt` for `mdrv_core` only)
- **Status**: Open

---

## 1. Summary

In root `CMakeLists.txt` (verified at `0d870fb` and A1 P1 commit `f448621`), `mdrv_core` links
only `mdrv_warnings` and does not link `mdrv_coverage` or `mdrv_sanitizers` in host mode.
Without linking those host-only `INTERFACE` targets directly, `cmake --preset host-test-coverage`
would miss `.gcno`/`.gcda` coverage data for `src/core/*.c` (and future host-compiled portable
driver targets in `src/<periph>/*.c`), and `host-test-asan` would leave `src/core/*.c`
uninstrumented.

## 2. Requested Change (in A1-owned `CMakeLists.txt`)

When `NOT MDRV_CROSS_BUILD` (host test/analysis builds):
1. Link `mdrv_coverage` and `mdrv_sanitizers` (as `PRIVATE`, guarded by `if(TARGET ...)`) into
   `mdrv_core`.
2. Ensure any host-compiled portable driver library added in P1+ (`dma`, `uart`) links
   `mdrv_coverage` and `mdrv_sanitizers` under the same `NOT MDRV_CROSS_BUILD` guard.
3. Keep `mdrv_coverage` and `mdrv_sanitizers` strictly excluded from cross-compiled firmware
   targets (both modules enforce `FATAL_ERROR` if `CMAKE_CROSSCOMPILING` is true).

## 3. Temporary A3 Mitigation

Until root `CMakeLists.txt` links `mdrv_core` directly, `tests/CMakeLists.txt` attaches
`mdrv_sanitizers` and `mdrv_coverage` to `mdrv_core` via `target_link_libraries` in CMake 3.25+.
Duplicate `INTERFACE` target links are deduplicated by CMake, so adding them in `CMakeLists.txt`
will remain clean and conflict-free.

## 4. Environment Note (No Gate Weakening)

- Windows MSYS2 UCRT64 GCC 16.1.0 does not ship `libasan` or `libubsan`, so
  `cmake --preset host-test-asan` fails cleanly at configure time (`MDRV_SANITIZERS_SUPPORTED`).
  Full ASan+UBSan execution requires a Linux/container toolchain with sanitizer runtimes.
- `C:/msys64/ucrt64/bin/gcov.exe` 16.1.0 (JSON format v2) is available locally; A3 is adding
  direct `gcov` JSON collection alongside `gcovr` support so local coverage gates measure real
  line and branch data without fabricating metrics.
