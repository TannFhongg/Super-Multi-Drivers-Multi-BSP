# Quality Metrics Log (`mdrv`)

Owned by Agent 3 (Quality). Updated at the end of each phase using verified tool outputs only.

## Phase P0 Baseline (2026-12-18)

- **Python Tooling (`tests/unit/tools`)**: 24/24 pytest cases passed; `ruff` 0 errors; `mypy --strict` 0 errors across 24 source files.
- **Host CTest Harness (`tests/CMakeLists.txt` standalone, GCC/G++ 16.1.0)**:
  - Default C11/C++17 build (`-Werror`): 3/3 tests passed (`test_support_selftest_c11`, `test_support_selftest_cpp17`, `static_negative_compile`), 0 compiler warnings across 32 probed C flags and 22 probed C++17 flags.
  - Coverage-instrumented build (`-DMDRV_ENABLE_COVERAGE=ON`): 3/3 tests passed, 0 compiler warnings.
- **GCC `-fanalyzer` (`-fanalyzer -Werror`)**: 0 findings across `tests/support/*.c`, `tests/mocks/regs/*.c`, and `tests/mocks/port/*.c`.
- **ARM Cross Probe (`arm-none-eabi-gcc` 15.2.1 + `mdrv_warnings`)**: 0 warnings (`-Werror`), `check_symbols.py` passed (`0` forbidden symbols), `size_report.py` parsed `.su` stack frames cleanly.
- **Suppression Count (`tools/check_suppressions.py`)**: 0 suppressions, 0 policy violations.
- **Layer / Forbidden / Complexity / Docs Links**: 0 violations (`quality_gate.py --preset p0-tooling`).
- **Skipped / Unverified Locally**: Docker CI build/pull (skipped per `msg_67cd76329a8b`), `clang`, `clang-tidy`, `clang-format`, `cppcheck`, `lizard`, `gcovr`, `doxygen`, host ASan/UBSan, and 3-board full skeleton builds (awaiting A1/A2 integration).
- **Portable Code Coverage**: N/A in P0 (`src/` not yet merged into `agent/a3-p0`; baseline initialized at 0.0%).
- **Hardware Status**: `UNTESTED-HW` (no physical hardware execution in P0).
