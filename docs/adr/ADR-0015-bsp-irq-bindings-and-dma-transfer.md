# ADR-0015 — BSP-owned IRQ owner bindings and private DMA transfer contract

- **Status:** Accepted
- **Date:** 2026-12-19
- **Phase:** P1 (follow-up to A2 `fca8352` / `REQ-DRV-ARCH-003`)
- **Related:** ADR-0003 (error/ABI semantics), ADR-0012 (firmware linking),
  `docs/requests/REQ-DRV-ARCH-003.md` (A2 proposal)

## Context

A2 published `src/dma/dma_port.h` and `src/uart/uart_port.h` in `fca8352` and
asked in `REQ-DRV-ARCH-003` how IRQ glue should find the caller-owned
`mdrv_dma_t` / `mdrv_uart_t` handle bound by `mdrv_dma_init()` /
`mdrv_uart_init()`, and where to declare the internal
`mdrv_dma_start_with_cb()` helper needed by the UART DMA engine. A2 proposed
two mutable static owner arrays inside `src/dma/dma.c` and `src/uart/uart.c`.

Project rules (`00_SHARED_CONTEXT.md` §5, `05_PROJECT_RULES.md` §5.1) forbid
hidden mutable static state in `src/`; the frozen v0.1 public API has no
register-for-interrupt call and must stay unchanged. The coordinator decided
that the owner storage must be explicitly owned by the BSP, and that the
internal DMA transfer descriptor must live in a shared private `src/core/`
header instead of duplicated `*_port.h` prototypes.

## Decision

1. **Private binding header** `src/core/irq_bindings.h` (A1) declares, with
   `MDRV_EXTERN_C_BEGIN/END` and include guards:
   - `extern mdrv_dma_t *mdrv_dma_owners[2][8];`
   - `extern mdrv_uart_t *mdrv_uart_owners[8];`
   It documents the controller/channel/slot indexing rules and lock
   discipline. No `include/mdrv/**` or `boards/` public header changes.
2. **BSP-owned storage** `boards/common/irq_bindings.c` (A1) defines the two
   arrays zero-initialised (no owner). They are the only mutable global
   binding state; all transfer state stays inside the caller-owned handles.
   Portable drivers include `"core/irq_bindings.h"`, validate before indexing
   (controller 0/1; F1 raw channel 1..7 or F4/H7 stream 0..7; UART slot
   `id - 1` after family validation, F4 ids 1, 2, 6), update/lookup/release
   under a short `mdrv_crit_lock()` critical section, roll back failed init,
   mask/clear stale IRQ state before release, and never hold the global lock
   across hardware waits or callbacks. No controller-wide reset/clock-off may
   disturb another owner.
3. **Shared private DMA transfer contract** `src/core/dma_transfer.h` (A1)
   includes `mdrv/dma.h` and defines the exact descriptor and entry point:
   ```c
   typedef struct {
       mdrv_dma_dir_t dir;
       const void *mem;
       uint32_t periph_addr;
       size_t count;
       mdrv_dma_cb_t cb;
       void *ctx;
   } mdrv_dma_transfer_t;
   mdrv_status_t mdrv_dma_start_with_cb(mdrv_dma_t *d,
                                        const mdrv_dma_transfer_t *transfer);
   ```
   A2 implements `mdrv_dma_start_with_cb()` in `src/dma/dma.c`, includes this
   header from `dma.c`/`uart.c`, and removes duplicate prototypes from
   `dma_port.h` and `uart_port.h`. The descriptor's callback/context applies
   to that transfer without overwriting the user callback stored in the DMA
   handle configuration.
4. **Firmware linking**: `mdrv_add_board()` adds
   `boards/common/irq_bindings.c` directly to each firmware executable (not as
   an archive member) and compiles it with `-ffunction-sections
   -fdata-sections`. `libmdrv_board.a` precedes the whole-archive `mdrv`
   archive, so an archive member could be missed by GNU ld search order;
   direct linking guarantees the storage is present exactly once and before
   archive references. `--gc-sections` discards unreferenced owner sections
   (per-array sections allow discarding one table when only the other is
   used).
5. **Host linking**: the root host build does not define the owner tables.
   Each A2 driver host test links `boards/common/irq_bindings.c` exactly once
   from its own CMake target; no duplicate host definitions. `src/core/`
   headers only declare `extern` symbols and have no dependency on BSP
   objects; `mdrv_core` does not reference the tables.
