# Quality Metrics Log (`mdrv`)

Owned by Agent 3 (Quality). Updated at the end of each phase using verified tool outputs only.

## Phase P0 Baseline (2026-12-18)

- **Python Tooling (`tests/unit/tools`)**: 34/34 pytest cases passed (including negative-compile regression suite for `#error broken_config_for_board`, both error orders, warning-only rejection, unexpected success, missing/stale family paths, and `quality_gate.py --preset host-test --fast` stale-cache / zero-test guards); `ruff` 0 errors; `mypy --strict` 0 errors across 24 source files.
- **Host CTest Harness (`tests/CMakeLists.txt` standalone, GCC/G++ 16.1.0)**:
  - Default C11/C++17 build (`-Werror`): 3/3 tests passed (`test_support_selftest_c11`, `test_support_selftest_cpp17`, `static_negative_compile` in `--pre-skeleton` mode passing 3 active C11 negative cases + paired positive controls and skipping 2 header-dependent cases), 0 compiler warnings across 32 probed C flags and 22 probed C++17 flags.
  - Coverage-instrumented build (`-DMDRV_ENABLE_COVERAGE=ON`): 3/3 tests passed, 0 compiler warnings.
  - Strict `python tools/check_negative_compile.py` (without `--pre-skeleton`): fails (`rc=1`) when `mdrv/caps.h`, `mdrv/can.h`, `mdrv/uart.h` are absent.
- **Synthetic Integrated Host Validation (temporary repo outside workspace)**:
  - `quality_gate.py --preset host-test --fast`: `rc=0` with 4/4 CTest tests passing (`test_support_selftest_c11`, `test_support_selftest_cpp17`, `static_negative_compile` 5/5 with CMake-selected GCC/G++ + generated `f1`/`f4`/`h7` `caps.h`, `static_public_headers` 8/8 C11+C++17).
  - Injecting `#error broken_config_for_board` into F4 `mdrv/can.h` only: `quality_gate.py --preset host-test --fast` exited `1` (`static_negative_compile` failed rejecting the unrelated F4 error).
- **GCC `-fanalyzer` (`gcc -std=c11 -fanalyzer -Werror -c ... -o <tmp>.o`)**: 0 findings across `tests/support/mdrv_test.c`, `tests/support/test_support_selftest.c`, `tests/mocks/regs/mdrv_reg_shim.c`, and `tests/mocks/port/fake_port_common.c` (real object outputs generated).
- **ARM Cross Probe (`arm-none-eabi-gcc` 15.2.1 + `mdrv_warnings`)**: 0 warnings (`-Werror`), `check_symbols.py` passed (`0` forbidden symbols), `size_report.py` parsed `.su` stack frames cleanly.
- **Suppression Count (`tools/check_suppressions.py`)**: 0 suppressions, 0 policy violations.
- **Layer / Forbidden / Complexity / Docs Links**: 0 violations (`quality_gate.py --preset p0-tooling`).
- **Skipped / Unverified Locally**: Docker CI build/pull and remote CI (skipped per `msg_67cd76329a8b`), `clang`, `clang-tidy`, `clang-format`, `cppcheck`, `lizard`, `gcovr`, `doxygen`, host ASan/UBSan, and integrated A1/A2 3-board skeleton builds (awaiting A1/A2 integration).
- **Portable Code Coverage**: N/A in P0 (`src/` not yet merged into `agent/a3-p0`; baseline initialized at 0.0%).
- **Hardware Status**: `UNTESTED-HW` (no physical hardware execution in P0).
