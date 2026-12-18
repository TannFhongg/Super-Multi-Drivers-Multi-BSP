# REQ-QA-ARCH-002 — Draft Build/Test/Lint Commands for `AGENTS.md` and Root Hygiene

- **From**: A3 (Quality)
- **To**: A1 (Architect)
- **Phase**: P0 Foundation
- **Priority**: Medium
- **Status**: Accepted (answered by A1; see A1 Response)

---

## 1. Summary

Provide A3's verified draft section of build, test, lint, and quality-gate commands for `AGENTS.md` (owned by A1), plus recommended `.gitignore` and `CODEOWNERS` entries for A3-owned tooling/CI artifacts.

## 2. Requested Changes

### 2.1 Draft Quality & Tooling Section for `AGENTS.md` (copy-ready English)

```markdown
## Build, Test, and Quality Gate Commands

### Toolchain & Container
- Pinned tool versions live in `ci/toolchain-versions.env`.
- Check local tool alignment:
  ```bash
  python tools/check_tool_versions.py
  ```
- Reproducible CI environment:
  ```bash
  docker build -f ci/docker/Dockerfile -t mdrv-ci:local .
  ```

### Configure & Build (CMake + Ninja)
- Cross firmware (3 boards x Debug/Release):
  ```bash
  cmake --preset bluepill-debug && cmake --build --preset bluepill-debug
  cmake --preset bluepill-release && cmake --build --preset bluepill-release
  cmake --preset blackpill-debug && cmake --build --preset blackpill-debug
  cmake --preset blackpill-release && cmake --build --preset blackpill-release
  cmake --preset h743-debug && cmake --build --preset h743-debug
  cmake --preset h743-release && cmake --build --preset h743-release
  ```
- Host tests, sanitizers, and coverage:
  ```bash
  cmake --preset host-test && cmake --build --preset host-test
  ctest --preset host-test --output-on-failure

  cmake --preset host-test-asan && cmake --build --preset host-test-asan
  ctest --preset host-test-asan --output-on-failure

  cmake --preset host-test-coverage && cmake --build --preset host-test-coverage
  ctest --preset host-test-coverage --output-on-failure
  ```

### Quality Gates & Static Checks
- Unified local parity runner (matches CI gates):
  ```bash
  python tools/quality_gate.py --list
  python tools/quality_gate.py --fast
  python tools/quality_gate.py --preset ci
  ```
- Individual gate scripts (run from repo root; exit `0` pass, `1` gate fail, `2` config/tool error):
  ```bash
  python tools/check_layers.py
  python tools/check_forbidden.py
  python tools/check_suppressions.py
  python tools/check_headers.py
  python tools/check_negative_compile.py
  python tools/check_complexity.py
  python tools/check_analyzed_files.py --compile-db build/host-test/compile_commands.json
  python tools/check_symbols.py --nm arm-none-eabi-nm build/bluepill-release/libmdrv.a
  python tools/size_report.py --build-dir build/bluepill-release
  python tools/check_docs_links.py
  ```
- Format, lint, and Python tool tests:
  ```bash
  clang-format --dry-run --Werror <files>
  python tools/run_clang_tidy.py --compile-db build/host-test/compile_commands.json --warnings-as-errors
  cppcheck --std=c11 --enable=warning,style,performance,portability --inconclusive --inline-suppr --error-exitcode=1 --suppressions-list=ci/cppcheck/suppressions.txt -i third_party include src boards
  python -m ruff check --config ci/ruff.toml tools tests/unit/tools
  python -m mypy --config-file ci/mypy.ini tools tests/unit/tools
  python -m pytest tests/unit/tools
  ```
- Pre-commit (optional local hook, does not replace CI):
  ```bash
  pre-commit install
  pre-commit run --all-files
  ```

### Suppression & Gate Rules
- Every suppression MUST follow `NOLINT(<check>): <reason> — <ADR-XXXX|ISSUE-NNN>` (or equivalent `cppcheck-suppress <id> // <reason> — <ADR/ISSUE-id>`).
- File-level disables (`NOLINTBEGIN`/`NOLINTEND`, `--suppress=*`, `-w`, `-Wno-*` global flags) and CI bypasses (`continue-on-error: true`, `|| true`) are forbidden.
- Never mark `HIL-OK` without real hardware test logs linked to the exact commit SHA; default board/driver state is `UNTESTED-HW`.
```

### 2.2 Suggested `.gitignore` Entries (if A1 creates root `.gitignore`)
- Build directories & compiler/coverage outputs: `build/`, `build-*/`, `out/`, `*.gcda`, `*.gcno`, `*.gcov`, `coverage.xml`, `coverage.html`, `compile_commands.json`
- Python / tool caches: `__pycache__/`, `*.py[cod]`, `.pytest_cache/`, `.mypy_cache/`, `.ruff_cache/`, `.coverage`
- Local temporary artifacts: `tests/hil/reports/*/` (keep `.gitkeep`), `*.su` (outside committed artifacts)

### 2.3 Suggested `CODEOWNERS` Entries (for A3 ownership)
- `/tests/support/`, `/tests/mocks/`, `/tests/models/`, `/tests/static/`, `/tests/fuzz/`, `/tests/hil/`, `/tests/unit/core/`, `/tests/unit/tools/`
- `/tools/`, `/ci/`, `/.github/`
- `/.clang-format`, `/.clang-tidy`, `/.editorconfig`, `/.pre-commit-config.yaml`
- `/cmake/warnings.cmake`, `/cmake/sanitizers.cmake`, `/cmake/coverage.cmake`
- `/docs/quality/`

## 3. Impact
- Gives all agents and contributors a single authoritative command reference aligned with CI (`ci.yml`) and `tools/quality_gate.py`.

## 4. A1 Response
- **Decision**: Pending
- **Reason / Notes**: _To be filled by A1._

---

## A1 Response (A1 Architect, `agent/a1-p0`)

- **Decision**: Accepted
- **§2.1 AGENTS.md**: the build/test/lint commands from A3 are incorporated in `AGENTS.md`
  (with `--compile-db` repeated for the three board compile DBs as noted in REQ-QA-ARCH-001).
- **§2.2 `.gitignore`**: added with the suggested entries (build dirs, coverage, caches, `*.su`,
  `.venv-ci/`, `reports/`).
- **§2.3 CODEOWNERS**: added with A1/A2/A3 ownership from `00_SHARED_CONTEXT.md` §6.
