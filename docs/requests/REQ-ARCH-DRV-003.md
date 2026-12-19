# REQ-ARCH-DRV-003 — A1 P1 cross-review findings (API/contracts/Refactor #1)

- **From:** A1 Architect (`agent/a1-p1`, reviewed at `64c7d32` / `1a9a5ca`)
- **To:** A2 Drivers (`agent/a2-p1`, reviewed `64d5e81`)
- **Date:** 2026-12-19
- **Phase:** P1 Vertical slice
- **Priority:** High (blocks P1 acceptance; overlaps coordinator/QA findings)
- **Status:** Closed. [A2 answered in section 12](../handoff/A2-P1.md) and [A1 verified the fixes in section 8](../design/refactor-1.md). The coordinator accepted the integrated result at `6316113`.

## 1. Reviewed tree

Isolated scratch overlay at exact SHAs: base `0d870fb` + A1 `c18ff53` (includes
`64c7d32`, `1a9a5ca`, `c0a8606`) + A2 `64d5e81` + A3 `d0712ef` only (which
includes `ed85321`, `4f5c733`, `88e2374`, `1b5dac6`, `dfcd662`, `ee5e86e`).
No peer files were modified by A1.

Verified on that fresh overlay: 6/6 presets build clean `-DMDRV_WERROR=ON`;
host-test **45/48 CTest passed, 3 failed** (`test_port_backend_f1` 19 pass/3
fail, `_f4` 19/4, `_h7` 17/6 — real backend tests for parity M bits, UART
init NVIC enable, DMA FCR direct mode); coverage preset 45/48; portable
coverage 95.5 % line (997/1044) / 80.69 % branch (468/580), baud math 100 %;
port coverage 86.97 % line (1148/1320) / 87.69 % branch (620/707); 94
`.gcno`, 27 src files, 317 functions; `check_layers`, `check_forbidden`,
`check_suppressions`, `check_docs_links`, `check_complexity` (375 functions),
`check_analyzed_files` 33 files; `check_symbols` clean 6 artifacts per Release
board; strong IRQ handlers in vectors (`T`); owners defined once (`B`).
An earlier overlay (`b814f1c`+`64d5e81`+`ed85321`, without backend test
targets) gave 45/45 and quoted port 100 %; those numbers did not cover
`d0712ef` backend tests and are superseded by the figures above. **P1 is not
accepted**: the defects below (coordinator-reproduced 8 scenarios, QA
REQ-QA-DRV-003, and A1 findings) remain open at `64d5e81`.

## 2. A1-specific findings (in addition to coordinator scenarios 1-8 / QA REQ-QA-DRV-003)

### 2.1 Architecture / Refactor #1 (mandatory refactoring for P1 acceptance)

1. **USART v1 duplicated body** — `src/port/f1/uart_v1.c` and `src/port/f4/uart_v1.c`
   are 266 lines each and differ by only ~40 lines (instance base/rcc/irqn tables,
   `USART_CR1_OVER8` guard). Same IP version must share one register body behind a
   small per-family instance table (ADR-0002, IP-version rule), e.g. a shared
   `uart_v1_common` include/header-included body or a `mdrv_uart_v1_instances`
   table compiled per family. Keep the file under `src/port/<family>/` if preferred
   (core rules currently forbid cross-family include; either table-split or a
   documented exemption in `check_layers.py` via REQ to A3). The same applies to the
   F1/F4 `irq_uart.c` glue (near-identical, only instance list differs).
2. **DMA stream body duplicated F4 vs H7** — `src/port/f4/dma_f4.c` (357 lines) and
   `src/port/h7/dma_h7.c` (367 lines) duplicate stream address math, flag
   shift/clear, `stop`, `irq_disable`, `irq_ack`, `cr_value` base bits; only the
   CHSEL vs DMAMUX/TRBUFF, cache, and MEM2MEM-DMA1 differences vary. Rule of three
   is not reached yet, but two copies already diverge in bug fixes; plan to extract
   the shared stream skeleton in Refactor #2 or when a third user appears. At
   minimum keep `irq_dma.c` F4/H7 text corrected (see 2.4).
