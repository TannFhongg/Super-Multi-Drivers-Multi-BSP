## Description

<!-- Describe what changed and why. Link relevant ADR / ISSUE / REQ IDs. -->

## Change Type

- [ ] `feat` (new feature)
- [ ] `fix` (bug fix)
- [ ] `refactor` (behavior-preserving refactor; separate from feature PRs)
- [ ] `test` (tests / fakes / models)
- [ ] `docs` (documentation / hardware notes / ADR)
- [ ] `ci` / `build` (CMake, tooling, workflows)

## API / ABI Impact

- [ ] No public API/ABI change
- [ ] Public API/ABI changed (Doxygen updated, `api-review-checklist.md` verified, version/CHANGELOG updated)

## Verification Commands & Actual Results

```text
# Paste exact commands run and actual observed results (commit SHA, pass/fail/skipped).
```

## Size & Coverage Diff

- **FLASH / RAM delta (3 boards × Debug/Release)**: _N/A or table_
- **Portable coverage delta (`gcovr`)**: _N/A or before -> after_
- **Suppression delta (`check_suppressions.py`)**: _0 added / ADR-id_

## Hardware Verification Status

- [ ] `UNTESTED-HW` (not yet executed on physical STM32 hardware)
- [ ] `SIM-OK` (verified against host protocol models / register shims)
- [ ] `HIL-OK` (real board log attached for exact commit SHA — never check without log)

## Definition of Done Checklist

- [ ] Builds cleanly with 0 warnings (`-Werror`) on BluePill, BlackPill (CAN disabled), H743VIT6 × {Debug, Release} and host GCC/Clang
- [ ] `tools/check_layers.py`, `tools/check_forbidden.py`, `tools/check_suppressions.py` pass with 0 violations
- [ ] `clang-tidy` (`WarningsAsErrors: '*'`), `cppcheck`, and GCC `-fanalyzer` report 0 new findings
- [ ] Public headers pass standalone C11 and C++17 checks (`tools/check_headers.py`)
- [ ] Host tests pass deterministically and cleanly under ASan+UBSan (`-fno-sanitize-recover=all`)
- [ ] Only files within my agent ownership boundary were modified
