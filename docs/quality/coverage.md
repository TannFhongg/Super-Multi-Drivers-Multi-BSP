# Code Coverage Policy & Ratchet (`mdrv`)

Owned by Agent 3 (Quality). Implements `03_AGENT_QUALITY.md` §5.4.

## 1. Measurement Tooling

- CMake target `mdrv_coverage` (`cmake/coverage.cmake`) compiles host tests with `--coverage -O0 -g`
  and links `--coverage` (forbidden on cross-compiled ARM builds).
- `gcovr` collects line and branch coverage (`--branches`):
  ```bash
  gcovr --root . build/host-test-coverage \
    --exclude 'tests/.*' --exclude 'third_party/.*' --exclude 'examples/.*' \
    --branches \
    --json-summary-pretty --json-summary reports/coverage/summary.json \
    --xml-pretty --xml reports/coverage/coverage.xml \
    --html-details reports/coverage/index.html \
    --print-summary
  ```
- For Clang host builds, pass `--gcov-executable "llvm-cov gcov"`.
- **Windows local collector (when `gcovr` is absent)**: use GCC `gcov 16.1.0` JSON format v2
  via `tools/collect_gcov.py` (stdlib only, deduplicates inline header lines/branches across
  multiple `.gcno` units and emits per-function branch counts for timing-math gating):
  ```bash
  python tools/collect_gcov.py --build-dir build/host-test-coverage \
    --output build/host-test-coverage/coverage-summary.json \
    --markdown build/host-test-coverage/coverage-summary.md
  python tools/coverage_check.py \
    --summary build/host-test-coverage/coverage-summary.json --phase P1
  ```

## 2. Scope & Phase Floors

- **Mandatory portable scope**: `src/core/**` and `src/<periph>/**` (`i2c`, `spi`, `uart`, `dma`, `can`).
- **Separate port tracking**: `src/port/**` is measured via host register shims and reported
  separately (target ≥ 70% line by P4); port coverage is never used to inflate portable percentages.
- **Excluded**: `tests/**`, `third_party/**`, `examples/**`, and generated files. Production code
  exclusions require an Accepted ADR.

| Phase | Portable Line Floor | Portable Branch Floor | Timing / Bitrate Math Branch Floor |
|---|---:|---:|---:|
| P0 | 0% (skeleton) | 0% | N/A |
| P1 | >= 75.0% | tracked | 100.0% |
| P2 | >= 85.0% | tracked | 100.0% |
| P3 | >= 90.0% | >= 80.0% | 100.0% |
| P4 | >= 90.0% | >= 80.0% | 100.0% |

## 3. Baseline Ratchet (`ci/coverage-baseline.json`)

- Enforced by `python tools/coverage_check.py --summary reports/coverage/function-summary.json`:
  - Requires verifiable, non-empty function-level branch evidence from `tools/collect_gcov.py`
    (rejects files-only summaries such as `gcovr --json-summary` in P1+, including missing,
    malformed, zero-branch, or non-matching timing/timeout/UART-math entries, using exact counts).
  - Fails if portable coverage drops below the active phase floor.
  - Fails if overall portable line/branch coverage or any module's line coverage drops by more
    than `0.2` percentage points (`ratchet_max_drop_pct`) below `ci/coverage-baseline.json`.
- Update the baseline intentionally on feature/test improvements via:
  ```bash
  python tools/update_coverage_baseline.py --summary reports/coverage/function-summary.json --phase P1 --commit <sha>
  ```

## 4. P1 Interim Port Measurement Note (2026-12-19)

- With A3 support commits `88e2374`/`4f5c733`, real F1/F4/H7 backends are compiled and
  exercised against the shadow CMSIS bank (`test_port_backend_{f1,f4,h7}`), so `src/port/**`
  coverage reflects real backend code (interim `86.97%` line / `87.69%` branch in the combined
  scratch overlay). Portable coverage remains `95.50%` line / `80.69%` branch with core module
  `94.17%` / `100.00%` and baud math `18/18` branches.
- The P1 baseline at `6316113` covers core, DMA and UART. The combined portable
  result is 95.99% of lines (1292/1346) and 83.64% of branches (644/770).
  The core module keeps its previous 94.17% line and 100% branch baseline.
  The P1 line floor remains 75%. The baud calculation covered all 18 branches.
