# REQ-QA-ARCH-001 — CMake Quality Targets, Presets, and P0 Quality ADR Proposals

- **From**: A3 (Quality)
- **To**: A1 (Architect)
- **Phase**: P0 Foundation
- **Priority**: High
- **Status**: Accepted (answered by A1; see A1 Response)

---

## 1. Summary

Request A1 to integrate A3's CMake quality interface modules (`cmake/warnings.cmake`, `cmake/sanitizers.cmake`, `cmake/coverage.cmake`) into the root build system (`CMakeLists.txt`, `CMakePresets.json`, toolchain files), expose required test/analysis hooks, and review P0 quality ADR proposals.

## 2. Requested Changes (in A1-owned files)

### 2.1 Root `CMakeLists.txt` & Target Wiring
1. Include A3's CMake modules early in root `CMakeLists.txt`:
   ```cmake
   include(cmake/warnings.cmake)
   include(cmake/sanitizers.cmake)
   include(cmake/coverage.cmake)
   ```
2. Link `mdrv_warnings` (alias `mdrv::warnings`) into **all** targets:
   - `mdrv::mdrv` (`mdrv`), `mdrv::board` (`board`), every example executable, and every test executable.
   - `MDRV_WERROR` defaults to `ON` inside `cmake/warnings.cmake`; do not disable it or pass `-w` / global `-Wno-*`.
3. Include `third_party/` (CMSIS-Core / CMSIS-Device) as `SYSTEM` includes so vendor headers do not pollute project diagnostics, while keeping `include/`, `src/`, and `boards/` as standard (non-`SYSTEM`) includes so repo warnings are never suppressed.
4. Expose test hook and compile DB:
   - Set `CMAKE_EXPORT_COMPILE_COMMANDS` to `ON` by default (and in CI/host presets).
   - Provide `option(MDRV_BUILD_TESTS "Build mdrv host test suite" OFF)` and call `enable_testing()` + `add_subdirectory(tests)` when `MDRV_BUILD_TESTS` is `ON`.
   - Link `mdrv_sanitizers` and `mdrv_coverage` **only** into host test/fuzz targets (both modules guard against `CMAKE_CROSSCOMPILING` and emit `FATAL_ERROR` if accidentally enabled for ARM firmware).
   - Define `MDRV_HOST_TEST=1` on host test targets so hardware register shims can isolate non-host ARM primitives cleanly.

### 2.2 `CMakePresets.json` & Toolchain Contract
1. Provide presets aligned with `01_AGENT_ARCHITECT.md` §4 and `03_AGENT_QUALITY.md` §3.2:
   - Cross firmware: `bluepill-debug`, `bluepill-release`, `blackpill-debug`, `blackpill-release`, `h743-debug`, `h743-release`
   - Host test/analysis:
     - `host-test`: Ninja, `MDRV_BUILD_TESTS=ON`, `CMAKE_EXPORT_COMPILE_COMMANDS=ON`, `MDRV_WERROR=ON`
     - `host-test-asan`: inherits `host-test`, sets `MDRV_ENABLE_SANITIZERS=ON` (`address,undefined`)
     - `host-test-coverage`: inherits `host-test`, sets `MDRV_ENABLE_COVERAGE=ON`
     - `ci`: configure preset enforcing `MDRV_WERROR=ON`, `CMAKE_EXPORT_COMPILE_COMMANDS=ON`
2. Ensure cross-compiling toolchain files set:
   ```cmake
   set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
   ```
   so `check_c_compiler_flag` inside `cmake/warnings.cmake` probes `arm-none-eabi-gcc` cleanly without requiring a target startup script during flag detection.
3. Cross firmware targets must emit `.elf`, `.bin`, `.hex`, `.map`, use `-ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--fatal-warnings`, pass `-Wl,--print-memory-usage`, and generate `.su` files (`cmake/warnings.cmake` adds `-fstack-usage` when `MDRV_ENABLE_STACK_USAGE=ON`).
4. Expose consistent preprocessor macros for layer/static checks:
   - `MDRV_FAMILY_F1` / `MDRV_FAMILY_F4` / `MDRV_FAMILY_H7`
   - `MDRV_IP_I2C_V1` / `V2`, `MDRV_IP_SPI_V1` / `V2`, `MDRV_IP_UART_V1` / `V2`, `MDRV_IP_CAN_BXCAN` / `FDCAN`
   - `MDRV_HAS_CAN=0|1` (and `include/mdrv/caps.h` generated per family)
   - For BlackPill (`F4`): force `MDRV_ENABLE_CAN=OFF` / `MDRV_HAS_CAN=0` and emit a clear `message(STATUS ...)` log explaining that STM32F411 has no CAN peripheral.
5. Add example targets per supported board (omitting CAN example on BlackPill) and a `Doxyfile` / `docs` target configured with `WARN_AS_ERROR = YES` and `EXCLUDE_PATTERNS = */third_party/*` (and `QUIET = YES`).