6. **Public API**: v0.1 headers and signatures remain unchanged.
7. **Descriptor lifetime clarification (P1 cross-review, `64c7d32`)**: the
   caller passes `const mdrv_dma_transfer_t *`; the implementation copies
   every field into the handle before returning, so a stack descriptor need
   not outlive the call. Only the borrowed memory buffer and the `ctx`
   pointer passed to the terminal callback must remain valid until the
   terminal event is delivered (COMPLETE/ERROR/ABORTED for an accepted async
   transfer). If a stop/abort times out with EN still set, the hardware may
   still access the buffer: keep the buffer and `ctx` valid until a later
   bounded retry observes EN=0 and delivers ABORTED exactly once (or the
   transfer completes normally with its terminal callback). Never release or
   signal safe buffer reuse before EN=0 is actually observed. The buffer still
   follows the public DMA buffer rule (`mdrv_dma_buf_check`, cache clean before
   TX / invalidate after RX or MEM2MEM).
8. **Init/release ordering (P1 cross-review, `64c7d32`, clarified `5bc884d`)**:
   - Init: publish an owner only for a handle that passed ARG/STATE/BUSY
     validation (and family/instance validation). A failed port init or a
     stuck-EN timeout during init rolls back **only the new slot set by this
     call** and starts no transfer; no callback is emitted and no claim is
     left behind. An already-owned slot is never touched by a failed init
     (`BUSY`).
   - Owner lifetime: a slot stays bound for the whole initialised lifetime
     of the handle, including across a successful `abort`. **Only a
     successful `deinit`** (after IRQ masked/cleared, hardware quiesced and
     EN=0 observed) releases the slot and clears the handle; `abort` never
     releases the slot and never gates a controller clock.
   - Release ordering: before releasing a slot on successful deinit, mask
     and clear stale IRQ state (NVIC pending + peripheral sources/flags) and
     observe EN=0, so an ISR witness cannot see a released or half-cleared
     handle. Never clear the slot while an IRQ for that resource can still
     fire. The critical section covers only binding/lookup/release, never
     hardware waits or callbacks.
   - A stale IRQ that finds an empty slot is a no-op.
9. **DMA wait/reprogramming clarifications (Doxygen only, `1a9a5ca`, no API
   change)**: `mdrv_dma_init`/`mdrv_dma_start` wait bounded for channel/stream
   `EN = 0` before reprogramming and report `MDRV_ERR_TIMEOUT` instead of
   reusing or reprogramming an active channel; the controller bus clock is
   shared and gated only when the last channel/stream on that controller is
   released by a successful deinit (or failed-init rollback of its own claim).
10. **Abort / deinit / stop-timeout semantics (coordinator correction,
    `1e13b5a`, clarified `5bc884d`)**: no public signature/ABI change.
    - A successful `abort` stops the active async transfer, delivers ABORTED
      once, returns `MDRV_OK`, and keeps the handle initialised with its
      owner slot and shared controller clock held for reuse. Only a
      successful `deinit` releases the slot/clock (last owner) and clears the
      handle.
    - Rejected starts (`ARG/STATE/BUSY/UNSUPPORTED`) leave the handle and any
      in-flight transfer untouched; a failed hardware start on a non-busy
      handle rolls back to idle with no callback. A stuck-EN timeout
      (`MDRV_ERR_TIMEOUT`) during start/stop is never reported idle and never
      re-programmed; `is_busy` stays true and the claim/clock are retained.
    - Stop timeout (abort or deinit cannot observe EN=0 within the bounded
      wait): return `MDRV_ERR_TIMEOUT`, emit **no** ABORTED yet, retain the
      claim, clock, busy state and the borrowed buffer/ctx (the hardware may
      still access the buffer). A later bounded retry that observes EN=0:
      (a) if the retried operation is `abort`, delivers ABORTED exactly once
      for the active async transfer and **keeps the handle initialised and
      the slot/clock held** (successful abort retry); (b) if the retried
      operation is `deinit`, delivers ABORTED exactly once (if an async user
      transfer was active), then releases the slot, gates the controller
      clock if it was the last owner, and clears the handle (deinit retry
      releases only after quiescence). Buffer reuse may be signalled only
      after EN=0 is observed. Blocking calls with a stuck stop return
      `MDRV_ERR_TIMEOUT` with the direction still active (see `include/mdrv/
      types.h` stop-timeout exception) and never invoke the user callback or
      emit ABORTED.
