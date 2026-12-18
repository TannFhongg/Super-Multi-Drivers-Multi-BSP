# Quality Metrics Log (`mdrv`)

Owned by Agent 3 (Quality). Updated at the end of each phase using verified tool outputs only.

## Phase P0 Baseline & Host Hook Readiness (2026-12-18)

- **Python Tooling (`tests/unit/tools`)**: 44/44 pytest cases passed (including `test_mdrv_add_port_test_family_macros_and_errors` across `f1`/`F4`/`h7` + invalid family/path rejection, per-family `check_headers` failure on `f1`/`f4`/`h7`, C++-only `caps.h` breakage, standalone generated `caps.h` double-include guard checks, generic `caps.h` shadowing rejection, real CMake/CTest `static_public_headers_{f1,f4,h7}` end-to-end regression, negative-compile multi-error rejection, and `quality_gate.py --preset host-test --fast`); `ruff` 0 errors; `mypy --strict` 0 errors across 24 source files.
- **Host CTest Harness (`tests/CMakeLists.txt` standalone, GCC/G++ 16.1.0)**:
  - Default C11/C++17 build (`-Werror`): 5/5 tests passed (`test_support_selftest_c11`, `test_support_selftest_cpp17`, `test_host_hooks_c11`, `test_host_hooks_cpp17`, `static_negative_compile` in `--pre-skeleton` mode), 0 compiler warnings across 32 probed C flags and 22 probed C++17 flags.
- **Exported Peer `src/port/common/*` CTest (`agent/a2-p0` `a6d47c3`, `-DMDRV_PORT_COMMON_DIR=<scratch>`, GCC/G++ 16.1.0)**:
  - Default C11/C++17 build (`-Werror`): 7/7 tests passed (adds `test_port_common_reg_c11` and `test_port_common_reg_cpp17` via `mdrv_add_port_test(..., F1, ...)`, covering `mdrv_host_nvic_*`/`mdrv_host_cache_*` recording & `NULL`/0-len cache no-ops, `reg_read_masked32`/`reg_write_masked32`/`reg_set_bits32`/`reg_clear_bits32`, and `reg_wait_bits32` zero timeout, `tick_fn == NULL`, and `UINT32_MAX` tick rollover), 0 compiler warnings.
  - Coverage-instrumented build (`-DMDRV_ENABLE_COVERAGE=ON`): 7/7 tests passed, 0 compiler warnings.
- **Exported Peer `include/mdrv/*` & Layer Probes (`agent/a1-p0` `e78e3e9` + `agent/a2-p0` `a6d47c3`)**:
  - `check_headers.py` on exported `agent/a1-p0:include/mdrv/` (11 headers): C11 + C++17 passed (`rc=0`) for `F1`, `F4`, and `H7`.
  - `check_negative_compile.py` against exported `agent/a1-p0:include/mdrv/`: 5/5 negative cases passed (`rc=0`).
  - `check_layers.py` & `check_forbidden.py` on combined exported `include/` + `src/port/common/`: 0 violations (`rc=0`).
- **GCC `-fanalyzer` (`gcc -std=c11 -fanalyzer -Werror -c ... -o <tmp>.o`)**: 0 findings across `tests/support/mdrv_test.c`, `tests/support/test_support_selftest.c`, `tests/mocks/regs/mdrv_reg_shim.c`, `tests/mocks/regs/mdrv_host_hooks.c`, `tests/mocks/regs/test_host_hooks.c`, `tests/mocks/regs/test_port_common_reg.c` (against exported `src/port/common`), and `tests/mocks/port/fake_port_common.c`.
- **ARM Cross Probe (`arm-none-eabi-gcc` 15.2.1 + `mdrv_warnings`)**: 0 warnings (`-Werror`), `check_symbols.py` passed (`0` forbidden symbols), `size_report.py` parsed `.su` stack frames cleanly.
- **Suppression Count (`tools/check_suppressions.py`)**: 1 tracked suppression (`ci/cppcheck/suppressions.txt`), 0 policy violations.
- **Layer / Forbidden / Complexity / Docs Links**: 0 violations (`quality_gate.py --preset p0-tooling`).
- **Skipped / Unverified Locally**: Docker CI build/pull and remote CI (skipped per `msg_67cd76329a8b`), `clang`, `clang-tidy`, `clang-format`, `cppcheck`, `lizard`, `gcovr`, `doxygen`, host ASan/UBSan, P0 `src/core/` tests (pending A1 `src/core/` commit), and integrated 3-board skeleton builds (awaiting A1 `CMakeLists.txt` / `CMakePresets.json`).
- **Portable Code Coverage**: N/A in P0 (`src/` not yet merged into `agent/a3-p0`; baseline initialized at 0.0%).
- **Hardware Status**: `UNTESTED-HW` (no physical hardware execution in P0).
