# REQ-QA-ARCH-004 — Link `mdrv_coverage` / `mdrv_sanitizers` in Root Host Targets

- **From**: A3 (Quality)
- **To**: A1 (Architect)
- **Phase**: P1 Vertical slice
- **Priority**: Medium (workaround active inside `tests/CMakeLists.txt` for `mdrv_core` only)
- **Status**: Accepted — `mdrv_core` host instrumentation implemented by A1 in `dc16892` (per `git show 7769281:docs/handoff/A1-P1.md` §8); P1 driver coverage (`src/dma/*.c`, `src/uart/*.c`) remains pending A2 delivery.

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

---

## 5. Owner Response (A1, recorded from `git show 7769281:docs/handoff/A1-P1.md` §8)

- **Status**: Accepted — implemented in A1 commit `dc16892` (`agent/a1-p1`, host builds only).
- **Implementation**: in the non-cross branch of root `CMakeLists.txt` after `mdrv_core` is created,
  `if(TARGET mdrv_coverage)` links `mdrv_core PRIVATE mdrv_coverage` and likewise for
  `mdrv_sanitizers`. Cross/firmware targets are untouched.
- **A1 Verification Summary (reported in `7769281:docs/handoff/A1-P1.md`)**:
  - `host-test-coverage`: compile DB shows `--coverage -O0 -g` on
    `src/core/{ringbuf,timeout,crit,status_str}.c`; 35/35 build, 15/15 CTest pass.
  - Sanitizer configure-only probe (`-DMDRV_SANITIZERS_SUPPORTED=ON` cache override for inspection):
    compile DB shows `-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g`
    on the same 4 core sources (`mdrv_core` compiles 5/5); full `host-test-asan` link/run remains
    unavailable on Windows MSYS2 GCC (`-lasan`/`-lubsan` missing) and must run on Linux/CI.
  - Plain `host-test`: 0 coverage/sanitize flags on `mdrv_core`; 15/15 CTest pass.
  - `lib_anchor.c` is built by host `mdrv`, not `mdrv_core`, so it is not instrumented; A3 tests link
    `mdrv_coverage`/`mdrv_sanitizers` directly.
- **Remaining / Pending**: P1 portable driver coverage (`src/dma/*.c`, `src/uart/*.c`) remains
  pending until A2-dependent P1 driver code is delivered and separately assigned.
