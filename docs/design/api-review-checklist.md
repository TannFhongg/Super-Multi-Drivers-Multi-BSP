# API review checklist — `mdrv` public headers

Run for every change to `include/mdrv/**`. One row per principle per
peripheral; mark PASS / N/A (with reason) / FAIL (blocks freeze).

## A. Per-principle matrix (5 peripherals × 11 principles)

| # | Principle | DMA | UART | SPI | I2C | CAN |
|---|---|---|---|---|---|---|
| 1 | Easy to use correctly (ids, enums, const, NODISCARD) | [ ] | [ ] | [ ] | [ ] | [ ] |
| 2 | Same pattern and parameter order `(handle, dev?, buf, len, timeout_ms)` | [ ] | [ ] | [ ] | [ ] | [ ] |
| 3 | Caller-owned handle `priv[N]`, no malloc, size documented | [ ] | [ ] | [ ] | [ ] | [ ] |
| 4 | `const` config + `MDRV_<P>_CONFIG_DEFAULT`, copied at init | [ ] | [ ] | [ ] | [ ] | [ ] |
| 5 | Returns `mdrv_status_t`, validates args first, documented precedence | [ ] | [ ] | [ ] | [ ] | [ ] |
| 6 | `MDRV_XFER_*` in config; DMA bound by `mdrv_dma_t *` | [ ] | [ ] | [ ] | [ ] | [ ] |
| 7 | Callback ISR-context documented; ISR-safe/task-safe labels | [ ] | [ ] | [ ] | [ ] | [ ] |
| 8 | Buffer ownership + DMA buffer constraints (`MDRV_ERR_ARG`) | [ ] | [ ] | [ ] | [ ] | [ ] |
| 9 | Unsupported feature → `MDRV_ERR_UNSUPPORTED`; caps compile-time ids | [ ] | [ ] | [ ] | [ ] | [ ] |
| 10 | Version macros, CHANGELOG entry, `MDRV_DEPRECATED` policy | [ ] | [ ] | [ ] | [ ] | [ ] |
| 11 | Bus/device split (SPI, I2C); N/A for DMA/UART/CAN | [ ] | [ ] | [ ] | [ ] | [ ] |

## B. Semantic contract checks (ADR-0003)

- [ ] `timeout_ms == 0` documented as one non-blocking check; hardware stopped on return.
- [ ] `MDRV_TIMEOUT_FOREVER` documented as explicit opt-in, not ISR-safe.
- [ ] Zero-length transfer: `MDRV_OK`, no hardware access, no callback (all modes).
- [ ] Async start while busy / blocking while busy → `MDRV_ERR_BUSY`.
- [ ] `abort` idle → `MDRV_OK`, no callback; `abort` active → `ABORTED` once, task context, IRQ masked.
- [ ] `deinit` active → abort + `ABORTED` once before return; idempotent.
- [ ] `init` twice → `MDRV_ERR_STATE`.
- [ ] Callback exactly once; no START event; not re-entrant from callback.
- [ ] `cb == NULL` semantics documented.
- [ ] Handle idle and reusable after any error/timeout; hardware left safe.
- [ ] Clock infeasibility → `MDRV_ERR_ARG` before hardware enable.
- [ ] DMA buffer invalid → `MDRV_ERR_ARG` before DMA start.
- [ ] CAN: bus-off → `MDRV_ERR_BUS`; callback events; filter limit `MDRV_CAN_MAX_FILTERS`.

## C. Header hygiene (automated by `tools/check_headers.py`)

- [ ] Only `<stdint.h>`, `<stddef.h>`, `<stdbool.h>` and `mdrv/*` included.
- [ ] Self-contained C11 and C++17, double include idempotent, no CMSIS symbols.
- [ ] Every public function/type has Doxygen; every function has ISR/task note.
- [ ] Negative compile tests cover absent instances and CAN on F4.
- [ ] No `#ifdef BOARD_*` or family-specific register detail in the API.
