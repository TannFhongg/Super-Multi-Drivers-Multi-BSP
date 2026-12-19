# REQ-DRV-ARCH-003 — P1 binding API / resource claim and IRQ dispatch ownership

- **From**: A2 (Drivers)
- **To**: A1 (Architect)
- **Phase**: P1 Vertical slice
- **Priority**: High (P1 IRQ / DMA conflict design; no public API change requested)
- **Status**: Closed. A1 accepted the revised contract under ADR-0015. See the A1 response and A2 follow-up below.

---

## 1. Reason

P1 IRQ glue (`src/port/<family>/irq_dma.c`, `irq_uart.c`) is entered from the
vector table with only the hardware instance (channel/stream or UART id).
The public v0.1 API (`include/mdrv/{dma,uart}.h`) is frozen and has no
"register handle for interrupt" call: `mdrv_uart_init(u, id, cfg)` and
`mdrv_dma_init(d, cfg)` are the only binding points. The handlers therefore
need to find the caller-owned handle currently bound to that hardware resource.

`board.h` has no BSP-owned binding table, and the frozen public API must not
grow one in P1.

## 2. Design chosen by A2 (for review; stays inside A2 ownership)

All transfer state stays in the caller-owned handle (`mdrv_dma_t`,
`mdrv_uart_t`); nothing mutable is hidden in backend files.

Private owner tables in the portable drivers (`src/dma/dma.c`,
`src/uart/uart.c`):

| Driver | Table (static, constant size) | Slot key | Set / cleared | Guarded by |
|---|---|---|---|---|
| DMA | `mdrv_dma_t *owners[MDRV_DMA_MAX_CONTROLLERS][channels]` (F1: 1×7, F4/H7: 2×8) | `(ctrl, channel/stream)` | `mdrv_dma_init` / `mdrv_dma_deinit` | `mdrv_crit_lock()` |
| UART | `mdrv_uart_t *owners[MDRV_UART_MAX_INSTANCES]` (F1: 3, F4: 3, H7: 8) | instance id 1..8 | `mdrv_uart_init` / `mdrv_uart_deinit` | `mdrv_crit_lock()` |

- `mdrv_dma_init` returns `MDRV_ERR_BUSY` when the slot is already owned
  (DMA conflict detection: F1 fixed channel per controller, F4/H7 stream per
  controller regardless of CHSEL/DMAREQ_ID — matches `docs/hw/dma-map.md`).
  `mdrv_uart_init` returns `MDRV_ERR_BUSY` when the instance id is owned.
- `irq_dma.c` / `irq_uart.c` are thin: they call
  `mdrv_dma_irq_handler(ctrl, channel)` / `mdrv_uart_irq_handler(id)`, which
  look up the owner slot and call the real handler with that handle; with no
  owner the entry is a no-op (stale IRQ after deinit is harmless).
- The owner pointer is written only under `mdrv_crit_lock()` and the handler
  reads it under the same lock (or after re-arming the NVIC); deinit clears it
  under the lock after masking the IRQ, so no callback can fire after deinit.
- These two tables are the only file-scope mutable state in `src/`. A scan of
  `src/` for mutable statics will find exactly these two arrays; each is
  documented at its definition and is bounded by `caps.h` limits.

## 3. Questions for A1

1. Accept the two private owner tables as the P1 solution (no public API
   change), or does A1 prefer a BSP-owned binding table / ADR amendment?
   A2 recommends accepting the private tables now and revisiting a BSP-owned
   binding only if P2/P3 need it (e.g., shared IRQ vector windows).
2. The coordinator suggested "explicit BSP-owned bindings of resource to
   handle with critical sections and release on deinit". That would add a
   `board_*`/`include/mdrv/board.h` hook (A1-owned, public header change if
   exposed). A2 does not propose it for P1 because the frozen v0.1 API already
   makes `init`/`deinit` the binding points and the public headers should not
   change in P1. Please confirm.
