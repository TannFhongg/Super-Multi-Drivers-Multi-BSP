# Pending Quality Decisions (`mdrv`)

Owned by Agent 3 (Quality). Records provisional P0 assumptions until formalized via A1 ADRs
(proposed in [`REQ-QA-ARCH-001`](../requests/REQ-QA-ARCH-001.md)).

| ID | Topic | Provisional Decision (P0) | Owner / Tracking | Target Phase |
|---|---|---|---|---|
| QDEC-001 | Host C Test Framework | Custom zero-dependency C11 harness (`tests/support/mdrv_test.h/.c`) + CTest instead of vendoring Unity | Proposed to A1 via `REQ-QA-ARCH-001` | P0 |
| QDEC-002 | Initial Stack/Frame Warning Thresholds | `-Wstack-usage=512` and `-Wframe-larger-than=512` in `cmake/warnings.cmake`; ISR budget target `256` B in `ci/quality-thresholds.json` | Calibrate after P1 `.su` measurements | P1/P4 |
| QDEC-003 | `clang-tidy` Exclusions | Disable `-misc-include-cleaner`, `-bugprone-easily-swappable-parameters`, and `-clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling` with documented rationale in `docs/quality/static-analysis.md` | Proposed to A1 via `REQ-QA-ARCH-001` | P0 |
| QDEC-004 | Coverage Scope & Port Target | Portable floors apply strictly to `src/core/**` + `src/<periph>/**`; `src/port/**` measured separately (target >= 70% line by P4) | Proposed to A1 via `REQ-QA-ARCH-001` | P0/P1 |
| QDEC-005 | Container Registry Digest | `CI_IMAGE_DIGEST=PENDING_PUBLISH` in `ci/toolchain-versions.env`; P0 Docker validation skipped per coordinator override (`msg_67cd76329a8b`) | Repo maintainer / CI setup | Post-P0 |
| QDEC-006 | Mutation Testing Tool | Defer `Mull` vs logged manual mutation checklist decision until P4 Clang LLVM bitcode setup | A3 + A1 ADR | P4 |
