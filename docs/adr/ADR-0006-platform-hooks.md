# ADR-0006 — RTOS-agnostic platform hooks (critical section, tick)

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0

## Context

`src/core` must not touch CMSIS or RTOS APIs. It needs short interrupt masking
(for ring buffer and state transitions) and a millisecond tick (for timeouts).
Host tests must replace both deterministically.

## Decision

- `core/crit.h`: `mdrv_crit_key_t mdrv_crit_lock(void)` /
  `mdrv_crit_unlock(mdrv_crit_key_t key)` — short interrupt-mask critical
  sections; never hold across hardware waits.
- `core/timeout.h`: `uint32_t mdrv_tick_now_ms(void)` and inline wrap-safe
  deadline helpers (`mdrv_timeout_start/expired/remaining`).
- The library ships weak no-op defaults in `src/core/crit.c` and
  `src/core/timeout.c` so host builds and unit tests link without a platform.
- Boards provide strong definitions: F1/F4/H7 use `__get_PRIMASK`/`__set_PRIMASK`
  and a SysTick-driven counter. Host tests use `tests/support/mdrv_test.c`
  (deterministic fake tick, nesting tracker).
- An RTOS port overrides the same four symbols with its own critical section
  and tick.

## Consequences

Portable core is testable on host and portable to any Cortex-M board or RTOS.
The weak defaults are never used on firmware because `boards/<board>/board.c`
defines strong symbols (linker resolves to them).
