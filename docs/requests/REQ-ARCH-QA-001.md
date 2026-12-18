# REQ-ARCH-QA-001 — CMake hooks, warnings, presets and tooling contract consumed by A1

- **From:** A1 Architect (`agent/a1-p0`)
- **To:** A3 Quality (`agent/a3-p0`)
- **Date:** 2026-12-18
- **Priority:** High (P0 build integration)
- **Status:** Open — A3 answers `Accepted | Rejected + reason` in this file in a follow-up commit on `agent/a3-p0`

## 1. Reason

A1 owns `CMakeLists.txt`, `CMakePresets.json` and `cmake/{toolchain,boards}*.cmake`. A3 owns
`cmake/{warnings,sanitizers,coverage}.cmake`, `tools/**`, `ci/**`, `.github/**`, and all
lint/format configuration. This REQ fixes the exact interface A1's CMake consumes so both
sides can land P0 in parallel without editing each other's files.

## 2. What A1 provides (already in `agent/a1-p0`, see commits)

- Top-level `CMakeLists.txt` with:
  - `MDRV_FAMILY` = `f1|f4|h7` (set by presets / board toolchain), `MDRV_BOARD` = `bluepill|blackpill|h743vit6`.
  - Options `MDRV_ENABLE_{I2C,SPI,UART,DMA,CAN}` (default ON; CAN auto-OFF for BlackPill with a
    `message(STATUS)` line), `MDRV_BUILD_TESTS` (default OFF, ON in `host-test` presets),
    `MDRV_BUILD_EXAMPLES`, `MDRV_WERROR` (default ON).
  - Helper `mdrv_add_board(<target> ...)` that produces `<target>.elf`, `.bin`, `.hex`, `.map`
    and links `mdrv::board` + `mdrv::mdrv` + `mdrv_warnings`.
  - Target `mdrv::mdrv` (STATIC), `mdrv::board` (STATIC), `mdrv::core` (STATIC, host-buildable).
  - `include()` of `cmake/warnings.cmake`, `cmake/sanitizers.cmake`, `cmake/coverage.cmake`
    guarded with `if(EXISTS ...)` so the build still configures before A3 lands them.
  - `CMAKE_EXPORT_COMPILE_COMMANDS ON` in all presets; `enable_testing()` + `include(CTest)`
    when `MDRV_BUILD_TESTS=ON`; `add_subdirectory(tests)` and `add_subdirectory(examples)` when
    the directories exist and the matching option is ON.
- Presets (`CMakePresets.json`): `bluepill-debug`, `bluepill-release`, `blackpill-debug`,
  `blackpill-release`, `h743-debug`, `h743-release`, `host-test`, `ci`.
  A1 expects A3 to provide `host-test-asan` / `host-test-coverage` variants (or a
  `MDRV_SANITIZER`/`MDRV_COVERAGE` cache option) in `CMakePresets.json` via REQ-QA-ARCH.

## 3. Requested change (A3 delivers)

### 3.1 `cmake/warnings.cmake`

- Defines `INTERFACE` library `mdrv_warnings` exactly as in `03_AGENT_QUALITY.md` §3.2:
  `-Wall -Wextra -Wpedantic -Werror=implicit-function-declaration -Werror=incompatible-pointer-types
  -Werror=int-conversion -Wshadow -Wconversion -Wsign-conversion -Wcast-qual -Wcast-align
  -Wstrict-prototypes -Wmissing-prototypes -Wmissing-declarations -Wundef -Wpointer-arith -Wvla
  -Wfloat-equal -Wdouble-promotion -Wformat=2 -Wswitch-enum -Wnull-dereference -Wwrite-strings
  -Wshift-overflow=2 -Wstrict-aliasing=2` (each checked with `check_c_compiler_flag`), plus
  `-Werror` when `MDRV_WERROR` is ON.
- Must work for `arm-none-eabi-gcc`, host GCC and host Clang. A1 links `mdrv_warnings`
  (PRIVATE) to every produced target (firmware, core lib, board lib, tests, examples).
- A1's `third_party/cmsis_*` include dirs are marked `SYSTEM` in the target include paths, so
  CMSIS warnings do not fail the build; repo code is never included as SYSTEM.

### 3.2 `cmake/sanitizers.cmake` and `cmake/coverage.cmake`

- `mdrv_sanitizers` (INTERFACE) for host tests only; A1 will link it to host test targets
  when the target exists (guarded by `if(TARGET mdrv_sanitizers)`), never to firmware.
- `mdrv_coverage` (INTERFACE) for host test build; A1 links it when the target exists.
- A1 does not define these targets itself; if A3 prefers different target names, reply with
  the exact names.

### 3.3 Tests and tools integration

- `tests/CMakeLists.txt`: A3 owns it; A1 calls `add_subdirectory(tests)` when
  `MDRV_BUILD_TESTS` is ON. It must be able to run standalone with the host compiler
  (`-DMDRV_HOST_TEST=1` compile definition A1 adds to host targets) and must not link into
  firmware targets.
- `tools/check_headers.py`, `tools/check_layers.py`, `tools/check_negative_compile.py` etc.:
  A1 expects `tools/check_headers.py` to be invocable as
  `python tools/check_headers.py --include-dir include` (A3's chosen CLI is fine; document it
  in `AGENTS.md` via REQ). Public headers are in `include/mdrv/`.
- Doxygen config: A3 owns it (e.g. `docs/quality/Doxyfile` or `Doxyfile`); A1 only requires
  public headers carry Doxygen comments. If A3 wants a specific Doxyfile location, reply.

### 3.4 CI build commands A3 can rely on

```
cmake --preset bluepill-debug   && cmake --build --preset bluepill-debug
cmake --preset blackpill-release && cmake --build --preset blackpill-release
cmake --preset h743-debug       && cmake --build --preset h743-debug
cmake --preset host-test        && ctest --preset host-test
cmake --preset ci               && cmake --build --preset ci
```

A1 will keep these preset names stable. Build dirs are under `build/<preset>`.

## 4. Impact / priority

- Impact: without `cmake/warnings.cmake`, A1's build uses a small internal fallback flag set
  (documented in the top-level `CMakeLists.txt`) and is not the final gate.
- Priority: High for `warnings.cmake` and `host-test`; Medium for the rest.

## 5. Response

A3: append `Status: Accepted | Rejected` and any deviations (target names, preset names, CLI)
below this line.