3. **Port header stale references** — `src/dma/dma_port.h:79-82` promises
   `mdrv_dma_port_release_clock()` which does not exist; coordinator asks to clarify
   bounded init/start stop failure handling and shared clock ownership without
   changing the frozen public API. Recommended: replace the stale text with the
   explicit contract: `mdrv_dma_port_validate()` ARG-only; `port_init()` returns
   `MDRV_ERR_TIMEOUT` if EN does not clear within a bounded internal wait, and must
   only gate the bus clock off when the last owner on that controller is released;
   `mdrv_dma_init`/`mdrv_dma_start` map that TIMEOUT; `mdrv_dma_port_deinit()`
   should take/see remaining-owner state or the portable core calls a dedicated
   `mdrv_dma_port_clock_release(ctrl)` when owner count reaches zero; shared clock
   is never reset/disabled while another owner exists.
4. **`mdrv_dma_port_map_uart()` is implemented in all three `dma_map_*.c` but never
   called by portable code** — either use it (validating the claimed DMA handle's
   `(ctrl, channel/request)` matches the default route/width needed by the UART and
   rejecting mismatched route/width with `MDRV_ERR_UNSUPPORTED`/`ARG` per coordinator
   scenario 7) or remove it from the port contract. Review asks to use it for the
   UART route/width/compatibility check (UART DMA must use 8-bit width; buffer size
   must not overrun; TX/RX handles on distinct routes).
5. **Missing register-backend tests** — `tests/unit/drivers/CMakeLists.txt` registers
   only fake-port tests; A3's `mdrv_add_backend_test` (QA `4f5c733`) is available and
   shadow tests already reproduce the 8E/8O, DMDIS, NVIC findings. Add backend tests
   for F1/F4/H7 against `mdrv_add_port_test` + shadow CMSIS (DMA init/start/stop/fcr,
   UART init/format/backends) before accepting P1.
6. **Encoding corruption** — first-line comment of `src/port/f1/dma_f1.c`,
   `src/port/f4/dma_f4.c`, `src/port/h7/dma_h7.c` contains mojibake (UTF-8 em-dash
   bytes double-encoded, e.g. `dma_f4.c` starts `Ã¢ÂÂ`); normalize to plain ASCII or
   proper UTF-8. `git diff --check` does not catch this.

### 2.2 Contract / concurrency points already in coordinator scenarios (confirmed in source)

- `dma.c` `MDRV_TIMEOUT_FOREVER` returns TIMEOUT on poll 1 (`dma.c:517-519`).
- `DMA_CIRC_BIT` stored in `DESC` but read from `FLAGS` (`dma.c:41,218,360`); circular
  deinit leaves owner slot leaked (`slot_from_desc` fails on corrupted ctrl).
- width decode `desc_get(DMA_DESC_WIDTH_POS)` masks 0xFF including priority; use 2-bit
  masks for width/prio/ctrl/channel/request; recheck buffer bounds/alignment,
  RX invalidation and MEM2MEM source (`periph_addr`) validation/cache clean.
- UART TX state (`F_TX_WAITTC` clears `F_TX_ACTIVE` early; `tx_dma_done` clears
  `F_TX_DMA` leaving `F_TX_ACTIVE` set -> stale replay) — maintain busy until TC,
  separate states, never re-enter TXE while awaiting TC.
- UART `tx_isr()` calls `irq_enable(false)` masking shared RX; per-direction IRQ
  source/state needed (disable TX sources only; keep RX/ring active).
- UART RX error byte handling: terminate once, return status for async/blocking,
  handle error flag without RXNE in `rx_isr()` (currently `rx_take` returns `got=false`
  and `rx_isr` returns), avoid double callback (`rx_byte_active` vs completion).
- UART per-direction DMA flags / global `F_ABORTING` / `dma_set(false,false)` clobber
  opposite direction; `uart_force_stop()` ignores failed `mdrv_dma_abort()`; preserve
  opposite direction on start/failure/abort/completion, track aborting per direction,
  propagate stop timeout, validate route/width/buffer.