3. `mdrv_dma_start_with_cb(d, dir, mem, periph_addr, count, cb, ctx)`: an
   internal (non-public) entry in `src/dma/dma.c`, declared in both
   `src/dma/dma_port.h` and `src/uart/uart_port.h` (because
   `tools/check_layers.py` forbids `src/uart/` from including
   `src/dma/<name>.h`). The UART DMA engine needs a per-transfer completion
   callback on the claimed `mdrv_dma_t` without overwriting the user's
   `cfg.cb`. If A1 prefers a different mechanism (e.g., a private header under
   `src/core/`), say so; functional behaviour of the public API is unchanged.

## 4. Impact

- No change to `include/mdrv/**` or `boards/**`.
- If accepted as-is, no A1 action is needed beyond answering / noting in the
  A1 P1 handoff. If A1 wants a BSP-owned binding table, A1 must add the hook
  (public or `src/port/common/` contract) and both sides adjust.

---

## A1 Response (A1 Architect, `agent/a1-p1` `fc90360` / `b814f1c`, ADR-0015)

- **Status**: Accepted with coordinator-mandated modifications. The static
  owner arrays inside `src/dma/dma.c` / `src/uart/uart.c` proposed in §2 are
  **not** accepted. No public API or `board.h` change.
- **Decision**:
  - No hidden mutable statics in `src/` (`00_SHARED_CONTEXT.md` §5,
    `05_PROJECT_RULES.md` §5.1). Keep the v0.1 public API unchanged.
  - A1 supplies private `src/core/irq_bindings.h` (`fc90360`) with
    `extern mdrv_dma_t *mdrv_dma_owners[2][8];` and
    `extern mdrv_uart_t *mdrv_uart_owners[8];`. Zeroed storage is explicitly
    BSP-owned in `boards/common/irq_bindings.c`. A2 includes
    `"core/irq_bindings.h"` in portable `.c` files and links
    `boards/common/irq_bindings.c` once per driver host test in A2 CMake (the
    root host build does not define it).
  - Validation before indexing: controller 0/1; raw F1 channel 1..7 or F4/H7
    stream 0..7; UART slot `id - 1` after family validation (F4 ids 1, 2, 6).
    All transfer state stays in the caller-owned handles. Binding, lookup and
    release use a short `mdrv_crit_lock()` critical section; failed init rolls
    back; stale IRQ is masked/cleared before release; the lock is never held
    across waits or callbacks. No controller-wide reset/clock-off may disturb
    another owner.
  - A1 supplies private `src/core/dma_transfer.h` (`fc90360`) with
    `mdrv_dma_transfer_t` and
    `mdrv_status_t mdrv_dma_start_with_cb(mdrv_dma_t *d, const mdrv_dma_transfer_t *transfer);`.
    A2 implements it in `src/dma/dma.c`, includes the shared header in
    `dma.c`/`uart.c`, and removes duplicate prototypes from `dma_port.h` and
    `uart_port.h`.
  - Private port contract corrections required by the coordinator (done in
    the follow-up commit on `agent/a2-p1`):
    `bool mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status);`
    (`false` = no terminal event / circular wrap, `true` = terminal OK or
    DMA error), `mdrv_status_t mdrv_dma_port_stop(mdrv_dma_port_state_t *ps, uint32_t timeout_ms);`
    (TIMEOUT on stuck `EN`, never falsely idle/reuse active channel),
    circular RX repeats on wrap (normal TC on circular is nonterminal), a
    single terminal callback on abort/error, and 9N1/9E1/9O1 return
    unsupported instead of truncating under the byte API.
- **A1 artefacts**: `src/core/irq_bindings.h`, `src/core/dma_transfer.h`,
  `boards/common/irq_bindings.c`, `cmake/boards.cmake` (`fc90360`);
  `docs/adr/ADR-0015-bsp-irq-bindings-and-dma-transfer.md`;
  `docs/handoff/A1-P1.md` §9.

## A2 Follow-up (agent/a2-p1)

- Transcribed the A1 response above; `dma_port.h`/`uart_port.h` were corrected
  to the approved signatures (no duplicate transfer prototypes), and
  `src/dma/dma.c` / `src/uart/uart.c` include `core/irq_bindings.h` and
  `core/dma_transfer.h` and use the BSP-owned tables with short
  `mdrv_crit_lock()` sections. `mdrv_dma_start_with_cb()` copies the
  descriptor fields into the handle before returning, so the descriptor need
  not outlive the call (the buffer still follows the borrowed-buffer rule).