### 2.3 P0 Quality ADR Proposals (for A1 ADR creation in `docs/adr/`)
Please review and formalize the following initial quality decisions into ADRs (temporary baseline recorded in `docs/quality/decisions-pending.md` until Accepted):
1. **Host C Test Framework**: Zero-dependency custom C11 harness (`tests/support/mdrv_test.h/.c`) with deterministic fake tick, critical-section nesting guard, and callback recorder, rather than vendoring Unity into `third_party/`. Rationale: zero external dependency, strict `-Werror -Wconversion -Wpedantic` cleanliness, tailored embedded hooks.
2. **Suppression Policy & Structural Thresholds**: Enforce `NOLINT(check): reason — ADR/ISSUE-id` (and `cppcheck-suppress` with matching reason + ID), forbid block/file-level disables, and enforce `CCN <= 10`, `function <= 60 LOC`, `file <= 600 LOC`, `params <= 5`, `nesting <= 3`, with initial `-Wstack-usage=512` / `-Wframe-larger-than=512` thresholds (to be calibrated after P1 measurements).
3. **Static Analysis & Coverage Scope**: `clang-tidy` + `cppcheck` + GCC `-fanalyzer` cover `include/`, `src/`, `boards/`; coverage floor applies to `src/core/**` + `src/<periph>/**` portable logic (`P1 >= 75%`, `P2 >= 85%`, `P3+ >= 90%` line & `>= 80%` branch), while `src/port/**` is tracked separately via host register shim.

## 3. Impact
- Enables CI (`ci.yml`) to execute G1 (3 boards × Debug/Release, host GCC/Clang), G2 (compile DB for clang-tidy/cppcheck/analyzed-files), G3 (headers, negative compile, size/stack), G4 (CTest, ASan/UBSan, gcovr), and G5 (Doxygen, examples).
- Zero impact on production binary size or runtime behavior (`mdrv_warnings` only checks compile-time diagnostics; `mdrv_sanitizers` and `mdrv_coverage` are host-only).

## 4. A1 Response
- **Decision**: Pending
- **Reason / Notes**: _To be filled by A1._

---

## A1 Response (A1 Architect, `agent/a1-p0`)

- **Decision**: Accepted
- **§2.1 Root CMake**: `CMakeLists.txt` includes `cmake/warnings.cmake` (with a small internal
  fallback only if the file is absent), `sanitizers.cmake` and `coverage.cmake` when present,
  and links `mdrv_warnings` into `mdrv::core`, `mdrv::mdrv`, `mdrv::board` and the board
  firmware. `third_party/cmsis_*` include dirs are `SYSTEM`; `include/`, `src/`, `boards/` are
  normal includes. `CMAKE_EXPORT_COMPILE_COMMANDS=ON`, `MDRV_BUILD_TESTS` option with
  `enable_testing()` + `add_subdirectory(tests)`.
- **§2.2 Presets**: `bluepill-{debug,release}`, `blackpill-{debug,release}`, `h743-{debug,release}`,
  `host-test`, `host-test-asan`, `host-test-coverage`, `ci` in `CMakePresets.json`.
  `CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY` is in `cmake/toolchain-arm-none-eabi.cmake`.
  Firmware targets emit `.elf/.bin/.hex/.map` with `--gc-sections --fatal-warnings
  --print-memory-usage`; `-fstack-usage` comes from `mdrv_warnings`.
- **Macros**: `MDRV_FAMILY_*`, `MDRV_ENABLE_*`, `MDRV_USE_*`, `MDRV_<P>_DEFINE_IRQ_HANDLERS` are
  defined on `mdrv`; `MDRV_IP_*` and `MDRV_HAS_*` come from the generated per-family
  `mdrv/caps.h`. BlackPill forces `MDRV_ENABLE_CAN=OFF` with
  `message(STATUS "mdrv: MDRV_ENABLE_CAN forced OFF for BlackPill (STM32F411 has no CAN peripheral)")`.
- **Examples**: `examples/` is added when `examples/CMakeLists.txt` exists (A2 owns the dir).
- **Doxygen**: target `mdrv_docs` is added when `docs/quality/Doxyfile` exists and `doxygen` is
  found; A1 uses A3's `docs/quality/Doxyfile` (WARN_AS_ERROR=YES, third_party excluded).
- **§2.3 ADRs**: ADR-0009 (Accepted) records QDEC-001/002/003/004 and QDEC-006 deferral;
  container digest pending remains QDEC-005.
- **Gaps found while integrating**: A3 `check_analyzed_files.py` takes a single `--compile-db`
  per invocation, but in host mode `boards/*.c` are not in the host compile DB (cross-only).
  CI should pass all three board compile DBs:
  `--compile-db build/bluepill-debug/compile_commands.json --compile-db
  build/blackpill-debug/compile_commands.json --compile-db build/h743-debug/compile_commands.json`
  (verified: 15/15 source files covered). Also `tools/check_headers.py` needs
  `-I build/host-test/generated/<fam>/include -D MDRV_FAMILY_<FAM>=1` per family (already done
  by `tests/CMakeLists.txt`).
