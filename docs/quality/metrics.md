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

## Phase P1 Test Infrastructure & Baseline (2026-12-19, base `0d870fb`)

- **Host Test Suite (`build/host-test-coverage` & `build/host-test`, GCC/G++ 16.1.0, `MDRV_WERROR=ON`)**:
  - **27/27 CTest targets passed** (0 warnings, 0 failures): support selftest (C11/C++17), host hooks (C11/C++17), UART model & golden vectors (C11/C++17), `port/common` reg (C11/C++17), F1/F4/H7 shadow CMSIS fakes (C11 + H7 C++17), `static_negative_compile`, `static_public_headers_{f1,f4,h7}`, `static_abi_defaults_{f1,f4,h7}_{c11,cpp17}`, `core` (`ringbuf`, `timeout`, `crit_tick`, `status_str`, C++17).
- **Real Measured Coverage (`gcov 16.1.0` JSON v2 via `tools/collect_gcov.py` + `tools/coverage_check.py --phase P1`)**:
  - **Portable scope (`src/core/**` — P1 floor >= 75.0% line, timing math 100.0% branch)**: **`94.17%` line (97/103), `100.00%` branch (50/50)** -> **PASS** (`ci/coverage-baseline.json` updated via `tools/update_coverage_baseline.py`).
    - `src/core/ringbuf.c`: 83/83 line (100.00%), 46/46 branch (100.00%)
    - `src/core/status_str.c`: 5/5 line (100.00%), 2/2 branch (100.00%)
    - `src/core/timeout.h`: 9/9 line (100.00%), 2/2 branch (100.00%)
    - `src/core/crit.c`: 0/4 line (0.00%, weak default overridden by `tests/support/mdrv_test.c` per ADR-0006; kept in denominator honestly)
    - `src/core/timeout.c`: 0/2 line (0.00%, weak default overridden by `tests/support/mdrv_test.c` per ADR-0006; kept in denominator honestly)
  - **Port scope (`src/port/common/**`, tracked separately)**: **`100.00%` line (90/90), `100.00%` branch (30/30)** (`cache.h` 12/12 line, 12/12 branch; `nvic.h` 18/18 line; `rcc_periph.h` 35/35 line, 8/8 branch; `reg.h` 25/25 line, 10/10 branch).
  - **Driver portable coverage (`src/dma/**`, `src/uart/**`)**: **PENDING** (`agent/a2-p1` has no committed driver sources yet at time of run).
- **Shadow CMSIS Sync Proof (`tests/unit/tools/test_shadow_cmsis_sync.py`)**: F1 (27 offset/size, 105 `*_Pos`, 10 IRQn), F4 (53 offset/size, 114 `*_Pos`, 19 IRQn), H7 (96 offset/size, 122 `*_Pos`, 25 IRQn) verified byte-for-byte against `third_party/`.
- **Golden Vectors (`tests/models/gen_uart_vectors.py --check`)**: 38 UART baud/BRR/prescaler vectors + 9 DMA channel/stream conflict vectors matching RM0008, RM0383, RM0433, and ADR-0013 (`OVER16`, exact 2% cross-multiply check, H7 prescaler search).
- **Unified Local CI Gate (`python tools/quality_gate.py --preset ci`)**: **38/38 steps PASS (`rc=0`)** across `G0`–`G5`, `ruff` (0 errors), `mypy --strict` (29 files clean), `pytest tests/unit/tools` (**59 passed**), 27/27 host CTest, all 6 ARM board builds (`{bluepill,blackpill,h743}-{debug,release}`), 6× `check_symbols`, 6× `size_report`, and 4-DB `check_analyzed_files`.
- **Honest Local Tool Gaps (not run / not weakened)**:
  - `host-test-asan` configure fails cleanly (`rc=1`, `MDRV_SANITIZERS_SUPPORTED - Failed`) because Windows MSYS2 UCRT64 GCC 16.1.0 lacks `libasan`/`libubsan`.
  - `clang`, `clang-tidy`, `clang-format`, `cppcheck`, `doxygen`, `lizard`, `gcovr`, Docker, and remote CI are absent / out of scope locally.
- **Hardware Status**: `UNTESTED-HW` (P0 user-reported success on BluePill, BlackPill, and DevEBox H743; no P1 hardware or HIL logs).

## Phase P1 Interim — Backend QA Infrastructure & Cross-Review (2026-12-19)

- **A3 support commits**: `88e2374` (shadow CMSIS aliases, real DMA/DMAMUX bank layout,
  host-safety bounds), `4f5c733` (`mdrv_add_backend_test` + real backend shadow self-tests).
- **Scratch integration**: base `0d870fb` + A1 `b814f1c` + A2 `64d5e81` + A3 `ed85321` +
  `88e2374` + `4f5c733` (read-only `git archive` overlay; no merge/push).
- **Compilation**: all 15 real backend sources (`src/port/{f1,f4,h7}/{dma_*,dma_map_*,uart_v*,irq_*}.c`)
  compile clean under strict C11 `-Werror` against the shadow CMSIS headers.
- **Host CTest (GCC/G++ 16.1.0, `MDRV_WERROR=ON`)**: **45/45 prior tests passed**; 3 new QA
  backend targets (`test_port_backend_{f1,f4,h7}`) run and expose only A2 defects:
  - F1: 19/21 cases passed (fails `format_8E1`, `format_8O1`).
  - F4: 19/22 passed (fails `dma_fcr_direct_mode`, `format_8E1`, `format_8O1`).
  - H7: 17/22 passed (fails `dma_fcr_direct_mode`, `format_8E1`, `format_8O1`,
    `format_7E1`, `format_7O1`).
- **Coverage (`gcov 16.1.0` JSON v2, `--phase P1`, thresholds unchanged, baseline not
  adjusted)**: `coverage_check.py` **rc=0**:
  - Portable: **95.50% line (997/1044), 80.69% branch (468/580)**; core module unchanged at
    **94.17% line (97/103), 100.00% branch (50/50)**.
  - Baud math: `mdrv_uart_baud_calc` **18/18 branches (100.00%)**; timeout helpers 100% where
    branches exist.
  - Port (separate, now including real backends via shadow): **86.97% line (1148/1320),
    87.69% branch (620/707)**.
- **Known failures still open**: `REQ-QA-DRV-003` (backend/portable defects + A2 test gaps),
  `REQ-QA-ARCH-005` (`dma_mem2mem` UART dependency). Baseline update deferred until fixed code.
- **Not run locally**: ASan/UBSan (MSYS2 lacks runtime), clang/clang-tidy/cppcheck/gcovr,
  Docker, remote CI, hardware (`UNTESTED-HW`).
