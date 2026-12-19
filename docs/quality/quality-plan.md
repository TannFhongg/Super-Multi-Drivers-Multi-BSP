# Quality Plan (`mdrv`)

Owned by Agent 3 (Quality). Implements `00_SHARED_CONTEXT.md` §7–8 and `03_AGENT_QUALITY.md`.

## 1. Quality Objectives

Quality tooling, static analysis, test infrastructure, and CI gates are first-class
deliverables alongside bare-metal peripheral drivers:

- **Zero-warning baseline**: Every C11 target (`arm-none-eabi-gcc`, host GCC, host Clang)
  and C++17 compatibility target compiles cleanly under `-Werror` via `cmake/warnings.cmake`
  (`mdrv_warnings`).
- **Evidence-based gating**: Every green claim is tied to an exact commit SHA, exact commands,
  and real tool output/artifacts. Skipped checks or missing hardware are never reported as pass.
- **Zero gate relaxation**: `-w`, global `-Wno-*`, `continue-on-error: true`, `|| true`,
  and untracked `NOLINT` suppressions are strictly forbidden.
- **Strict ownership**: A3 enforces gates and owns test infrastructure, mocks, models, tools,
  and CI; A1 owns public API/core/BSP/root CMake; A2 owns drivers, `src/port/**`, examples,
  hardware docs, and `tests/unit/drivers/**`.

## 2. Quality Gates (G0–G6)

| Gate | Scope | Pass Criteria | Enforced From |
|---|---|---|---|
| **G0 Format & Hygiene** | `.clang-format`, `.editorconfig`, EOF/whitespace, `check_suppressions.py`, Conventional Commits PR title, `ruff`/`mypy` | 0 formatting diffs; 0 untracked suppressions; Python lint/typecheck clean | P0 |
| **G1 Compiler Matrix** | 3 boards (`bluepill`, `blackpill`, `h743`) × `{Debug, Release}` + host `{GCC, Clang}` (`-Werror`, strict C11/C++17 flags) | 0 warnings; `.elf/.bin/.hex/.map/.su` generated; BlackPill CAN disabled clearly; `check_symbols.py` clean | P0 (skeleton), P1+ full |
| **G2 Static Analysis** | `clang-tidy` (`WarningsAsErrors: '*'`), `cppcheck`, GCC `-fanalyzer`, `check_layers.py`, `check_forbidden.py`, `check_analyzed_files.py` | 0 new findings; 0 layer/forbidden violations; 100% `src/`+`boards/` files covered in compile DB | P0 (rules + tooling), P1+ code |
| **G3 Structure, Types & ABI** | `check_complexity.py`, `check_headers.py` (standalone C11 + C++17), `check_negative_compile.py`, `_Static_assert`, `size_report.py` | CCN <= 10, fn <= 60 LOC, file <= 600 LOC, params <= 5, nesting <= 3; headers self-contained; negative tests fail as expected | P0 (headers/negative), P1+ |
| **G4 Tests & Coverage** | CTest unit/port/static suites, ASan+UBSan (`-fno-sanitize-recover=all`), `gcovr` floor + ratchet, fuzz smoke, mutation (P4) | 100% deterministic pass; sanitizer clean; portable coverage >= phase floor and drop <= 0.2% | P0 (harness), P1+ floors |
| **G5 Docs & Examples** | `check_docs_links.py`, Doxygen (`WARN_AS_ERROR=YES`), examples build across supported boards | 0 broken links; 0 Doxygen warnings; examples build cleanly | P0 (links), P1+ full |
| **G6 Release** | Tag `v*.*.*` full gate rerun, `version.h` + `CHANGELOG.md` tag parity, packaged board artifacts + `SHA256SUMS` + size report | Full gate green on tag; no unverified HIL claims | P4 |

## 3. Phase Roadmap

- **P0 Foundation**: Pin toolchain (`ci/toolchain-versions.env`), CMake modules
  (`warnings/sanitizers/coverage`), lint/format configs, Python gate suite + unit tests,
  zero-dependency CTest harness (`tests/support/`), register shim + queue prototypes,
  CI/nightly/release workflow definitions, and quality documentation.
- **P1 Vertical Slice**: Per-peripheral fake ports and RAM register shims for DMA and UART,
  RM-derived UART model + golden baud vectors, ASan/UBSan and `gcovr` ≥ 75% portable line gate.
- **P2 SPI & I2C**: Bus/protocol models for SPI and I2C (including clock stretching, repeated
  start, error injection), golden timing vectors, coverage ≥ 85% portable line.
- **P3 CAN**: bxCAN & FDCAN Message RAM models, filter golden vectors, BlackPill CAN negative
  compile active, coverage ≥ 90% portable line and ≥ 80% branch (100% timing math branches).
- **P4 Hardening**: Deep `-fanalyzer`/scan-build, long fuzzing, mutation ≥ 70% (or logged
  checklist), size/stack budgets enforced via ADR, HIL scripts (`tests/hil/`) and release pipeline.