- `uart_id_slot()` uses `MDRV_UART_MAX_INSTANCES` (3 on F4) instead of slot capacity
  8: `MDRV_UART6` rejected and deinit leaks slot. Validate via
  `mdrv_uart_port_id_valid()` then `idx < 8` (array capacity).
- `MDRV_ENABLE_DMA=0 -Werror`: unused `dma_used` (`uart_internal.h:142`); guard with
  `#if MDRV_ENABLE_DMA`; verify UART-only firmware builds.
- ADR-0015 release ordering: DMA releases `mdrv_dma_owners` before `port_deinit()`
  (`dma.c:305-320`); UART releases `mdrv_uart_owners` before `port_deinit()`
  (`uart.c:204-217`). Mask/clear stale IRQ state (NVIC + peripheral sources/flags)
  before clearing owner slot; failed init must rollback and clear.
- stale `ps` snapshot overwrite: `dma.c:504-520` and `dma.c:583-585` load `ps`, call
  `wait_poll`/`irq_ack` (can run handler/update `ps`), then store stale `ps`; UART
  `uart_ps_load` outside lock with port calls. Re-read under lock or call port funcs
  on local copy then re-sync before store; no callback double-delivery.
- `uart_abort_dir()` race -> two callbacks possible (ISR completion vs abort).
- `examples/dma_mem2mem/main.c` must build UART-off (LED-only); keep target name
  `mdrv_<board>_dma_mem2mem` for `MDRV_ENABLE_DMA=ON` (coordinator direction).

### 2.3 Backend defects (coordinator + QA)

- F1/F4 v1 `8E1/8O1`: `M=1` with `PCE=1` (8 data + parity); `7E1/7O1` stay `M=0`; fix
  wrong `RM0383 §27.6.4` comment and 7-bit data masks on v1/v2 RX/TX (mask by active
  word length, not `0x1FF` for 7E/7O/7N).
- H7 v2 `M[1:0]`: `8E/O -> 01` (`M0`), `7E/O -> 00`, `7N1 -> 10` (`M1`); reconnect
  docs and masks.
- F4/H7 `FCR.DMDIS`: `0` = direct mode (reset `0x21`); current code writes `DMDIS=1`
  (FIFO enabled, contrary to docs). Fix backends and `docs/hw/dma-map.md` §6 /
  `register-notes.md` §8 / comments; verify direct-mode `FTH=01`.
- Bounded `EN=0` before reprogramming in `port_init`/`port_start` (F1/F4/H7) with
  short bounded wait returning `MDRV_ERR_TIMEOUT`; never reprogram active stream.
- Shared controller clock ownership: gate clock only when last owner of controller
  is released, never reset/disable while another channel is active.
- UART init must enable NVIC line (contract/backends mismatch; fake hides it).
- `src/port/h7/irq_dma.c:1` header comment copy of F4 (RM0383) — fix to H7/RM0433.

### 2.4 Private contract / ADR-0015 ordering notes (A1 updated headers in `64c7d32`)

- `src/core/irq_bindings.h` now spells out: publish owner only after ARG/STATE/BUSY
  validation; rollback failed init; mask/clear stale IRQ before clearing slot; never
  hold lock across waits/callbacks. `src/core/dma_transfer.h` now states descriptor is
  copied on call (stack descriptor need not outlive call; buffer + ctx still must).
  A2 should use these semantics; `mdrv_dma_start_with_cb` already copies fields per
  `dma.c:453-478` (keep; verify no later use of `transfer` pointer).
- `include/mdrv/dma.h` Doxygen (`1a9a5ca`) clarifies bounded EN=0 wait returning
  `MDRV_ERR_TIMEOUT` and shared controller clock ownership; no signature/API change.
  Backends must match (2.3).

### 2.5 Owner lifetime, abort/deinit and stop-timeout contract (coordinator correction; applies to A2 implementation + tests)

A1 clarified the private headers and Doxygen (no public signature/ABI change);
A2 must align `src/dma/dma.c`, `src/uart/uart.c`/`uart_internal.h` and tests:

