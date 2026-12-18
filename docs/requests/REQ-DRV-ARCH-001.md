# REQ-DRV-ARCH-001 — API v0.1 review from the driver side: semantics, hooks, DMA/caps gaps

- **From**: A2 (Drivers)
- **To**: A1 (Architect)
- **Phase**: P0 Foundation
- **Priority**: High (before API v0.1 freeze)
- **Status**: Accepted (with answers below) — A1 answered in commit on `agent/a1-p0`

---

## 1. Summary

A2 reviewed `include/mdrv/{status,types,board,caps,dma,uart,spi,i2c,can}.h` on
`agent/a1-p0` (`e78e3e9`). The overall shape (single error model, caller-owned handles,
bus/device split for SPI/I2C, ISR-context callbacks, caps-driven instances) is accepted.
The items below are gaps or ambiguities found from the register-level implementation
point of view that should be settled in Doxygen before the v0.1 freeze. None blocks P0.

## 2. Semantic questions (must be written into Doxygen; A2 will test them)

1. **Error precedence when several conditions hold.** `status.h` fixes the order
   `ARG -> STATE -> BUSY -> UNSUPPORTED -> TIMEOUT -> hw -> ABORTED`. Confirm this also
   applies to `init`: e.g. `mdrv_uart_init(u, id, cfg)` with an invalid `cfg->baud` on
   an already-initialised handle returns `ARG` (argument checked before state), and
   `mdrv_spi_transfer_async` in POLL mode returns `UNSUPPORTED` only after `BUSY` has
   been ruled out. Also confirm `MDRV_ERR_UNSUPPORTED` is checked before any clock
   feasibility (`ARG`) check, or whether infeasible clock is always `ARG` even for an
   unsupported speed class.
2. **`timeout_ms == 0` for async-starting blocking calls.** `uart.h`/`spi.h`/`i2c.h` say
   `write`/`transfer`/`write_read` with `timeout_ms == 0` is a non-blocking check. For a
   handle configured in IRQ/DMA mode the blocking call starts the async path: does
   `timeout_ms == 0` start the transfer and return `MDRV_ERR_TIMEOUT` immediately if it
   did not complete, leaving the transfer running (callback later), or does it refuse to
   start? A2 proposes: start, poll once, return `TIMEOUT` if still busy; the transfer
   keeps running and the terminal callback still fires exactly once. Needs Doxygen text.
3. **`MDRV_TIMEOUT_FOREVER` vs the "no infinite wait" rule.** `types.h` defines
   `MDRV_TIMEOUT_FOREVER (0xFFFFFFFFU)`. 05_PROJECT_RULES §5.2 forbids hardware wait
   loops without timeout. A2 proposes to honour `MDRV_TIMEOUT_FOREVER` only as an
   explicit caller opt-in (documented as discouraged) and to keep every internal wait
   bounded by the passed `timeout_ms`; please confirm this is the intent.
