# ADR-0003 — Single error model and API semantic contract

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0 (API v0.1 freeze)

## Context

Five peripherals need one predictable error model and identical semantics for
timeouts, zero-length transfers, busy/idle handling, aborts, callbacks and
buffer lifetime. A2 reviewed the first API draft (REQ-DRV-001/REQ-DRV-ARCH-001)
and asked for explicit rules.

## Decision

1. **Status enum** (`include/mdrv/status.h`): `MDRV_OK=0`, `MDRV_ERR_ARG`,
   `STATE`, `BUSY`, `TIMEOUT`, `UNSUPPORTED`, `NACK`, `BUS`, `OVERRUN`,
   `FRAMING`, `PARITY`, `DMA`, `ABORTED`, sentinel `MDRV_ERR_COUNT`. Values are
   stable ABI. `mdrv_status_str()` returns names; unknown → `"MDRV_ERR_UNKNOWN"`.
2. **Error precedence** when several conditions hold:
   `ARG → STATE → BUSY → UNSUPPORTED → TIMEOUT → HW error → ABORTED`.
   Parameters are validated before state and before any register access.
   Infeasible clock/baud is `ARG` (even when the mode is otherwise supported).
3. **`timeout_ms == 0`** (`MDRV_TIMEOUT_NONBLOCKING`) = one non-blocking check:
   start, poll once, stop hardware and return `TIMEOUT` if not complete.
   `MDRV_TIMEOUT_FOREVER` is an explicit caller opt-in only.
4. **Buffer lifetime (blocking calls):** blocking transfers never leave a
   background transfer; on TIMEOUT/error the hardware is stopped, flags cleared,
   the handle returns to idle and the caller buffer is never accessed after
   return. Blocking calls never invoke the user callback.
5. **Zero-length transfer:** returns `MDRV_OK` without touching hardware; no
   callback for async zero-length; SPI does not assert CS.
6. **Async transfers:** buffer is borrowed until the terminal callback; exactly
   one terminal event `COMPLETE | ERROR | ABORTED` (no START event); callback
   runs in ISR context. Starting a new transfer from inside a callback is not
   supported.
7. **`abort`:** stops hardware immediately, clears flags, emits `ABORTED`
   synchronously from the calling task context with interrupts masked (the one
   documented exception to ISR context); idle abort returns `MDRV_OK` with no
   callback; `deinit` during an active async transfer aborts and emits
   `ABORTED` once before returning.
8. **`init` on an initialised handle** returns `MDRV_ERR_STATE`; `init` does not
   auto-deinit. Config structs are copied; pointers in config need not outlive init.
9. **Callback `cb == NULL`:** allowed; events are dropped, status is still
   returned by blocking calls and visible through state/error queries.
10. **State after error:** after any terminal event or blocking error the handle
    is idle again and can be reused without `init`; the peripheral is left in a
    safe state (CS released, STOP issued where applicable).
11. **UART RX errors:** the byte is read (clears the flag) and delivered; the
    call returns the error status for that byte. In IRQ ring mode an error byte
    is dropped from the ring and reported as `MDRV_EVENT_ERROR`.
12. **SPI frame size:** `len` is always bytes; 16-bit frames require even `len`
    (`ARG`); frame sizes other than 8/16 are `UNSUPPORTED` in v0.1.
13. **I2C device timeout:** non-zero `dev->timeout_ms` overrides the call's
    `timeout_ms` (even `MDRV_TIMEOUT_FOREVER`). `mdrv_i2c_write_read` with one
    zero length is a plain read/write (no repeated START).
14. **CAN:** bus-off makes `mdrv_can_send` return `MDRV_ERR_BUS` immediately;
    callback emits `COMPLETE` per received frame and `ERROR` for bus state
    notifications; never `ABORTED`; filter count limited by `MDRV_CAN_MAX_FILTERS`.

## Consequences

All 5 peripherals follow the same contract; A2 tests these rules in P1–P3 and
A3 gates them. Changes need a new ADR and `CHANGELOG.md` entry.

## Alternatives considered

- Background completion after blocking timeout: rejected (caller buffer would
  dangle; surprising state).
- `timeout_ms == 0` = infinite: rejected (unsafe default; explicit FOREVER exists).
