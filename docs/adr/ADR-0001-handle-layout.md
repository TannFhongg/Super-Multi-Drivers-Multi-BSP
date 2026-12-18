# ADR-0001 — Caller-owned opaque handle layout

- **Status:** Accepted
- **Date:** 2026-12-18
- **Deciders:** A1 Architect (with A2 driver review, REQ-DRV-ARCH-001)
- **Phase:** P0

## Context

The library must not use `malloc` and must keep state in caller-provided storage
(`static mdrv_uart_t u;`). The public headers cannot expose port state or CMSIS
types. Port backends (A2) need enough room for their state and must detect at
compile time when the public storage is too small.

## Decision

Each peripheral handle is a public struct of fixed-size opaque storage:

```c
typedef struct mdrv_uart { mdrv_priv_word_t priv[48]; } mdrv_uart_t;
```

- `mdrv_priv_word_t` is `uint32_t`; the size is identical on all targets (ARM
  32-bit and host).
- Sizes: DMA 24 words (96 B), SPI bus 40 (160 B), UART 48 (192 B), I2C bus 48
  (192 B), CAN 56 (224 B). P0 sizes are initial; changing a handle size is an
  ABI change and must be recorded in `CHANGELOG.md` and an ADR amendment.
- The portable driver keeps its state machine in the handle; the register
  backend asserts `_Static_assert(sizeof(port_state_t) <= sizeof(handle.priv))`
  and aliases the storage through a private internal type (not in public headers).
- Handles are initialised only by `mdrv_<p>_init`; `deinit` clears the handle
  (`memset`) and is idempotent.
- A handle is single-owner and not reentrant; callers must not copy a live
  handle.

## Consequences

- Zero dynamic allocation; deterministic RAM use; handles can be `static` or on
  the caller's stack (stack use is the caller's choice and visible in the map).
- Public ABI depends on handle sizes; the host ABI test (`tests/static/abi/`)
  guards against accidental changes.
- Drivers need a private `port_state_t` layout and a compile-time size check.

## Alternatives considered

- Function-pointer vtable inside the handle: rejected (adds indirection and
  breaks build-time binding, ADR-0002).
- Exposing port structs in public headers: rejected (leaks CMSIS and family
  details).
