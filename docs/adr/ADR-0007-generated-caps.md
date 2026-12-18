# ADR-0007 — Per-family generated `mdrv/caps.h`, no generic header

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0

## Context

`mdrv/caps.h` declares only the instance enumerators that exist on the selected
family (using `MDRV_UART8` on F1 must fail to compile). A single committed
`include/mdrv/caps.h` with `#if` fallbacks hides mistakes and conflicts with
A3's requirement that header checks run independently per family
(REQ-QA-ARCH-003).

## Decision

- `include/mdrv/caps.h` is **not committed**. CMake generates one header per
  family from `cmake/caps.h.in`:
  `${CMAKE_BINARY_DIR}/generated/<f1|f4|h7>/include/mdrv/caps.h`.
- Cross builds include only their own family directory. Host builds generate
  all three and `tests/CMakeLists.txt` receives `MDRV_CAPS_{F1,F4,H7}_INCLUDE_DIR`.
- `MDRV_HAS_*` macros are always defined to 0/1; `MDRV_CAN_MAX_FILTERS` and
  `*_MAX_INSTANCES` are counts (not highest ids).
- CAN: `MDRV_HAS_CAN=0` on F4 and no `MDRV_CAN1` enumerator; `can.h` still
  compiles standalone.

## Consequences

- Negative compile tests are real (undeclared identifier on the wrong family).
- Tooling that parses a single header must pass `-I generated/<fam>/include`
  and `-DMDRV_FAMILY_<FAM>=1` (A3 `check_headers.py`/`check_negative_compile.py`).