11. **BSP 1 ms deferred-DMA completion tick hook (P1 integration blocker,
    A7 `036cd02` F1 / H7 `7677f5f`)**: the F1 and H7 DMA backends may observe
    a terminal flag while the channel/stream `EN` bit is still set and defer
    the terminal event until `EN` reads 0 (so the buffer is never reported
    free while hardware could still access it). An async transfer that never
    calls `mdrv_dma_wait()` has no polling loop to drive that re-check, so
    the event would never be delivered after `EN` clears. A1 provides a
    single minimal private hook entry `void mdrv_dma_deferred_tick(void)`
    declared in `src/core/irq_bindings.h`; each board's `SysTick_Handler()`
    calls it once per 1 ms tick after incrementing `g_tick_ms`, gated by
    `MDRV_ENABLE_DMA` (compile definition propagated to `mdrv_board` in the
    root `CMakeLists.txt`). The BSP references it through an optional weak
    symbol so firmware links cleanly with or without the A2 definition (the
    call site tests for NULL) and a DMA-disabled build has no reference and
    no code change in `SysTick_Handler()`. No public API, timebase or ABI
    change; the tick increment is always preserved and happens before the
    hook call.
    - **A2 ownership**: implement the strong `mdrv_dma_deferred_tick()` in
      `src/dma/dma.c` (never in `boards/`). The function runs in SysTick ISR
      context and must not wait or poll hardware in a loop, must not hold
      `mdrv_crit_lock()` across hardware access or callbacks, and must not
      deliver user callbacks while a critical section is held (the portable
      handler drops the lock before invoking the callback, as for normal IRQ
      dispatch).
    - **Mark only actually deferred transfers**: backend/port integration
      records a pending marker only for a transfer whose terminal flag was
      observed while it was not yet safe to report (EN still set); the tick
      hook services only those marked entries (a small bounded per-tick
      budget, e.g. a fixed maximum number of entries/retries). It must never
      scan all hardware controller/channel slots looking for idle channels
      and must never re-arm or reprogram a channel that is not marked
      deferred. The tick hook is a no-op when nothing is deferred.
    - **Exactly-once and cancellation**: the hook checks the deferred entry,
      performs the bounded re-check (e.g. re-runs the port acknowledge/EN
      check), and delivers the terminal event at most once per accepted async
      transfer; if EN is still set it leaves the entry marked for a later
      tick without emitting a callback. `abort`, `deinit`, failed-init
      rollback and reuse of the handle/channel must clear any pending
      deferred marker before releasing the slot or re-programming the
      channel, so a stale tick entry can never fire for a later transfer or
      a cleared handle. A deferred terminal event follows the same status
      and event rules (COMPLETE/ERROR, ABORTED for cancel) and never
      duplicates the IRQ/wait path.
    - **Integration verification**: an async transfer without
      `mdrv_dma_wait()` whose terminal flag arrives while EN is delayed must
      receive the terminal event within a bounded number of SysTick ticks
      after EN clears; a DMA-disabled firmware build must contain no
      reference to the hook; a strong stub overriding the weak reference
      must be called exactly once per tick.

## Consequences

- `src/` has no hidden mutable static state; the owner tables are explicitly
  BSP-owned and zero-initialised.
- Firmware blink builds without drivers keep identical sizes and do not emit
  owner symbols (discarded by `--gc-sections`); driver builds pull the tables
  once, and a DMA-only build can discard the unused UART table.
- Host C11/C++17 consumers link the header declarations (`extern "C"`) with
  the C-compiled BSP storage; A2's host tests must add
  `boards/common/irq_bindings.c` once per test target.
- A2's IRQ glue stays thin (`irq_dma.c` / `irq_uart.c` call the portable
  handler with the instance id after looking up the owner).

## Alternatives considered

- Mutable static owner arrays inside `src/dma/dma.c` and `src/uart/uart.c`
  (A2's original proposal): rejected (violates no-hidden-mutable-static rule).
- Public `board_*` binding hook in `include/mdrv/board.h`: rejected for P1
  (would change the frozen v0.1 public API).
- Adding `boards/common/irq_bindings.c` to `libmdrv_board.a`: rejected (GNU
  ld archive search order could leave driver references unresolved because
  the board archive precedes the whole-archive `mdrv` archive).