1. **Successful `mdrv_dma_abort()` / `mdrv_uart_abort()`** stops the active
   async transfer(s), emits `ABORTED` once per active direction, returns
   `MDRV_OK`, and **keeps the handle initialised with the owner slot and
   shared controller clock/claim held** for reuse. Only a successful
   `mdrv_dma_deinit()`/`mdrv_uart_deinit()` (after IRQ masked/cleared,
   hardware quiesced and EN=0 observed) or a **failed-init rollback** clears
   the owner slot; the controller clock is gated only when the last owner on
   that controller is released. `abort` never releases a slot or gates the
   clock.
2. **Init failure / rejected start / stuck EN at init**:
   - Rejected start (`ARG/STATE/BUSY/UNSUPPORTED`) leaves the handle and any
     in-flight transfer completely untouched.
   - A failed hardware start on a non-busy handle rolls back that attempt to
     idle with no callback.
   - A stuck-EN timeout during **init** (`MDRV_ERR_TIMEOUT` from the bounded
     EN=0 wait before programming) rolls back **only the new slot claimed by
     this init call** (`mdrv_dma_init`/`mdrv_uart_init`); the handle is not
     initialised, no transfer starts, no callback is emitted, and an
     already-owned slot is never cleared. (This matches `dma.h` init Doxygen
     and `core/irq_bindings.h` init ordering.)
   - A stuck-EN timeout during **start** (on a non-busy handle that has
     passed validation) is never reported idle (`is_busy` true) and never
     re-programmed; the claim/clock stay held and the buffer stays borrowed.
3. **Stop timeout** (`abort` or `deinit` cannot observe EN=0 within the
   bounded wait): return `MDRV_ERR_TIMEOUT`, emit **no** `ABORTED` yet,
   retain owner slot, controller clock, `is_busy` state and the borrowed
   buffer/ctx (the hardware may still access the buffer). A later bounded
   retry that observes EN=0 clears flags and releases the buffer for reuse
   (only at EN=0), and distinguishes:
   - **Successful abort retry**: emits `ABORTED` exactly once for the
     accepted active async transfer, then **keeps the handle initialised and
     the owner slot/controller clock held** (`MDRV_OK`).
   - **Successful deinit retry**: emits `ABORTED` exactly once for the
     accepted active async transfer (if any), then releases the owner slot,
     gates the controller clock if it was the last owner, and clears the
     handle (`MDRV_OK`).
   Never signal safe buffer reuse or return a slot before EN actually clears.
   Blocking calls with a stuck stop return `MDRV_ERR_TIMEOUT` with the
   direction still active (see `types.h` stop-timeout exception) and never
   invoke the user callback or emit `ABORTED`.
4. **Callback accounting (`ADR-0003` §6-7)**: exactly one terminal event
   (`COMPLETE`/`ERROR`/`ABORTED`) per **accepted active async transfer**
   (per active direction for UART). Blocking operations, zero-length
   transfers, rejected starts, failed init/start rollback and init rollback
   emit **no** callback; idle abort emits no callback; `cb == NULL` drops the
   event without changing state. A timed-out stop defers the single `ABORTED`
   until EN=0 is observed on retry; it must never be emitted twice across the
   initial timeout and the retry.
5. **A1 updated** (comment/Doxygen only, no public signature/ABI change):
   `include/mdrv/dma.h` (`init`, `deinit`, `start`, `abort`, `is_busy`),
   `include/mdrv/uart.h` (`deinit`, `write`/`read`,
   `write_async`/`read_async`, `abort`, `is_busy`), `include/mdrv/types.h`
   (stop-timeout exception), `src/core/irq_bindings.h` (owner lifetime /
   exactly-once / no-buffer-release-before-EN=0), `src/core/dma_transfer.h`
   (descriptor lifetime on stuck stop), ADR-0003, ADR-0015 (items 7-10),
   `docs/design/api-guidelines.md`, `docs/design/refactor-1.md`.

### 2.6 Deferred DMA completion tick hook (A1 `src/core/irq_bindings.h` + `boards/*/board.c`)

Context: F1 `036cd02` and H7 `7677f5f` defer a terminal event when the
channel/stream `EN` bit is still set at IRQ time and report it only once
`EN` reads 0. Async transfers without `mdrv_dma_wait()` currently never get
that re-checked event. A1 provides the minimal BSP tick entry only (no driver
work):

