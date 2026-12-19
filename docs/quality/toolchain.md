# Toolchain Pinning & Container Policy (`mdrv`)

Owned by Agent 3 (Quality). Single source of truth: [`ci/toolchain-versions.env`](../../ci/toolchain-versions.env).

## 1. Pinned Toolchain Versions

| Tool | Pinned Container / Reference Version | Local Minimum Floor | Rationale |
|---|---|---|---|
| `arm-none-eabi-gcc` | `15.2.rel1` (`15.2.1`) | `>= 12` | Matches Arm GNU Toolchain 15.2.Rel1 validated locally and supports C11, `-Wstack-usage`, and Cortex-M3/M4F/M7 hard-float targets. |
| `cmake` | `3.31.6` (SHA-256 verified) | `>= 3.25.0` | Required for `CMakePresets.json` v4+, Ninja compile DB export, and `CheckCCompilerFlag`/`CheckCXXCompilerFlag`. |
| `ninja` | `1.12.1` | `>= 1.11.0` | Fast deterministic builds and `compile_commands.json` generation. |
| Host `gcc` / `g++` | `13.x` (container) | `>= 11` | Host C11/C++17 unit tests, `-fanalyzer`, and `gcovr` coverage. |
| LLVM (`clang`, `clang-tidy`, `clang-format`) | Major `19` | Major `19` (container) | Unified LLVM major ensures `clang`, `clang-tidy`, and `clang-format` share diagnostics and formatting AST rules. |
| `cppcheck` | Ubuntu 24.04 pinned (`>= 2.13.0`) | `>= 2.13.0` | Complements `clang-tidy` with cross-function dataflow checks. |
| `python` | `3.12` (container) | `>= 3.11.0` | Required for stdlib `tomllib`, modern typing, and `tools/*.py`. |
| Python QA tools (`ci/requirements-tools.txt`) | `pytest==9.0.3`, `ruff==0.16.9`, `mypy==2.3.1`, `lizard==1.17.13`, `gcovr==8.3`, `pre-commit==4.2.0` | Exact pin | Reproducible lint, strict typing, complexity, coverage, and self-tests. |
| `doxygen` | Ubuntu 24.04 pinned (`>= 1.9.8`) | `>= 1.9.8` | Enforces `WARN_AS_ERROR=YES` on public headers via `docs/quality/Doxyfile`. |
| `openocd` / `pyocd` | `>= 0.12.0` / `0.36.0` | `>= 0.12.0` | Reserved for P4 manual/self-hosted HIL execution. |

## 2. Drift Checking

Run locally or in CI:

```bash
python tools/check_tool_versions.py --mode local
python tools/check_tool_versions.py --mode container
```

- `--mode local`: verifies required local compilers/Python QA tools (`python`, `cmake`, `ninja`,
  `arm-none-eabi-gcc`, `gcc`, `pytest`, `ruff`, `mypy`) meet pinned minimums/versions and marks
  container-only analysis binaries (`clang-tidy`, `cppcheck`, `lizard`, `gcovr`, `doxygen`) as
  `MISSING_OPTIONAL` when absent on a developer workstation.
- `--mode container`: strictly enforces every tool version in `ci/toolchain-versions.env`.

## 3. Container Image & P0 Override Note

- [`ci/docker/Dockerfile`](../../ci/docker/Dockerfile) builds a non-root (`mdrv`) Ubuntu 24.04
  image pinned by base image digest (`ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391`)
  and verifies downloaded CMake and Arm GNU Toolchain archives by SHA-256 checksum.
- **P0 Status**: Per coordinator override (`msg_67cd76329a8b`), Docker image building, registry
  pushing, and remote CI container pulls are **skipped in P0** (`CI_IMAGE_DIGEST=PENDING_PUBLISH`).
  Once published to GHCR, record the immutable `@sha256:...` digest in `ci/toolchain-versions.env`
  and switch `.github/workflows/ci.yml` jobs to that `container:` digest.
