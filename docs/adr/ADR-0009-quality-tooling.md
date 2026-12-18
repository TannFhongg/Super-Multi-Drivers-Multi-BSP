# ADR-0009 — Host test framework, structural thresholds and analysis scope

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0

## Context

A3 proposed (REQ-QA-ARCH-001 §2.3) the test framework, suppression policy and
analysis scope for P0.

## Decision

1. Host C test framework: zero-dependency C11 harness (`tests/support/mdrv_test.{h,c}`)
   + CTest, no vendored Unity. Deterministic fake tick, critical-section nesting
   tracker, callback recorder; host overrides for `mdrv_crit_*`/`mdrv_tick_now_ms`.
2. Suppressions must follow `NOLINT(check): reason — ADR/ISSUE-id`; file-level
   disables and global `-Wno-*` are forbidden. Structural thresholds: CCN ≤ 10,
   function ≤ 60 LOC, file ≤ 600 LOC, parameters ≤ 5, nesting ≤ 3.
   Initial `-Wstack-usage=512` / `-Wframe-larger-than=512` (calibrated after P1).
3. Static analysis (clang-tidy, cppcheck, GCC `-fanalyzer`) covers `include/`,
   `src/`, `boards/`; portable coverage scope `src/core/**` + `src/<periph>/**`
   (P1 ≥ 75 %, P2 ≥ 85 %, P3+ ≥ 90 % line / ≥ 80 % branch); `src/port/**`
   tracked separately via host shim.
4. Toolchain pins live in `ci/toolchain-versions.env`; container digest pending
   publish (QDEC-005); mutation tool choice deferred to P4 (QDEC-006).
5. `.clang-tidy` exclusions documented by A3 in `docs/quality/static-analysis.md`
   (QDEC-003).

## Consequences

Quality gates are reproducible and owned by A3; A1 consumes `mdrv_warnings`,
`mdrv_sanitizers`, `mdrv_coverage` and `docs/quality/Doxyfile`.