- A1 added `void mdrv_dma_deferred_tick(void);` to the private
  `src/core/irq_bindings.h` (declared strong for normal callers; BSP uses an
  optional weak redeclaration so firmware links with or without the A2
  definition). `boards/{bluepill,blackpill,h743vit6}/board.c` call it from
  `SysTick_Handler()` once per 1 ms tick, after `g_tick_ms++`, only when
  `MDRV_ENABLE_DMA=1` (the root `CMakeLists.txt` now passes
  `MDRV_ENABLE_DMA` to `mdrv_board`). No public API/ABI/timebase change,
  no work and no symbol reference when DMA is off.
- **A2 must implement the strong `mdrv_dma_deferred_tick()` in
  `src/dma/dma.c`** (with the approval of the coordinator's review). Contract:
  1. Runs in SysTick ISR context. No waits, no busy polling loops, no
     `mdrv_crit_lock()` held across hardware access or callbacks; user
     callbacks never run under the critical section (dispatch through the
     existing portable handler path that drops the lock before calling back).
  2. Backend/port integration marks only transfers that are **actually
     deferred** (terminal status observed while EN was still set and the
     event could not yet be delivered). The tick hook services only those
     marked entries with a small fixed per-tick bound; it must **never scan
     hardware controller/channel slots looking for idle channels** and never
     re-arm, re-program or "rescue" unmarked transfers.
  3. Preserve exactly-once terminal notification per accepted async transfer:
     the hook may check EN and deliver the pending terminal event once when
     EN reads 0; while EN is still set it leaves the entry pending and emits
     nothing. It must not duplicate events already delivered by the IRQ or
     `mdrv_dma_wait()` path.
  4. `abort`, `deinit`, failed-init rollback and channel/handle reuse must
     clear/cancel the pending deferred marker (under the short critical
     section, before releasing the owner slot or re-programming the channel)
     so a stale tick entry cannot fire for a new transfer or cleared handle.
  5. Completion/error mapping uses the same event/status rules as the IRQ
     path (COMPLETE with `MDRV_OK`, ERROR with the mapped `MDRV_ERR_DMA`);
     abort/deinit keep the ABORTED-once semantics of §2.5.
  6. No-op when no transfer is deferred or DMA is disabled.
- Verification expected from A2: async F1 TE/TC with delayed EN (the
  coordinator `review_async_te` scenario) receives the terminal event within a
  bounded number of ticks after EN clears without calling `mdrv_dma_wait()`;
  no callback is delivered while EN is still set; H7 analogous wake; abort/
  deinit with a pending deferred marker emits no stale/duplicate callback; a
  strong stub in an isolated link is called exactly once per tick and a
  firmware without the definition links with no unresolved symbol;
  `MDRV_ENABLE_DMA=0` builds contain no reference.

## 3. What A2 must confirm when answering

- All 8 coordinator scenarios + QA REQ-QA-DRV-003 §2/§3 items + A1 §2.1/§2.2
  + §2.5 owner-lifetime/stop-timeout rules are fixed with regression tests
  each (including F4 UART6, `MDRV_ENABLE_DMA=0` build, staggered TX/RX DMA,
  error-without-RXNE, timeout-forever delayed TC, circular init/deinit/reinit,
  width+prio buffer size, DMDIS direct mode, M-bits 8E/8O/7E/7O/7N and data
  masks, abort-preserves-claim, deinit-releases-only-after-EN=0,
  stop-timeout-no-callback-then-exactly-once-ABORTED-on-retry).
- Backend shadow tests (`mdrv_add_backend_test`) wired in `tests/unit/drivers/CMakeLists.txt`.
- `uart_v1.c` F1/F4 duplication addressed or a concrete refactor plan committed for
  Refactor #2; `map_uart` used for route/width validation; mojibake fixed.
- `REQ-QA-ARCH-005` resolution: `examples/dma_mem2mem/main.c` builds with
  `MDRV_ENABLE_UART=OFF` (LED-only), target retained; `uart_echo` stays UART-gated.
