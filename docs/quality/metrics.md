# Quality Metrics Log (`mdrv`)

Owned by Agent 3 (Quality). Updated at the end of each phase using verified tool outputs only.

## Phase P0 Baseline & Core/Host Verification (2026-12-18)

- **Python Tooling (`tests/unit/tools`)**: 45/45 pytest cases passed (including `test_mdrv_add_port_test_family_macros_and_errors`, `test_cmake_probe_skips_when_prerequisite_missing`, per-family `check_headers` failure on `f1`/`f4`/`h7`, C++-only `caps.h` breakage, standalone generated `caps.h` double-include guard checks, generic `caps.h` shadowing rejection, real CMake/CTest `static_public_headers_{f1,f4,h7}` end-to-end regression, negative-compile multi-error rejection, and `quality_gate.py --preset host-test --fast`); `ruff` 0 errors; `mypy --strict` 0 errors across 24 source files.
- **Host CTest Harness (`tests/CMakeLists.txt` standalone on `agent/a3-p0`, GCC/G++ 16.1.0)**:
  - Default C11/C++17 build (`-Werror`): 5/5 tests passed (`test_support_selftest_c11`, `test_support_selftest_cpp17`, `test_host_hooks_c11`, `test_host_hooks_cpp17`, `static_negative_compile` in `--pre-skeleton` mode), 0 compiler warnings across 32 probed C flags and 22 probed C++17 flags.
- **A1 Draft `src/core` & Public Header Verification (`agent/a1-p0` uncommitted draft snapshot)**:
  - Unmodified A1 draft `src/core/*.c` under `mdrv_warnings` (`-Werror`, no relaxed flags): `ringbuf.c`, `timeout.c`, and `crit.c` compiled cleanly (`rc=0`); `status_str.c:21` failed under `-Werror=type-limits` (`(idx >= (uint32_t)MDRV_OK)` on unsigned `uint32_t`, blocking unpatched `mdrv_core_standalone` / `mdrv::core` link).
  - Temporary copy outside git (1-line scratch test fix `idx < (uint32_t)MDRV_ERR_COUNT` in `status_str.c:21`):
    - Standalone `MDRV_CORE_SRC_DIR` + `MDRV_PORT_COMMON_DIR` CMake + CTest (default & `-DMDRV_ENABLE_COVERAGE=ON`): 12/12 passed (`test_core_ringbuf_c11`, `test_core_timeout_c11`, `test_core_crit_tick_c11`, `test_core_status_str_c11`, `test_core_cpp17`, plus support, host-hooks, port-common, `static_negative_compile`).
    - Integrated CMake simulation (synthetic root `CMakeLists.txt` with `mdrv::core`, draft `include/`, `out/generated/{f1,f4,h7}/include`, and exported `agent/a2-p0` `src/port/common/`): 15/15 passed (`static_public_headers_{f1,f4,h7}`, `static_negative_compile`, support, host-hooks, port-common, and core C11/C++17 suites).
- **GCC `-fanalyzer` (`gcc -std=c11 -fanalyzer -Werror -c ... -o <tmp>.o`)**: 0 findings across all 11 workspace C sources (`mdrv_test.c`, `test_support_selftest.c`, `mdrv_reg_shim.c`, `mdrv_host_hooks.c`, `test_host_hooks.c`, `test_port_common_reg.c`, `fake_port_common.c`, `test_core_ringbuf.c`, `test_core_timeout.c`, `test_core_crit_tick.c`, `test_core_status_str.c`).
- **ARM Cross Probe (`arm-none-eabi-gcc` 15.2.1 + `mdrv_warnings`)**: 0 warnings (`-Werror`), `check_symbols.py` passed (`0` forbidden symbols), `size_report.py` parsed `.su` stack frames cleanly.
- **Suppression Count (`tools/check_suppressions.py`)**: 1 tracked suppression (`ci/cppcheck/suppressions.txt`), 0 policy violations.
- **Layer / Forbidden / Complexity / Docs Links**: 0 violations (`quality_gate.py --preset p0-tooling`).
- **Skipped / Unverified Locally**: Docker CI build/pull and remote CI (skipped per `msg_67cd76329a8b`), `clang`, `clang-tidy`, `clang-format`, `cppcheck`, `lizard`, `gcovr`, `doxygen`, host ASan/UBSan, and full integrated repo `CMakePresets.json` `host-test` / 3-board firmware builds (pending A1 commit).
- **Portable Code Coverage**: N/A in P0 (`src/` not yet merged into `agent/a3-p0`; baseline initialized at 0.0%).
- **Hardware Status**: `UNTESTED-HW` (no physical hardware execution in P0).