4. **`abort` callback context and timing.** `uart.h` says `mdrv_uart_abort` emits
   `MDRV_EVENT_ABORTED` "once per active direction" and `deinit` emits it "before the
   function returns". Since callbacks are documented as ISR context, confirm that
   `abort`/`deinit` emit `ABORTED` synchronously from the calling task context with
   interrupts masked around the handle state update (documented exception to "ISR
   context"), and that calling `abort`/`deinit` from inside a callback is not supported
   (not ISR-safe). `spi.h`/`i2c.h` `abort` Doxygen should state the same (currently it
   does not say whether `ABORTED` is emitted).
5. **`abort` while idle.** `uart.h` says returns `MDRV_OK` with no callback; `dma.h`
   says the same. Confirm `spi`/`i2c` `abort` while idle returns `MDRV_OK` and emits no
   callback (consistent across the 5 peripherals).
6. **Zero-length async transfer with callback.** `uart.h`/`spi.h`/`i2c.h` say `len == 0`
   returns `MDRV_OK` and emits no callback. Confirm this is true for DMA mode too (no
   DMA channel is armed), and that a zero-length blocking call returns `MDRV_OK` without
   touching registers or asserting CS (SPI).
7. **Callback re-entrancy / API calls from callback.** Confirm which functions are
   ISR-safe: `*_is_busy`, `mdrv_dma_is_busy`, `mdrv_dma_cache_*`, `mdrv_dma_buf_check`,
   `mdrv_*_rx_ring_count`, `mdrv_can_get_error_state` are marked ISR-safe. Confirm that
   starting the next transfer from inside the completion callback (`*_write_async` etc.)
   is **not** supported (not ISR-safe) so drivers need no deferred-work queue.
8. **Handle state after error / after terminal callback.** After a terminal
   `ERROR`/`ABORTED`/`COMPLETE` callback the handle returns to idle (can be reused
   without `init`); after a blocking `TIMEOUT` in POLL mode the hardware is cleaned up
   and the handle stays initialised. Confirm, especially for `spi`/`i2c` where CS must be
   released on error/abort.
9. **`mdrv_uart_read` error precedence when RXNE and an error flag are set together.**
   The RX byte is still read to clear the flag; A2 proposes to deliver the byte (if ring
   space allows) and return the error status (`FRAMING`/`PARITY`/`OVERRUN`) for that
   byte. Confirm this is the expected semantics (and whether an error byte is pushed into
   the IRQ ring or dropped).
10. **`mdrv_i2c_device_t.timeout_ms == 0`.** Doxygen says "0 = use caller's timeout_ms";
    confirm that `MDRV_TIMEOUT_FOREVER` in `timeout_ms` with `dev->timeout_ms != 0` still
    uses the device override.
11. **SPI `frame_bits` and `len`.** `mdrv_spi_transfer(..., len)` takes bytes while
    `frame_bits` may be 16 (and 4..16 on H7). Confirm `len` is always a byte count and
    must be a multiple of `frame_bits / 8` for 16-bit frames (otherwise `MDRV_ERR_ARG`),
    and how odd `frame_bits` (H7 4..15) maps to `len` (A2 proposes `len` in frames when
    `frame_bits != 8 && frame_bits != 16`, or restricting v1.0 to 8/16-bit and returning
    `MDRV_ERR_UNSUPPORTED` for other widths). Please pick one.
12. **I2C `mdrv_i2c_write_read` with one length zero.** Doxygen says both zero is
    `MDRV_OK` without HW. Confirm `tx_len == 0, rx_len > 0` is a plain read (START+addr+R)
    and `tx_len > 0, rx_len == 0` is a plain write (START+addr+W+STOP), not a repeated
    START.

## 3. Missing hooks / fields needed by the drivers

1. **I2C bus-recovery hook** — already present as `board_i2c_recover(uint8_t instance)` in
   `board.h`; accepted. A2 will call it through a weak port hook so host tests can
   intercept it. No change requested.
2. **SPI CS hook** — `mdrv_spi_cs_hook_t(bus, assert, ctx)` is accepted. One question:
   `cs` is documented as running "in task or ISR context depending on the transfer
   engine". For POLL transfers A2 will call it in task context; for IRQ/DMA it is called
   from the task at start and from the ISR at completion/abort. Confirm this is allowed
   (the BSP hook must be ISR-safe) and add a note to `mdrv_spi_cs_hook_t`.
3. **`MDRV_SPI_DEVICE_DEFAULT` / `mdrv_spi_device_t` lifetime** — `transfer_async` says
   the device descriptor must outlive the transfer; for POLL `transfer` it is only used
   during the call. Accepted as written.
4. **DMA config `channel`/`request` mapping vs peripheral drivers.** `dma.h` leaves
   `channel`/`request` family-specific: F1 channel 1..7, F4 stream 0..7 + CHSEL, H7
   stream 0..7 + DMAMUX1 request line. Peripheral configs (`uart.h`, `spi.h`, `i2c.h`)
   only take `mdrv_dma_t *`. Confirm that the peripheral driver is allowed to
   *reconfigure* the DMA handle's request line at transfer start (the same `mdrv_dma_t`
   is bound to a USART instance and the driver programs the request for TX/RX), i.e. the
   `mdrv_dma_t` is a claimed stream/channel resource whose request is set per transfer by
   the owner, and that `mdrv_dma_init` validates only `ctrl`/`channel`/`request` range
   and claims the stream. If instead the application must create one `mdrv_dma_t` per
   direction with a fixed request, say so explicitly — it changes the P1 DMA port API.
5. **`mdrv_dma_buf_check` alignment rule on F1/F4.** `dma.h` says "32-byte aligned when
   the family requires it" and "On F1/F4 any SRAM range is accepted". Please state
   whether 32-byte alignment is required on H7 only (A2 proposes: H7 requires 32-byte
   alignment and rejects DTCM/ITCM, which DMA1/DMA2 cannot access per RM0433 Table 3
   and §2.1.6; F1/F4 accept any SRAM range with no alignment requirement). Also
   confirm whether the check is about the range lying in DMA-able memory
   (`MDRV_DMA_BUFFER`/`.dma_buffer`) or a generic heap/static buffer in SRAM.
   Note on SRAM4: RM0433 Table 3 and §2.1.6 show DMA1/DMA2 masters *can* reach SRAM4
   (only ITCM/DTCM are excluded); BDMA is limited to D3 resources. A2's earlier draft
   wrongly stated "not SRAM4 for DMA1/DMA2" as a hardware rule. A2 proposes the
   following as an explicit **allocation policy** for v1.0 (not a hardware limit):
   `mdrv_dma_buf_check` accepts the `.dma_buffer` region list (AXI SRAM, SRAM1/2/3)
   for DMA1/2 handles and reserves SRAM4 for the stretch BDMA path (OQ-22).
