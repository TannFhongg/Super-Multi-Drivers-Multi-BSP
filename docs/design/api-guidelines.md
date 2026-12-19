# Public API guidelines — `mdrv` v0.1

These rules govern every public header in `include/mdrv/`. They are the
authoritative elaboration of `01_AGENT_ARCHITECT.md` §2 and are checked by
`docs/design/api-review-checklist.md` on every public-header change.

## The 11 principles

### 1. Easy to use correctly, hard to use incorrectly
- One instance-id enum per peripheral (`mdrv_uart_id_t`, `mdrv_spi_id_t`, ...);
  never a raw number for an instance or direction.
- Enums for modes/formats/directions; `bool` only for true flags.
- `const` on every pointer that is read (`const mdrv_uart_config_t *cfg`,
  `const uint8_t *buf`, `const mdrv_i2c_device_t *dev`).
- `MDRV_NODISCARD` on every function returning `mdrv_status_t`.
- Status-returning functions return `MDRV_ERR_ARG` for NULL handles.

### 2. Absolute consistency across the five peripherals
Every peripheral offers the same shape:
`init / deinit / transfer(blocking) / transfer_async / abort / is_busy / callback`.
Parameter order is always `(handle, [device], buf, len, timeout_ms)`.
- UART: `mdrv_uart_init/deinit/write/read/write_async/read_async/abort/is_busy`.
- SPI: `mdrv_spi_bus_init/deinit`, `mdrv_spi_transfer/transfer_async/abort/is_busy`.
- I2C: `mdrv_i2c_bus_init/deinit`, `mdrv_i2c_write/read/write_read/write_async/read_async/abort/is_busy`.
- DMA: `mdrv_dma_init/deinit/start/wait/abort/is_busy`.
- CAN: `mdrv_can_init/deinit/send/receive/recover/get_error_state` (no abort).

### 3. Caller-owned memory
No `malloc`. Handles are public structs `{ mdrv_priv_word_t priv[N]; }` sized so
the port state fits (`_Static_assert` in the port; ADR-0001). Handles are
single-owner and not reentrant; they are never copied while live.

### 4. Config separated from the handle
Configuration is a `const` struct with designated-initialiser support and a
`MDRV_<P>_CONFIG_DEFAULT` macro (SPI/I2C: `MDRV_SPI_BUS_CONFIG_DEFAULT`,
`MDRV_I2C_BUS_CONFIG_DEFAULT`). `init` copies the config; the config pointer
need not outlive `init`. DMA handles are bound by `mdrv_dma_t *` in config.

### 5. One error model
All functions that can fail return `mdrv_status_t`. Validate arguments at the
API boundary before state or hardware. Error precedence:
`ARG → STATE → BUSY → UNSUPPORTED → TIMEOUT → HW error → ABORTED` (ADR-0003).
`MDRV_ASSERT` is a configurable hook, off by default; there are no hidden
asserts or `assert()`/stdio in the library.

### 6. Transfer mode is data
`MDRV_XFER_POLL | IRQ | DMA` is selected in the config, not by separate
functions. A DMA engine requires `tx_dma`/`rx_dma` handles in the config;
missing them is `MDRV_ERR_ARG`. Starting an async transfer on a POLL-mode
handle returns `MDRV_ERR_UNSUPPORTED`.

### 7. Callbacks run in ISR context — and are documented
Every callback typedef and config field says "ISR context". Each public
function carries a `@note ISR-safe / task-safe / not ISR-safe / not reentrant`
label. `abort`/`deinit` emit `ABORTED` synchronously from the caller with
interrupts masked (documented exception). Blocking calls never invoke the
user callback. Starting a new transfer from inside a callback is unsupported.

