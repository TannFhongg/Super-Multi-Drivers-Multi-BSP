# ADR-0002 — Build-time binding to family/IP backends (no vtable)

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0

## Context

The same public API must run on F1/F4 (IP v1: USART/I2C/SPI v1, DMA F1/F4) and
H7 (IP v2, DMAMUX). The library must have zero runtime dispatch overhead in
production, while host tests must be able to link fake ports without registers.

## Decision

- CMake selects the backend sources by `MDRV_FAMILY` ∈ {f1, f4, h7} and the
  IP-version macros in the generated `mdrv/caps.h` (`MDRV_IP_*_V1/V2`). The
  portable driver calls the port functions directly (`mdrv_<p>_port_*`); there
  is no function-pointer table in production.
- Backend files live in `src/port/<family>/` (`uart_v1.c`/`uart_v2.c`, ...);
  shared register helpers live in `src/port/common/`.
- Host unit tests link a fake port implementing the same `*_port.h` symbols.
- No `#ifdef BOARD_*` in `src/`; branching is only on family/IP/caps macros.

## Consequences

- One public API, per-family backends, zero vtable cost.
- Each board build compiles only its family's port files; cross-family symbols
  are rejected by `tools/check_symbols.py`.
- Adding a family = new `src/port/<fam>/` + `cmake/boards.cmake` entry + caps
  table entry (documented in P4 porting guide).

## Alternatives considered

- Runtime vtable per peripheral: rejected (indirection, no compile-time caps).
- One driver per chip copy-pasted: rejected (divergence, violates IP-version rule).