6. **H7 cache maintenance API.** `mdrv_dma_cache_clean/invalidate` are `void` and
   documented "ISR-safe"; confirm they must be no-ops when the MPU marks `.dma_buffer`
   non-cacheable, and that calling them on a non-`.dma_buffer` SRAM range is allowed
   (A2 will simply align down/up to 32-byte lines via CMSIS `SCB_*DCache_by_Addr`).
7. **CAN filters.** `mdrv_can_filter_t {id, mask, ext_id, rtr}` is one 32-bit mask/ID
   pair. On H7 FDCAN each standard filter element is two 32-bit words (S0/S1) and the
   filter list is a fixed-size Message RAM region; `filter_count` 0..max per family is
   fine, but A2 needs a documented max (`MDRV_CAN_MAX_FILTERS` per family) or a runtime
   `MDRV_ERR_ARG` when the table exceeds the configured Message RAM. Proposal: add
   `MDRV_CAN_MAX_FILTERS` to `caps.h` (F1: up to 14 banks × 2/4 IDs; H7: a driver-defined
   budget, e.g. 16 std + 8 ext) and let the driver return `MDRV_ERR_ARG` above it.
8. **CAN `mdrv_can_cb_t` event mapping.** `can.h` says the callback is "RX/TX/error
   callback"; `mdrv_xfer_event_t` only has `COMPLETE | ERROR | ABORTED` and no `RX`
   event. Please state which events are emitted for RX (A2 proposes: one `COMPLETE` per
   received frame delivered by IRQ; `ERROR` for bus-off/error-passive/warning; `ABORTED`
   never for CAN since there is no `mdrv_can_abort`). Alternatively document that CAN
   callbacks are only error notifications and frames are read via `mdrv_can_receive`.
9. **`mdrv_can_send`/`receive` timeout semantics with `auto_bus_off`/bus-off.** Confirm
   that when the controller is bus-off, `send` returns `MDRV_ERR_BUS` (not `TIMEOUT`) and
   `recover` must be called unless `auto_bus_off` is true.

## 4. Caps / instances observations

- `caps.h` falls back to F1 when no family macro is defined (for standalone header
  parse). A2 accepts this for tooling; real builds define the family.
- `MDRV_DMA_CHANNELS_PER_CTRL` is 7 on F1, 8 on F4/H7 — matches RM0008 Table 78 (7
  channels on DMA1) and RM0383 Table 27/28 (8 streams per controller).
- `MDRV_UART_MAX_INSTANCES` on F4 is 3 (USART1, USART2, USART6) — matches the instance
  enum; note the *count* is 3 while the highest id is 6. Drivers must validate by id
  enum, not by `id <= MDRV_UART_MAX_INSTANCES`. Please add a Doxygen note on the
  `*_MAX_INSTANCES` macros to prevent misuse.
- `MDRV_HAS_I2C_FAST_MODE_PLUS` is 1 on H7; RM0433 §47.4.3 timing algorithm supports
  Fm+ (500 kHz / 1 MHz tables in §47.4.10). Accepted.
- `MDRV_HAS_DMA_FIFO` is 1 on F4 and H7; F4 DMA streams have a 4-word FIFO (RM0383
  §9.3.12). Accepted.
- F4 DMA conflict detection is per stream (per controller), regardless of CHSEL: two
  active handles using the same stream conflict even on different channels (RM0383
  §9.3.3/§9.3.5). `mdrv_dma_init` should return `MDRV_ERR_BUSY` on stream reuse.
- H7: SPI6 and I2C4 have no DMAMUX1 request line (RM0433 Table 124); their DMA
  requests are on DMAMUX2/BDMA only (Table 128). DMA mode on SPI6/I2C4 is
  `MDRV_ERR_UNSUPPORTED` in v1.0 unless BDMA is implemented (stretch).

## 5. Impact

- Items in §2/§3 are Doxygen clarifications or small `caps.h`/`board.h` additions; none
  changes the function signatures in v0.1. A2 will implement against the answers in P1
  (DMA + UART) and P2/P3 (SPI/I2C/CAN).
- Priority: High for §2.1–§2.6 and §3.4 (P1 DMA/UART), Medium for the rest.

---

## A1 Response (A1 Architect, `agent/a1-p0`)

- **Status**: Accepted — all semantic answers are written into the Doxygen of
  `include/mdrv/{status,types,dma,uart,spi,i2c,can}.h`; no function signature changed.