### 8. Buffer ownership
Async buffers are borrowed from the caller and must stay valid until the
terminal callback. DMA buffers must satisfy `mdrv_dma_buf_check` (32-byte
alignment and DMA-reachable memory on H743; ADR-0004). Violations return
`MDRV_ERR_ARG` before the transfer starts. Blocking calls never leave a
transfer behind: on timeout/error the hardware is stopped and the buffer is not
touched after return (`MDRV_TIMEOUT_NONBLOCKING` is a single check). Stop
exception: if the bounded hardware stop times out (EN stuck), the call returns
`MDRV_ERR_TIMEOUT` with the direction still active and the buffer still
borrowed. A later bounded retry that observes EN=0 clears flags, releases the
buffer for reuse (only at EN=0) and emits `ABORTED` exactly once for the
accepted active async transfer: an **abort retry** then keeps the handle
initialised and its owner claim/clock held for reuse, while a **deinit retry**
releases the claim, gates the clock if last owner, and clears the handle.
Neither path emits `ABORTED` before EN=0 is observed, and none is emitted for
blocking calls, failed init/start rollback, zero-length transfers or idle
abort. A failed init (including stuck-EN timeout during init) rolls back only
the new slot it claimed. Rejected starts (`ARG/STATE/BUSY/UNSUPPORTED`) never
disturb an in-flight transfer.

### 9. Capability-driven
Features not present on the family/part return `MDRV_ERR_UNSUPPORTED` at
runtime; instances that do not exist fail to compile (`mdrv/caps.h` generated
per family, ADR-0007). Nothing is silently ignored or emulated under a
different name (e.g. a DMA request in POLL mode).

### 10. SemVer and deprecation
`mdrv/version.h` defines `MDRV_VERSION_{MAJOR,MINOR,PATCH}`, `_STRING`, `_NUM`.
`CHANGELOG.md` follows Keep a Changelog. `MDRV_DEPRECATED("use X")` marks
deprecated symbols, which remain for at least one minor release.

### 11. Bus + device split for SPI and I2C
Bus config (mode, speed, engine, DMA, callback) is separate from the device
descriptor (CS hook, per-device clock, address, timeout override). Changing
device does not re-init the bus (ADR-0005).

## Mandatory semantic rules (ADR-0003)

| Situation | Rule |
|---|---|
| `timeout_ms == 0` | One non-blocking check; `TIMEOUT` if not complete; hardware stopped on return |
| `timeout_ms == MDRV_TIMEOUT_FOREVER` | Explicit opt-in; never in ISR |
| Zero-length transfer | `MDRV_OK`, no hardware access, no callback (blocking and async, DMA too) |
| Async start while busy | `MDRV_ERR_BUSY` |
| Blocking call while async active | `MDRV_ERR_BUSY` |
| `abort` when idle | `MDRV_OK`, no callback |
| `abort` success | Transfer stopped, `ABORTED` once; handle stays initialised, owner claim/clock held for reuse |
| `abort`/`deinit` stop timeout | `MDRV_ERR_TIMEOUT`, no `ABORTED` yet, claim/clock/buffer retained, handle busy; later retry that observes EN=0 emits ABORTED exactly once (see next rows) |
| abort retry after timeout | EN=0 observed: ABORTED once; handle stays initialised, owner claim/clock held |
| deinit retry after timeout | EN=0 observed: ABORTED once (if active async user transfer), then slot released, clock gated if last owner, handle cleared |
| `deinit` while async active | Hardware quiesced (EN=0 observed), `ABORTED` once, then owner slot released and handle cleared |
| Failed `init` (incl. stuck EN at init) | Rolls back only the new slot claimed by this init; handle not initialised; no callback |
| Callbacks (exactly once) | One terminal event per accepted active async transfer/direction; none for blocking calls, zero-length, rejected starts, failed init/start rollback, idle abort |
| Stuck DMA stop (EN not 0) | `MDRV_ERR_TIMEOUT`; never reported idle, never re-programmed, claim/clock/buffer retained |
| Start rejected (ARG/STATE/BUSY/UNSUPPORTED) | In-flight transfer untouched |
| `init` on initialised handle | `MDRV_ERR_STATE` |
| Callback | ISR context, exactly one terminal event `COMPLETE/ERROR/ABORTED`, no START |
| `cb == NULL` | Allowed; events dropped |
| State after error | Handle idle and reusable; hardware safe (CS released, STOP sent) |
| Unsupported feature | `MDRV_ERR_UNSUPPORTED` |
| Infeasible clock/baud | `MDRV_ERR_ARG` before enabling hardware |
| DMA buffer invalid | `MDRV_ERR_ARG` before starting DMA |
