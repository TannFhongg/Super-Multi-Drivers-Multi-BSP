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
   background transfer behind; on TIMEOUT/error the hardware is stopped, flags
   cleared, the handle returns to idle and the caller buffer is never accessed
   after return. Blocking calls never invoke the user callback. Stop-timeout
   exception: if a bounded hardware stop (e.g. DMA EN awaited bounded by
   `timeout_ms`/internal bound) times out, the call returns `MDRV_ERR_TIMEOUT`
   and must NOT report the handle idle or release the buffer; the direction
   stays active/stuck, the caller keeps the buffer valid until a later
   `abort`/`deinit` observes the hardware stopped (EN=0) and delivers
   `ABORTED` exactly once.
5. **Zero-length transfer:** returns `MDRV_OK` without touching hardware; no
   callback for async zero-length; SPI does not assert CS.
6. **Async transfers:** buffer is borrowed until the terminal callback; exactly
   one terminal event per accepted active async transfer (per active direction
   for UART): `COMPLETE | ERROR | ABORTED` (no START event), and none for
   blocking operations, zero-length transfers, rejected starts, failed
   init/start rollback, or idle abort; callback runs in ISR context. Starting
   a new transfer from inside a callback is not supported.
7. **`abort`:** stops hardware immediately, clears flags, emits `ABORTED`
   synchronously from the calling task context with interrupts masked (the one
   documented exception to ISR context); idle abort returns `MDRV_OK` with no
   callback; `deinit` during an active async transfer aborts and emits
   `ABORTED` once before returning. A successful `abort` stops the transfer
   but keeps the handle initialised and the resource claim (owner slot and
   shared controller clock) held for reuse; only a successful `deinit`
   releases the claim (and clears the handle), while a **failed-init rollback**
   clears only the new slot set by the failed `init` call (no callback, handle
   not initialised). If a hardware stop times out (stuck EN), `abort`/`deinit`
   returns `MDRV_ERR_TIMEOUT` without emitting `ABORTED`: the claim and clock
   are retained, the buffer stays borrowed, and a later bounded retry that
   observes EN=0 clears flags, releases the buffer for reuse (only at EN=0)
   and emits `ABORTED` exactly once for the accepted active async transfer.
   An **abort retry** then keeps the handle initialised and the slot/clock
   held; a **deinit retry** then releases the slot (gating the clock if last
   owner) and clears the handle. Never signal safe buffer reuse before EN
   actually clears.
8. **`init` on an initialised handle** returns `MDRV_ERR_STATE`; `init` does not
   auto-deinit. Config structs are copied; pointers in config need not outlive init.
9. **Callback `cb == NULL`:** allowed; events are dropped, status is still
   returned by blocking calls and visible through state/error queries.
10. **State after error:** after any terminal event or blocking error the handle
    is idle again and can be reused without `init`; the peripheral is left in a
    safe state (CS released, STOP issued where applicable). Rejection errors
    (ARG/STATE/BUSY/UNSUPPORTED) leave an in-flight transfer untouched. A
    channel stuck at stop (EN not clearing within the bounded wait) is not
    idle: the handle stays claimed/busy until a later bounded retry observes
    EN=0.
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
