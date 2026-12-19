# Quality Metrics Log (`mdrv`)

Owned by Agent 3 (Quality). Updated at the end of each phase using verified tool outputs only.

## Phase P0 Baseline, Core & Integrated `ff960ed` Audit (2026-12-19)

- **Python Tooling (`tests/unit/tools`)**: 48/48 pytest cases passed (adding multi-DB/inherited-preset `check_analyzed_files.py --ci-presets`, `run_clang_tidy.py` repeatable `--compile-db` deduplication, `check_symbols.py --build-dir`, `size_report.py` `h743vit6` alias, and `quality_gate.py --preset static-analysis|ci|p0-tooling`); `ruff` 0 errors; `mypy --strict` 0 errors across 24 source files.
- **Host CTest Harness (`tests/CMakeLists.txt` standalone on `agent/a3-p0`, GCC/G++ 16.1.0)**:
  - Default C11/C++17 build (`-Werror`): 5/5 tests passed (`test_support_selftest_c11`, `test_support_selftest_cpp17`, `test_host_hooks_c11`, `test_host_hooks_cpp17`, `static_negative_compile` in `--pre-skeleton` mode).
- **Integrated `ff960ed` Overlay Verification (`git archive ff960ed` + `agent/a3-p0` overlay, strict C11/C++17 `-Werror`)**:
  - `quality_gate.py --preset static-analysis`: 16/16 steps passed (`rc=0`), configuring `host-test`, `bluepill-debug`, `blackpill-debug`, `h743-debug`, running static CTest header/negative checks, and validating `check_analyzed_files.py` (`15 source files covered` across `src/` and `boards/`).
  - `check_analyzed_files.py` negative proof on `ff960ed`: host DB alone fails (`rc=1`, flagging 9 `boards/*/*.c` + `src/core/libc_min.c`); `--ci-presets` passes (`rc=0`, 15 sources covered).
  - `quality_gate.py --preset p0-tooling` (with generated caps): 13/13 steps passed (`negative-compile` with `--family-include`, `headers-f1`, `headers-f4`, `headers-h7`).
  - `ctest --preset host-test`: 15/15 passed (`test_support_selftest_{c11,cpp17}`, `test_host_hooks_{c11,cpp17}`, `test_port_common_reg_{c11,cpp17}`, `static_negative_compile`, `static_public_headers_{f1,f4,h7}`, `test_core_{ringbuf,timeout,crit_tick,status_str}_c11`, `test_core_cpp17`).
  - `cmake -S . -B build/fanalyzer -DMDRV_BUILD_TESTS=ON -DMDRV_WERROR=ON -DCMAKE_C_FLAGS="-fanalyzer -Werror"`: 35/35 targets compiled cleanly with 0 analyzer findings.
  - `quality_gate.py --preset ci`: 37/37 steps passed (`rc=0`), covering all 6 ARM board builds (`{bluepill,blackpill,h743}-{debug,release}`), `check_symbols.py`, `size_report.py`, and multi-DB `check_analyzed_files.py`.
  - `.github/workflows/ci.yml` non-`third_party` hygiene check: 0 issues across all 201 non-vendor tracked files in `ff960ed` (excluding `third_party/**` eliminates 2,501 vendor CMSIS false positives).
- **Complexity / Layers / Forbidden / Docs Links / Suppressions on `ff960ed`**: `check_layers` 0 violations; `check_forbidden` 0 violations; `check_complexity` 113 functions analyzed, 0 violations; `check_docs_links` 0 broken links; `check_suppressions` 1 tracked suppression (`ci/cppcheck/suppressions.txt`), 0 violations.
- **Skipped / Unverified Locally**: Docker CI build/pull and remote CI (skipped per directive), `clang`, `clang-tidy`, `clang-format`, `cppcheck`, `lizard`, `gcovr`, `doxygen`, host ASan/UBSan.
- **Portable Code Coverage**: N/A in P0 (`gcovr` not installed locally; baseline initialized at 0.0%).
- **Hardware Status**: `UNTESTED-HW` (no physical hardware execution in P0).

## Phase P0 Follow-Up: Compiler Version Probe Fix (2026-12-19)

- **`tools/check_tool_versions.py`**: Updated `gcc` and `arm-none-eabi-gcc` probes from `--version` to `-dumpfullversion -dumpversion`, preserving all thresholds in `ci/toolchain-versions.env`.
- **Focused Verification**:
  - `tools/check_tool_versions.py --mode local --json`: `rc=0` with `C:/msys64/ucrt64/bin` first on `PATH` (`gcc` = `16.1.0`, `arm-none-eabi-gcc` = `15.2.1`) and default `PATH` (`gcc` = `11.5.0`, `arm-none-eabi-gcc` = `15.2.1`).
  - `ruff` (`ci/ruff.toml`): `0` errors; `mypy --strict` (`ci/mypy.ini`): `24` files clean.
  - `pytest -p no:cacheprovider tests/unit/tools/test_symbols_size_coverage_versions.py -v`: `8/8` passed.
