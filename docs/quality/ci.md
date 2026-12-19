# CI/CD Workflows, Branch Protection & Local Parity (`mdrv`)

Owned by Agent 3 (Quality). Implements `03_AGENT_QUALITY.md` §6.

## 1. Workflows (`.github/workflows/`)

- **`ci.yml`** (triggers: `pull_request`, `push` to `main`/`master`, `workflow_dispatch`):
  - `format-and-hygiene` (G0): `clang-format --dry-run --Werror`, `check_suppressions.py`,
    EOF/trailing-whitespace verification (excluding `third_party/**`), PR title Conventional Commits validation.
  - `python-tools` (G0/G4): `ruff`, `mypy --strict`, `shellcheck ci/run_ci.sh`, `pytest tests/unit/tools`.
  - `build-boards` (G1): `bluepill/blackpill/h743` × `{debug, release}`, verifies BlackPill CAN off
    status log, runs `check_symbols.py` + `size_report.py`, uploads `.elf/.bin/.hex/.map/.su`.
  - `host-tests` (G1/G4): host `gcc` + `clang` Debug, ASan+UBSan (`-fno-sanitize-recover=all`),
    and coverage (`gcovr` + `coverage_check.py`).
  - `static-analysis` (G2/G3): `check_layers.py`, `check_forbidden.py`, `check_suppressions.py`,
    `check_complexity.py --backend lizard`, configures `bluepill-debug`/`blackpill-debug`/`h743-debug`
    + `host-test`, runs `static_negative_compile` and `static_public_headers_{f1,f4,h7}`,
    `check_analyzed_files.py` across host + all three cross debug compile DBs,
    `run_clang_tidy.py --warnings-as-errors` (Clang host DB), `cppcheck`, GCC `-fanalyzer`.
  - `size-and-stack` (G3): publishes combined size/stack markdown summary.
  - `docs` (G5): `check_docs_links.py` and Doxygen (`WARN_AS_ERROR=YES`).
  - `ci-required`: depends on all seven jobs (`if: always()`) and fails unless **every** upstream
    job has `result == 'success'` (skipped or cancelled jobs are treated as failures).
- **`nightly.yml`**: scheduled deep analysis and tool version drift skeleton (expanded in P2–P4).
- **`release.yml`**: tag `v*.*.*` verification (`version.h` + `CHANGELOG.md`) skeleton (full release
  packaging completed in P4).

## 2. Security & Pinning Rules

- Every external GitHub Action is pinned to a full 40-character commit SHA.
- Workflow permissions default to `contents: read`; no `pull_request_target` with PR code checkout.
- Every job specifies `timeout-minutes`; PR concurrency cancels superseded runs.
- Zero `continue-on-error: true` and zero `|| true` gate suppressions.

## 3. Branch Protection Setup (Repository Owner Action)

A3 does not modify GitHub repository settings directly. Recommended branch protection on `main`/`master`:
1. Require a pull request before merging (at least 1 approval + CODEOWNERS review).
2. Require status checks to pass before merging -> select **`CI Required Gate`** (`ci-required`) ONLY.
3. Require branches to be up to date before merging.
4. Restrict direct pushes and disallow bypassing status checks without documented follow-up issue.

## 4. Local Parity Runner

Run the local quality gate parity script (also wrapped by `ci/run_ci.sh`):

```bash
python tools/quality_gate.py --list
python tools/quality_gate.py --preset p0-tooling --fast
python tools/quality_gate.py --preset host-test --fast
python tools/quality_gate.py --preset host-test
python tools/quality_gate.py --preset static-analysis
python tools/quality_gate.py --preset ci
python tools/check_analyzed_files.py --ci-presets
```

Note: `--preset host-test`, `--preset static-analysis`, and `--preset ci` always run CMake
configure/build/CTest and exit non-zero if `CMakeLists.txt` / `CMakePresets.json` / `include/mdrv/`
are absent. On Windows, if default `cc` is not GCC/Clang, set `CC`/`CXX` before invoking presets.

**P0 Note**: Per coordinator directive (`msg_67cd76329a8b`), remote GitHub Actions CI and
Docker-based validation are not executed in P0; P0 validation focuses on local C11/C++17
compilation, CTest execution, and Python tooling tests.