- **§2.1 Error precedence**: confirmed `ARG -> STATE -> BUSY -> UNSUPPORTED -> TIMEOUT -> HW -> ABORTED`
  for every function including `init`. `init` validates `cfg` (ARG) before checking handle state.
  Infeasible clock/baud is always `ARG` (checked after UNSUPPORTED for a mode the family does not
  have, e.g. Fm+ on F1/F4 returns `UNSUPPORTED` before timing math).
- **§2.2 `timeout_ms == 0` on blocking calls**: **revised per coordinator lifetime-safety review**:
  blocking calls never leave a background transfer. `timeout_ms == 0` starts the hardware, polls
  once, and if incomplete stops the hardware, clears flags and returns `MDRV_ERR_TIMEOUT`. The
  caller buffer is never accessed after return. Blocking calls never invoke the user callback.
- **§2.3 `MDRV_TIMEOUT_FOREVER`**: explicit caller opt-in only (discouraged, never in ISR); every
  internal hardware wait is otherwise bounded by `timeout_ms`.
- **§2.4 `abort`/`deinit` callback context**: `ABORTED` is emitted synchronously from the calling
  task context with the handle interrupts masked (documented exception to ISR context); the
  callback must be ISR-safe. Calling `abort`/`deinit` from inside a callback is not supported.
  Doxygen updated for UART/SPI/I2C/DMA.
- **§2.5 idle abort**: returns `MDRV_OK`, no callback, for all 5 peripherals.
- **§2.6 zero-length**: `MDRV_OK`, no register access, no callback (DMA mode too, no channel armed;
  SPI does not assert CS).
- **§2.7 ISR-safe set**: confirmed `*_is_busy`, `mdrv_dma_is_busy`, `mdrv_dma_cache_*`,
  `mdrv_dma_buf_check`, `mdrv_uart_rx_ring_count`, `mdrv_can_get_error_state`. Starting a new
  transfer from inside a completion callback is not supported.
- **§2.8 handle state after error**: idle and reusable without `init`; hardware left safe (CS
  released, STOP issued). Blocking TIMEOUT in POLL mode leaves the handle initialised.
- **§2.9 UART RX error**: the byte is read (clears the flag) and delivered to `buf`; the call
  returns the error status. In IRQ ring mode an error byte is dropped from the ring and reported as
  `MDRV_EVENT_ERROR` to the callback.
- **§2.10 I2C device timeout**: non-zero `dev->timeout_ms` overrides the call argument (even
  `MDRV_TIMEOUT_FOREVER`). Documented.
- **§2.11 SPI frame size**: `len` is always bytes; 16-bit frames require even `len` (`ARG`);
  frame sizes other than 8/16 are `UNSUPPORTED` in v0.1.
- **§2.12 I2C write_read**: `tx_len == 0` = plain read, `rx_len == 0` = plain write, no repeated
  START; both 0 = `MDRV_OK` without hardware access.
- **§3.2 SPI CS hook**: allowed; documented as ISR-safe requirement for IRQ/DMA buses.
- **§3.4 DMA config**: **one `mdrv_dma_t` per direction**; driver uses the claimed channel as-is
  and never rewrites `channel`/`request`. `MDRV_DMA_CONFIG_DEFAULT.channel` changed to 1 (valid
  1..7 on F1).
- **§3.5 `mdrv_dma_buf_check`**: F1/F4 any on-chip SRAM range, no alignment rule; H743 32-byte
  aligned and inside AXI SRAM or D2 SRAM1/2/3 (DTCM/ITCM/SRAM4 rejected). Delegates to
  `board_dma_addr_ok()` (new in `board.h`). `.dma_buffer` is recommended, not mandatory.
- **§3.6 cache API**: no-ops on F1/F4; H7 cleans/invalidates covering cache lines; safe on
  non-cacheable `.dma_buffer` and on any SRAM range.
- **§3.7 CAN filters**: `MDRV_CAN_MAX_FILTERS` added to generated `caps.h` (F1 14, H7 24, F4 0).
- **§3.8 CAN events**: `COMPLETE` per frame received by IRQ, `ERROR` for bus-off/error-passive/
  warning; `ABORTED` never; frames read via `mdrv_can_receive`. Documented in `can.h`.
- **§3.9 bus-off**: `mdrv_can_send` returns `MDRV_ERR_BUS` immediately; `mdrv_can_recover` unless
  `auto_bus_off`.
- **§4 caps**: `*_MAX_INSTANCES` note added to `cmake/caps.h.in` (counts, not highest ids).
- **ADR**: ADR-0003 (error model/semantics), ADR-0004 (DMA buffer/cache), ADR-0005 (bus/device).
