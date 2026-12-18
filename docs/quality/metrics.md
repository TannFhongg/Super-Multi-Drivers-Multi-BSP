# Quality Metrics Log (`mdrv`)

Owned by Agent 3 (Quality). Updated at the end of each phase using verified tool outputs only.

## Phase P0 Baseline (2026-12-18)

- **Python Tooling (`tests/unit/tools`)**: 43/43 pytest cases passed (covering per-family independent `check_headers` failure on `f1`/`f4`/`h7`, C++-only `caps.h` breakage, standalone generated `caps.h` double-include guard checks, generic `caps.h` shadowing rejection, missing family configure failure, real CMake/CTest `static_public_headers_{f1,f4,h7}` end-to-end regression, negative-compile multi-error rejection, and `quality_gate.py --preset host-test --fast`); `ruff` 0 errors; `mypy --strict` 0 errors across 24 source files.
- **Host CTest Harness (`tests/CMakeLists.txt` standalone, GCC/G++ 16.1.0)**:
  - Default C11/C++17 build (`-Werror`): 3/3 tests passed (`test_support_selftest_c11`, `test_support_selftest_cpp17`, `static_negative_compile` in `--pre-skeleton` mode), 0 compiler warnings across 32 probed C flags and 22 probed C++17 flags.
  - Coverage-instrumented build (`-DMDRV_ENABLE_COVERAGE=ON`): 3/3 tests passed, 0 compiler warnings.
  - Strict `python tools/check_negative_compile.py` (without `--pre-skeleton`): fails (`rc=1`) when `mdrv/caps.h`, `mdrv/can.h`, `mdrv/uart.h` are absent.
- **GCC `-fanalyzer` (`gcc -std=c11 -fanalyzer -Werror -c ... -o <tmp>.o`)**: 0 findings across `tests/support/mdrv_test.c`, `tests/support/test_support_selftest.c`, `tests/mocks/regs/mdrv_reg_shim.c`, and `tests/mocks/port/fake_port_common.c` (real object outputs generated).
- **ARM Cross Probe (`arm-none-eabi-gcc` 15.2.1 + `mdrv_warnings`)**: 0 warnings (`-Werror`), `check_symbols.py` passed (`0` forbidden symbols), `size_report.py` parsed `.su` stack frames cleanly.
- **Suppression Count (`tools/check_suppressions.py`)**: 0 suppressions, 0 policy violations.
- **Layer / Forbidden / Complexity / Docs Links**: 0 violations (`quality_gate.py --preset p0-tooling`).
- **Skipped / Unverified Locally**: Docker CI build/pull and remote CI (skipped per `msg_67cd76329a8b`), `clang`, `clang-tidy`, `clang-format`, `cppcheck`, `lizard`, `gcovr`, `doxygen`, host ASan/UBSan, and integrated A1/A2 3-board skeleton builds (awaiting A1/A2 integration).
- **Portable Code Coverage**: N/A in P0 (`src/` not yet merged into `agent/a3-p0`; baseline initialized at 0.0%).
- **Hardware Status**: `UNTESTED-HW` (no physical hardware execution in P0).
