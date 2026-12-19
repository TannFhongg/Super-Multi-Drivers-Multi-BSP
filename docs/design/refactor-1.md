# Refactor #1 — end of P1 vertical slice (DMA + UART)

- **Status:** **Refactor #1 PASS (closed)** on 2026-12-20 (final re-review of
  read-only snapshot `review-queue12`, reflecting A1 `287543f` plus
  coordinator-reviewed A12 `e62dff2`, A2 `0691811` and A5 `4eac003`; see §8).
  Historical cross-review at `64d5e81` + `d0712ef` (**NOT accepted** at that
  time) is preserved verbatim below in §§1–7; its blockers are reconciled in
  §8. Coordinator verified the 18/18 WERROR Arm build matrix, ELF `nm` checks
  and 338-file source match (see §8.5); final P1 merge sign-off, REQ closure
  records, coverage re-baselining and CI/Linux gates remain pending, and
  hardware remains `UNTESTED-HW`.
- **Date:** 2026-12-19 (historical); updated 2026-12-20 (final re-review)
- **Owner:** A1 Architect (gatekeeper for Refactor #1/#2/#final)
- **Scope reviewed:** `include/`, `src/core/`, `src/dma/`, `src/uart/`,
  `src/port/f1|f4|h7/`, `boards/`, `examples/`, `tests/` (fake ports, shadow
  CMSIS, backend tests, models, driver tests, CMake), `cmake/`,
  `tools/coverage_check.py`, `docs/hw`, `docs/adr`.

## 1. Method

Per `01_AGENT_ARCHITECT.md` §5, Refactor #1 looks for:

1. duplication across `f1` / `f4` / `h7` backends that now reaches the rule of
   three;
2. opportunities to merge `v1` / `v2` IP backends (F1/F4 share USART/SPI/I2C v1;
   H7 uses v2);
3. public API v0.1 inconsistencies observed against driver/hw documentation;
4. technical debt and follow-up plan.

No behaviour-changing refactor is committed in this pass: the P1 driver code
that would justify shared helpers (DMA/UART backends and IRQ glue) belongs to
A2 and is under fix; P0 BSP/clock behaviour must not regress while P1 is
`UNTESTED-HW`. A1's commits in this phase are contract/Doxygen clarifications
and documentation only, with no public signature/ABI change.

## 2. Duplication across families (`f1` / `f4` / `h7`)

| Area | Duplication now | Assessment / action |
|---|---|---|
| `boards/*/board.c` bounded spin helper | `spin_until_masked_eq()` is copied in all three board files (3 copies) | Rule-of-three threshold reached. Candidate for a small helper in `src/port/common/reg.h` or `src/core/` once characterization tests cover the clock-fallback paths. Deferred to Refactor #2 (P2) because it touches P0 boot timing and would need host clock probes re-run. |
| `boards/*/board.c` DMA range check | `board_dma_addr_ok()` repeats the NULL/wrap/range skeleton in three files; H7 adds 32-byte alignment and AXI/SRAM windows | The skeleton is 8 lines; a shared range helper would save little and H7's rule is intentionally different (ADR-0004). Keep; revisit if a fourth board is added (P4 porting guide). |
| `boards/*/startup.c` vector tables | Three near-identical vector tables with weak aliases | Generated-table option is P4 porting-guide work; changing now would churn P0 boot code with no behaviour benefit. Keep. |
| CMake P1 source selection | `MDRV_DRIVER_SOURCES` currently lists DMA/UART file patterns in one CMake function | Not yet 3-way duplicated; extend the same function for SPI/I2C/CAN in P2/P3, then consider a data table if the branches grow. |
| `src/port/common/{reg,rcc_periph,nvic,cache}.h` | Single shared copy, no family copies | Good; A2 owns and already covers F1/F4/H7. |

## 3. v1 / v2 merge opportunities (reviewed on actual A2 code)

- **USART v1 F1 vs F4 duplication (mandatory Refactor #1 item)**: `src/port/f1/uart_v1.c`
  and `src/port/f4/uart_v1.c` are both 266 lines and differ only by ~40 lines
  (instance base/rcc/irqn tables and the `OVER8` guard). The IP-version rule
  (ADR-0002) requires one shared USART v1 register body with a per-family
  instance table (or a single shared body compiled per family). Also
  `src/port/f1/irq_uart.c` and `f4/irq_uart.c` are identical apart from the
  instance list (F1: USART1-3, F4: USART1/2/6). Tracked in
  `REQ-ARCH-DRV-003` §2.1.1; A2 must refactor before P1 acceptance.
- **DMA stream body F4 vs H7**: `src/port/f4/dma_f4.c` (357 lines) and
  `src/port/h7/dma_h7.c` (367 lines) duplicate stream address math, flag
  shift/clear, stop, IRQ disable/ack and `cr_value` base bits; only CHSEL vs
  DMAMUX/TRBUFF, cache and MEM2MEM-DMA1 checks differ. Rule of three not yet
  reached (two copies) but the copies already diverge; plan extraction in
  Refactor #2 or when a third stream backend appears. `f4/irq_dma.c` and
  `h7/irq_dma.c` are byte-identical and the H7 header comment wrongly says
  "F4 ... RM0383" (REQ-ARCH-DRV-003 §2.3).
- **USART v1 vs v2**: `uart_v1.c` and `uart_v2.c` share the baud math in
  `src/uart/uart.c` (ADR-0013) and differ appropriately in register access;
  the defects are in the format bit encoding (`M`/`M0`/`M1`), not in the
  split. No merge is requested beyond v1 F1/F4 unification.
- **IRQ glue**: `irq_dma.c`/`irq_uart.c` bodies are thin calls into
  `mdrv_dma_irq_handler()` / `mdrv_uart_irq_handler()`; the only duplication
  is the per-family vector list (acceptable, but F1/F4 UART glue can be
  table-driven).
- **`mdrv_dma_port_map_uart()`** exists in all three `dma_map_*.c` files but
  is not called by portable code; either use it for UART DMA route/width
  validation (required for coordinator scenario 7) or remove it.

## 3a. Driver and contract defects found in cross-review (P1 not accepted)

Coordinator-reproduced scenarios (all confirmed in `64d5e81` source):

1. `mdrv_dma_wait(MDRV_TIMEOUT_FOREVER)` returns TIMEOUT on poll 1
   (`src/dma/dma.c:517-519`; condition must be `timeout_ms != FOREVER && expired`).
2. `DMA_CIRC_BIT` is written into `DESC` byte 0 (colliding with controller
   field) but read from `FLAGS`; circular init/deinit/re-init leaks the owner
   slot (`BUSY`).
3. `desc_get(DMA_DESC_WIDTH_POS)` masks 0xFF, folding priority into width:
   8×WIDTH_32 + PRIO_HIGH cleans/invalidates 8 bytes instead of 32. Recheck
   buffer bounds/alignment, RX invalidate and MEM2MEM source validation/cache.
4. UART TX busy/premature TC and stale replay: `tx_isr()` clears `F_TX_ACTIVE`
   before TC; `tx_dma_done()` clears `F_TX_DMA` but leaves `F_TX_ACTIVE` set so
   TC IRQ replays `txbuf/txpos`.
5. TX completion calls `irq_enable(false)` unconditionally, masking concurrent
   RX/ring on the shared NVIC line.
6. RX error byte (FE) in async active buffer stays busy; error-without-RXNE is
   dropped by `rx_isr()`; blocking IRQ-mode RX returns TIMEOUT; double-callback
   race possible.
7. Per-direction DMA flags (`dma_set(true,false)` / `(false,true)` /
   `(false,false)`) clobber the opposite direction; global `F_ABORTING`
   suppresses the other direction's callback; `uart_force_stop()` ignores
   failed `mdrv_dma_abort()` (stuck EN); route/width/buffer size not validated.
8. F4 `UART6` rejected with ARG because `uart_id_slot()` compares sparse id 6
   with `MDRV_UART_MAX_INSTANCES` (3) instead of the 8-slot table capacity.
9. `-DMDRV_ENABLE_DMA=0 -Werror`: unused `dma_used` (`uart_internal.h:142`).
10. Real register backends have no tests (`mdrv_add_backend_test` available
    from A3 `4f5c733`).
11. F1/F4 v1 `8E1/8O1` must set `M=1`; H7 v2 `M[1:0]` swapped (`8E/O` needs
    `M0`, `7E/O` needs `00`, `7N1` `M1`); data masks for 7-bit RX/TX wrong
    (`& 0x1FFU`); wrong `RM0383 §27.6.4` comment.
12. F4/H7 `FCR.DMDIS=1` enables FIFO mode (direct mode is `DMDIS=0`, reset
    `0x21`); code/docs say the inverse. Also bounded `EN=0` before
    reprogramming missing in `port_init`/`port_start`; controller clock never
    gated (stale `mdrv_dma_port_release_clock()` reference in `dma_port.h`);
    UART backend init does not enable NVIC after contract says it does.
13. ADR-0015 ordering violated: DMA/UART clear owner slot before
    `port_deinit()`/masking IRQ; stale `ps` snapshots overwrite ISR updates in
    `dma.c:504-520,583-585` and UART port calls.
14. `examples/dma_mem2mem/main.c` depends on UART, breaking
    `MDRV_ENABLE_UART=OFF` (coordinator: keep LED-only target); `uart_echo`
    remains UART-gated. Also mojibake in first-line comments of
    `dma_{f1,f4,h7}.c`.

All items are filed in `REQ-ARCH-DRV-003`; A1 has fixed its own owned parts
(clarified `src/core/irq_bindings.h` release/init ordering, `src/core/dma_transfer.h`
descriptor lifetime, and `include/mdrv/dma.h`/`uart.h`/`types.h` Doxygen for
bounded EN=0 wait and shared controller clock ownership, without API signature
changes).

**Contract correction on abort/deinit/stop timeout (coordinator review):**
- A **successful `abort`** stops the transfer, emits `ABORTED` exactly once
  for the accepted active async transfer, and keeps the handle initialised
  with the owner slot and shared controller clock held for reuse; only a
  **successful `deinit`** (after hardware quiesced: IRQ masked/cleared, EN=0
  observed) or a **failed-init rollback** (rolling back only the new slot that
  the failed init claimed; no callback) releases the slot and, if last owner,
  gates the controller clock.
- A rejected `start` (`ARG/STATE/BUSY/UNSUPPORTED`) leaves any in-flight
  transfer untouched; a failed hardware start on a non-busy handle rolls back
  to idle with no callback; a stuck-EN timeout during **init** rolls back the
  new slot (not initialised, no callback); a stuck EN (`MDRV_ERR_TIMEOUT`)
  during start/stop is never reported idle and never re-programmed, with the
  claim/clock retained.
- On stop timeout (`abort`/`deinit` cannot observe EN=0 within the bounded
  wait): return `MDRV_ERR_TIMEOUT`, emit **no** `ABORTED` yet, retain the
  claim, clock and buffer/ctx (hardware may still touch the buffer), keep the
  handle busy. A later bounded retry that observes EN=0 releases the buffer
  for reuse (only at EN=0) and emits `ABORTED` **exactly once** for the
  accepted active async transfer; then (a) an **abort retry** keeps the handle
  initialised and the slot/clock held, while (b) a **deinit retry** releases
  the slot, gates the clock if last owner and clears the handle. Blocking
  operations, failed init/start rollback, zero-length and idle abort never
  emit a callback. Never signal safe buffer reuse before EN actually clears.
- These rules are recorded in `include/mdrv/dma.h`, `include/mdrv/uart.h`,
  `include/mdrv/types.h`, `src/core/irq_bindings.h`, `src/core/dma_transfer.h`,
  ADR-0003, ADR-0015 (items 7-10), `docs/design/api-guidelines.md`,
  `docs/design/refactor-1.md` and `REQ-ARCH-DRV-003` §2.5 (for A2 to align
  implementation and tests). No public signature/ABI change.

## 3b. API v0.1 contract review against actual A2/A3 usage

- No public header signature/ABI was changed by A2 or A3; `include/mdrv/**`
  diff vs base is empty. A1 clarified `include/mdrv/dma.h`/`uart.h`/`types.h`
  Doxygen only (`1a9a5ca` and coordinator correction `1e13b5a`). Examples use
  public API only; `_Static_assert` handle-size checks exist in
  `dma.c`/`uart_internal.h` and ABI defaults tests pass F1/F4/H7 in C11 and
  C++17 (all 6 ABI targets pass inside the 45/48 CTest run; only the
  `test_port_backend_*` targets fail).
- Contract observations for A2 from actual usage:
  - `mdrv_dma_start` MEM2MEM direction matches the header (example puts source
    in `periph_addr`, destination in `mem`); no header change needed.
  - `mdrv_dma_start_with_cb` copies the descriptor before returning (good;
    A1 clarified the header wording in `64c7d32`) — ensure no later use of the
    `transfer` pointer and validate `periph_addr`/MEM2MEM source buffer.
  - `mdrv_uart_init` must enable NVIC per contract (backend deficit above).
  - `uart_id_slot` sparse-id validation bug is a portability trap for future
    SPI/I2C/CAN drivers: validate against the enumerator and slot capacity,
    never `MDRV_*_MAX_INSTANCES` (caps.h already warns).
  - `mdrv_dma_port_map_uart` should validate the claimed DMA handle's
    route/width matches the UART (DMA width must be 8-bit; buffer length must
    not exceed configured count or overrun memory).
  - Documentation `docs/hw/timing-uart.md`, `register-notes.md`,
    `capability-matrix.md` must be corrected alongside the F1/F4/H7 format,
    DMDIS and NVIC fixes.

## 3c. A3 P1 review summary (read-only)

- Shadow CMSIS register fakes (`tests/mocks/regs/shadow/`), UART model &
  golden vectors (38 UART + 9 DMA, `gen_uart_vectors.py --check` OK),
  `mdrv_add_backend_test` helper, coverage collector/gate are sound and were
  verified in a fresh isolated overlay (`c18ff53` + `64d5e81` + `d0712ef`):
  6/6 presets, 0 warnings, **45/48 CTest** with the 3 real-backend targets
  failing (`test_port_backend_f1` 19/3, `_f4` 19/4, `_h7` 17/6 — parity,
  NVIC, DMDIS; see §3a/§3b), portable P1 95.5 % line (997/1044) / 80.69 %
  branch (468/580), **port 86.97 % line (1148/1320) / 87.69 % branch
  (620/707)**, baud math 100 % branches. An earlier 45-test run did not include
  the backend targets and quoted port 100 % from a smaller coverage set; those
  numbers are superseded. Fake-port tests hide backend defects because fakes
  accumulate port status differently; the backend tests surface them and must
  pass before P1 acceptance.
- A3 `REQ-QA-ARCH-005` (`dma_mem2mem` gating) is answered by A1 in
  `docs/requests/REQ-ARCH-QA-002.md`: keep DMA target when `MDRV_ENABLE_DMA`
  is ON and have A2 make the example UART-independent (LED-only when UART
  off) per coordinator direction; no CMake gating change.
- Quality gaps remain local environment limits: `host-test-asan` cannot link
  on MSYS2 (`-lasan`/`-lubsan` absent); clang-tidy/cppcheck/gcovr/doxygen not
  run; `ci/coverage-baseline.json` still only has `src/core` module entries
  and must be re-baselined after P1 driver acceptance.

## 3d. H7 memory/cache and BSP routing review

- H7 `.dma_buffer` in linker script `SRAM_DMA` at 0x30000000 (128 KB), MPU
  region 0 non-cacheable in `board_init()` (unchanged from P0), `board_dma_addr_ok`
  requires 32-byte alignment and AXI SRAM or D2 SRAM1/2/3 (DTCM/ITCM/SRAM4
  rejected). `dma_h7.c` routes cache clean/invalidate via `cache.h`;
  H7 D-cache is still not enabled by the BSP in P1 (documented in
  `clock-tree-h743vit6.md` §5, remains `UNTESTED-HW`).
- BSP pinmux: H743 UART4/5/8 entries added in P1 (`a91642e`); DevEBox schematic
  routing remains open (OQ-21); P1 UART/DMA examples remain `UNTESTED-HW`.
- `boards/common/irq_bindings.c` compiles with `-ffunction-sections -fdata-sections`;
  unused owner tables are discarded (verified with feature-off builds) and both
  tables appear once (`B`) in driver example ELFs.

## 3e. Feature-matrix and build review (overlay `64d5e81`)

- 6/6 presets build with `-DMDRV_WERROR=ON` (7 driver sources selected per
  board, examples built, 0 warnings).
- `MDRV_ENABLE_IRQ_HANDLERS=OFF`: builds clean, 5 driver sources, vectors
  remain weak `W` (`USART1_IRQHandler`, `DMA1_Channel1_IRQHandler`).
- Both off (`MDRV_ENABLE_DMA=OFF -DMDRV_ENABLE_UART=OFF`): builds clean,
  weak vectors. Verified on the fresh `c18ff53`+`64d5e81`+`d0712ef` overlay
  with exact BluePill preset flags: Debug blink 2256/16/1040 (FLASH 2272 B),
  Release blink 1912/16/1040 (FLASH 1932 B) — identical to the A1-only
  `bluepill-debug`/`bluepill-release` builds with the same flags. (Earlier
  "2272 B FLASH / 1056 B RAM identical to P0" mixed debug/release and RAM
  accounting; corrected.)
- `MDRV_ENABLE_UART=OFF` (DMA only): **fails at link** because
  `examples/dma_mem2mem/main.c` calls `mdrv_uart_*` (coordinator: A2 keeps
  example buildable without UART, LED-only; retain target).
- `MDRV_ENABLE_DMA=OFF` (UART only): **fails compile** `uart_internal.h:142`
  unused `dma_used` (`-Werror`), A2 fix under REQ-QA-DRV-003 §3.9.
- Symbol strength F1/F4/H7: strong `T` handlers in vector table (objdump vector
  entries verified for USART1-3/DMA1 channels on F1; F4 USART1/6, DMA1/2
  streams; H7 USART1/UART8, DMA1/2 streams); `check_symbols.py` clean (6
  artifacts per Release build); owner tables `B` once each.
- Release sizes at `64d5e81`: BluePill blink 3824 B / dma_mem2mem 12812 B /
  uart_echo 10212 B; BlackPill 4572 / 13708 / 11200 B; H743 5648 / 15092 /
  12528 B. All well under budgets; H743 SRAM_DMA 64 B in dma_mem2mem (two
  32 B `.dma_buffer` objects), DTCM ~1.1 KB.

## 3f. Refactor #1 decision

- **Historical decision at `64d5e81` (superseded by §8):** Refactor #1 was
  **not closed** at `64d5e81`: mandatory USART v1 F1/F4 body unification was
  required, and the §3a defects had to be fixed and re-reviewed. (The parenthetical
  note mentioning F1/F4 UART IRQ glue conflicted with §3, which already assessed
  thin per-family vector lists as acceptable.)
- **Current decision (2026-12-20, snapshot `review-queue12`):** **Refactor #1
  PASS (closed).** The mandatory USART v1 F1/F4 body unification is implemented
  via `src/port/common/uart_v1_common.h` with thin family wrappers (§8.2); thin
  per-family `irq_uart.c` vector lists are accepted per §3 with no table-driven
  indirection required (§8.3); every §3a defect is resolved and backed by
  passing tests in `hostres.log` (§8.1); `mdrv_dma_deferred_tick()` matches the
  `dma_port.h` and `core/irq_bindings.h` contracts (§8.4). Refactor #2 (P2)
  retains `spin_until_masked_eq` unification, DMA F4/H7 stream skeleton
  extraction if still duplicated, and CMake source-selection table scaling if
  SPI/I2C/CAN branches grow.

## 4. API v0.1 contract review against current driver/hw usage

The public API is frozen at v0.1.0 (ADR-0008 accepted; no signature changes in
P1 so far). Findings from the P1 review of headers against A2's accepted
`REQ-DRV-ARCH-001/002` answers and hardware notes:

1. **UART baud/oversampling (resolved this phase)**: `mdrv_uart_init` Doxygen
   did not state the oversampling/error rule. ADR-0013 now fixes OVER16-only
   and the exact <= 2 % error bound; `include/mdrv/uart.h` documents it. No
   signature change. A2 to align `docs/hw/open-questions.md` (OQ-10/11).
2. **`mdrv_dma_start` MEM2MEM address direction**: the header says
   `periph_addr` is the memory source for MEM2MEM while `mem` is the DMA
   buffer/destination, but this is easy to misread. Verify against A2's
   `examples/dma_mem2mem/main.c`; if ambiguous, A1 will clarify only the
   Doxygen text (no ABI change).
3. **DMA `mdrv_dma_t` per direction**: consistent with ADR-0003/0004 and
   `REQ-DRV-ARCH-001` §3.4; A2 driver must not rewrite `channel`/`request`.
4. **`*_MAX_INSTANCES` vs instance ids**: the generated `caps.h` note is
   present; A2 drivers must validate by enumerator (e.g. F4 `MDRV_UART6` id 6
   with MAX_INSTANCES 3).
5. **Error precedence / `timeout_ms == 0` / abort / zero-length** remain as
   specified in ADR-0003; runtime verification is deferred to the A2/A3 P1
   test suite review.
6. **Private port headers** (`src/dma/dma_port.h`, `src/uart/uart_port.h`) are
   not public API; A1 will review their include purity and
   `_Static_assert(sizeof(port_state) <= sizeof(priv))` when committed.

## 5. Technical debt and plan

| # | Debt | Owner | Plan / trigger |
|---|---|---|---|
| R1 | P1 driver defects (coordinator 8 scenarios + QA REQ-QA-DRV-003 + A1 REQ-ARCH-DRV-003) at A2 `64d5e81` | A2 | A2 fixing with regression tests; A1 re-review required before P1 acceptance. |
| R2 | USART v1 F1/F4 body duplication; F1/F4 UART IRQ glue; DMA F4/H7 skeleton | A2 | Mandatory Refactor #1 for USART v1; DMA extraction in Refactor #2 or on third backend. |
| R3 | Three copies of `spin_until_masked_eq()` in board BSP | A1 | Refactor #2 (P2): extract helper after host clock-probe characterization; no behaviour change. |
| R4 | `REQ-ARCH-DRV-002` open (A2 confirmation of map file names, examples CMake entry) | A2/A1 | File names matched actual A2 delivery (`dma_<fam>.c`, `dma_map_<fam>.c`, `uart_v1/v2.c`, `irq_*.c`, examples without `examples/CMakeLists.txt`); A2 to confirm and close. |
| R5 | DevEBox H743 schematic (HSE value, LED, USART1 PA9/PA10 routing/USB-UART bridge) unverified in-repo | A2/A1 | A2 updated OQ-21 (open, UNTESTED-HW); A1 updates ADR-0010 if facts differ. P1 UART remains `UNTESTED-HW`. |
| R6 | `host-test-asan` cannot configure on local Windows MSYS2 GCC; clang-tidy/cppcheck/gcovr absent locally | A3 | Existing P0 environment gap; CI/Linux container must cover. Not a code issue. |
| R7 | CMake example auto-wiring only covers DMA/UART | A1 | Extend for SPI/I2C/CAN in P2/P3 using the same rule; keep A2 `examples/CMakeLists.txt` override. |
| R8 | `dma_port.h` stale `mdrv_dma_port_release_clock()` reference; shared DMA clock ownership and bounded EN=0 contract not documented consistently | A2/A1 | A1 clarified `dma.h` Doxygen (`1a9a5ca`) and `irq_bindings.h`/`dma_transfer.h` (`64c7d32`); A2 fixes private contract + backends (`REQ-ARCH-DRV-003` §2.1.3, §2.3). |
| R9 | `coverage-baseline.json` only has `src/core` module entries; P1 driver modules need re-baseline after acceptance | A3 | Re-baseline with real P1 numbers after A2 fixes and backend tests; ratchet from 95.5 % line / 80.69 % branch. |
| R10 | No real register-backend tests in `tests/unit/drivers/CMakeLists.txt` | A2 | Wire `mdrv_add_backend_test` (A3 `4f5c733`) for F1/F4/H7 backends before acceptance. |
| R11 | `examples/dma_mem2mem/main.c` UART dependency; `MDRV_ENABLE_DMA=0` unused variable; mojibake first-line comments in `dma_*.c` | A2 | A2 fix per coordinator + REQ-ARCH-DRV-003; A1 retains DMA target and verified CMake wiring. |

## 6. Cross-review checklist for the deferred follow-up

When `agent/a2-p1` and `agent/a3-p1` have commits:

1. overlay each branch in an isolated scratch copy and build all six presets
   with `-DMDRV_WERROR=ON` plus feature-disabled presets;
2. verify ELF symbols: strong `USART*_IRQHandler`, `DMA*_IRQHandler` as `T` and
   vector table entries pointing at them; weak `W` only for disabled/absent
   handlers;
3. inspect `src/port/f1/uart_v1.c` vs `src/port/f4/uart_v1.c` for duplicated
   v1 bodies and `dma_*` backends for repeated disable/clear sequences;
4. confirm public-header usage (no private includes in examples; no `src/`
   mutation of `channel`/`request`; `_Static_assert` handle sizes);
5. run `check_layers.py`, `check_forbidden.py`, `check_complexity.py`,
   `check_analyzed_files.py` (4 DBs), `check_symbols.py`, `size_report.py`,
   `ctest` and coverage; record size/coverage deltas here;
6. update `docs/handoff/A1-P1.md`, `CHANGELOG.md` and this file with the
   reviewed commits.

## 7. Current metrics (fresh overlay A1 `c18ff53` + A2 `64d5e81` + A3 `d0712ef`)

- `check_complexity.py --backend auto`: 0 violations, 375 functions analyzed.
- `check_layers.py` / `check_forbidden.py` / `check_suppressions.py`: 0 violations
  (1 tracked suppression); `check_docs_links.py`: 0 broken links;
  `check_analyzed_files.py` (4 DBs): 33 source files covered.
- Six firmware presets build with `-DMDRV_WERROR=ON`, 0 warnings; Release sizes
  (blink / dma_mem2mem / uart_echo): BluePill 3824/12812/10212 B, BlackPill
  4572/13708/11200 B, H743 5648/15092/12528 B (FLASH text+data).
- Host tests: **45/48 CTest pass** (C11 + C++17, `-Werror`); the 3 failures are
  `test_port_backend_f1` (19 pass/3 fail), `_f4` (19/4), `_h7` (17/6) — real
  backend assertions for parity `M` bits, NVIC enable on UART init and
  `FCR.DMDIS` direct mode. Coverage preset: 45/48, portable P1 95.5 % line
  (997/1044) / 80.69 % branch (468/580), port 86.97 % line (1148/1320) /
  87.69 % branch (620/707), baud math 100 % branches. `collect_gcov`: 94
  `.gcno`, 27 src files, 317 functions. (An earlier 45-test run without
  backend targets and its 100 % port figure are superseded and must not be
  quoted for `d0712ef`.)
- `gen_uart_vectors.py --check`: OK (38 UART, 9 DMA vectors).
- Public header checks C11 + C++17 (F1/F4/H7) PASS; negative compile 5/5 PASS;
  `check_symbols.py` clean for 6 Release artifacts per board.
- A1-only tree (without A2/A3 overlay): 6/6 presets, 15/15 CTest,
  `quality_gate --preset ci` 37/37 at `9359799`. A1 follow-up commits
  `64c7d32` (private header contract docs), `1a9a5ca` (`dma.h` Doxygen),
  `c0a8606` (review/REQs) and the coordinator contract-correction commit `1e13b5a`
  (`dma.h`/`uart.h`/`types.h`/`spi.h`/`i2c.h`/core headers/ADR-0003/ADR-0015/api-guidelines)
  pass `check_headers` (C11 + C++17) and host tests on the A1 tree.

## 8. Final Refactor #1 re-review and closure (2026-12-20, snapshot `review-queue12`)

- **Verdict:** **Refactor #1 PASS (closed).** No Refactor #1 blockers remain.
- **Evidence base:** Read-only coordinator-verified snapshot `review-queue12`
  (incorporating accepted A1 `287543f` / `25faa42`, plus coordinator-reviewed
  A12 `e62dff2`, A2 `0691811` and A5 `4eac003` per coordinator brief; A1 did not
  inspect those peer git commit objects directly and did not rebuild or edit
  firmware/tests). Targeted inspection covered only `hostres.log`, `covres.log`,
  `build/host-test-coverage/coverage.md`, snapshot `*-build.log`, and the
  assigned files/functions cited below.

### 8.1 Reconciliation of §3a findings against `hostres.log`

All 14 items from §3a are **RESOLVED** in `review-queue12`:

| # | §3a finding (at `64d5e81`) | Status | Evidence in `hostres.log` / snapshot |
|---|---|---|---|
| 1 | `mdrv_dma_wait(MDRV_TIMEOUT_FOREVER)` premature TIMEOUT | RESOLVED | `test_driver_dma_core_{f1,f4,h7}`: `dma_wait_forever_delayed_tc`, `dma_wait_bounded_then_late_tc` |
| 2 | `DMA_CIRC_BIT` collision / circular owner leak | RESOLVED | `test_driver_dma_core_{f1,f4,h7}`: `dma_circular_init_deinit_reinit`, `dma_circular_rx_wrap_and_abort`, `dma_circular_rejects_mem2mem` |
| 3 | Width/priority decode, cache lengths, bounds, MEM2MEM | RESOLVED | `test_driver_dma_core_{f1,f4,h7}`: `dma_width32_prio_high_cache_lengths`, `dma_width16_all_priorities_cache_length`, `dma_width_priority_buffer_bounds`, `dma_mem2mem_start_and_cache`; `_f4`: `dma_mem2mem_f4_dma1_unsupported` |
| 4 | UART TX busy/premature TC and stale replay | RESOLVED | `test_driver_uart_core_{f1,f4,h7}`: `uart_irq_delayed_tc_keeps_tx_busy`, `uart_dma_tx_delayed_tc_no_replay`, `uart_irq_tx_completion_does_not_consume_rx` |
| 5 | TX completion masks shared NVIC / concurrent RX | RESOLVED | `test_driver_uart_core_{f1,f4,h7}`: `uart_irq_duplex_preserves_rx_irq`, `uart_dma_duplex_preserves_both_directions` |
| 6 | RX error termination, error-without-RXNE, blocking RX | RESOLVED | `test_driver_uart_core_{f1,f4,h7}`: `uart_irq_rx_error_terminates`, `uart_irq_rx_error_without_rxne`, `uart_irq_rx_error_blocking_read` |
| 7 | Per-dir DMA flags, staggered abort, stop/start timeout, route/width validation | RESOLVED | `test_driver_uart_core_{f1,f4,h7}`: `uart_dma_duplex_preserves_both_directions`, `uart_dma_staggered_abort_per_direction`, `uart_dma_abort_stop_timeout_retry`, `uart_dma_deinit_stop_timeout_retry`, `uart_dma_tx_start_timeout_retains_claim`, `uart_dma_rx_start_timeout_retains_claim`, `uart_dma_stuck_start_parallel_stop_timeout`, `uart_dma_route_and_width_validation`; `src/dma/dma.c:36-70` implements `mdrv_dma_check_uart_route()` (width 8-bit + ctrl/ch/req via `mdrv_dma_port_map_uart()`), called from `src/uart/uart.c:130,136` |
| 8 | F4 `UART6` sparse id rejected | RESOLVED | `test_port_backend_f4`: `uart6_sparse_id`; `test_driver_uart_core_{f1,f4,h7}`: `uart_f4_sparse_id_uart6`, `uart_family_instances` |
| 9 | `-DMDRV_ENABLE_DMA=0 -Werror` unused `dma_used` | RESOLVED | Snapshot `{bluepill,blackpill,h743}-off-build.log` (3 driver sources, `blink` + `uart_echo`): 0 warnings, 0 errors |
| 10 | Real register backends untested | RESOLVED | `test_port_backend_f1` (22/22), `_f4` (23/23), `_h7` (23/23); `test_driver_backend_dma_f1` (10/10), `_f4` (11/11), `_h7` (12/12); `test_driver_backend_uart_{f1,f4,h7}` (3/3 each); `test_driver_dma_deferred_{f1,f4,h7}` (8/8 each) |
| 11 | F1/F4 `8E1/8O1` `M=1`; H7 `M[1:0]`; 7-bit masks; RM comment | RESOLVED | `test_port_backend_{f1,f4,h7}`: `format_8N1/8E1/8O1/8N2/7N1/7E1/7O1/9N1/9E1/9O1`; `test_driver_backend_uart_{f1,f4,h7}`: `uart_tx_data_mask_formats`; `src/port/common/uart_v1_common.h` sets `USART_CR1_M` for `8E1/8O1`, masks DR with `0x7F`/`0xFF`, and cites `RM0383 Rev 4 §19.6.4` |
| 12 | `FCR.DMDIS`, bounded `EN=0`, clock release, UART NVIC enable | RESOLVED | `test_port_backend_{f4,h7}`: `dma_fcr_direct_mode`; `test_port_backend_{f1,f4,h7}`: `dma_init_deinit_and_reinit`, `dma_stop_en_clear_bounded`, `uart_init_nvic_enable`; `test_driver_backend_dma_{f1,f4,h7}`: `dma_init_en_wait_bounded`, `dma_init_en_timeout`, `dma_start_en_wait_bounded`, `dma_start_en_timeout`, `dma_irq_disable_and_deinit_cleanup`, `dma_stop_timeout_irq_cleanup`, `dma_clock_release_hook`, `dma_shared_controller_isolation` (`dma_fcr_mode_after_start` on F4/H7, `dma_h7_trbuff_request_lines` on H7); `test_driver_backend_uart_{f1,f4,h7}`: `uart_init_enables_nvic_per_instance`; `test_driver_dma_core_{f1,f4,h7}`: `dma_clock_release_two_owners`; `dma_port.h` declares `mdrv_dma_port_clock_release()` (stale `release_clock` name gone) |
| 13 | ADR-0015 ordering, init rollback, rejected start, stop-timeout retry, stale `ps` | RESOLVED | `test_driver_dma_core_{f1,f4,h7}`: `dma_init_failure_rollback`, `dma_start_rejected_while_active_untouched`, `dma_stop_timeout_abort_retry`, `dma_stop_timeout_deinit_retry`, `dma_stop_timeout_owner_claim_and_xfer_ctx`, `dma_clock_release_two_owners`; `test_driver_uart_core_{f1,f4,h7}`: `uart_dma_abort_stop_timeout_retry`, `uart_dma_deinit_stop_timeout_retry`, `uart_dma_tx_start_timeout_retains_claim`, `uart_dma_rx_start_timeout_retains_claim`, `uart_dma_stuck_start_parallel_stop_timeout`; `test_driver_dma_deferred_{f1,f4,h7}`: all 8 tests (`deferred_async_te_no_early_exactly_once`, `deferred_async_tc_complete_once`, `deferred_abort_after_en_clear_cancels`, `deferred_abort_stuck_then_retry`, `deferred_deinit_cancels`, `deferred_reuse_no_stale`, `deferred_unrelated_owner`, `deferred_tick_noop_and_spurious`) |
| 14 | `dma_mem2mem` UART dep; mojibake in `dma_*.c`; H7 `irq_dma.c` comment | RESOLVED | `examples/dma_mem2mem/main.c` gates UART reporting on `EX_UART_REPORT` (`MDRV_ENABLE_UART`); `{bluepill,blackpill,h743}-dmaonly-build.log` (4 driver sources, `blink` + `dma_mem2mem`) pass with 0 warnings/errors; `dma_{f1,f4,h7}.c` lines 1–3 are clean ASCII; `src/port/h7/irq_dma.c` header cites `H7 DMA1/DMA2 stream interrupt vectors (RM0433 §15 DMA ...)` |

### 8.2 Shared USART v1 body and F1/F4 wrappers (mandatory item)

- **Verified:** `src/port/common/uart_v1_common.h` (343 lines) owns the single
  USART v1 register body with 15 `static inline` entry points: `uart_v1_id_valid`,
  `uart_v1_format_supported`, `uart_v1_clock_hz`, `uart_v1_init`,
  `uart_v1_deinit`, `uart_v1_irq_enable`, `uart_v1_tx_irq_set`,
  `uart_v1_rx_irq_set`, `uart_v1_dma_set`, `uart_v1_status`, `uart_v1_rx_get`,
  `uart_v1_tx_put`, `uart_v1_clear_flags`, `uart_v1_dma_addr`,
  `uart_v1_wait_poll`.
- `src/port/f1/uart_v1.c` (99 lines) and `src/port/f4/uart_v1.c` (100 lines)
  contain only the family `OVER8` compile-time guard (`#ifdef` vs
  `#if !defined`), the `k_uart_v1_instances[]` table (F1: USART1–3; F4:
  USART1/2/6), `k_uart_v1_table`, `_Static_assert(UART_V1_PS_WORDS <=
  MDRV_UART_PORT_STATE_WORDS, ...)`, and 15 one-line `mdrv_uart_port_*`
  wrappers forwarding to `uart_v1_*`. No duplicated register logic remains.
- Coverage in `coverage.md`: `uart_v1_common.h` 147/149 (98.66%) lines and
  89/94 (94.68%) branches; `f1/uart_v1.c` and `f4/uart_v1.c` 35/38 (92.11%)
  lines each (0 branches).

### 8.3 Thin `irq_uart.c` vector lists (§3 vs §3f reconciliation)

- `src/port/f1/irq_uart.c` (20 lines) and `src/port/f4/irq_uart.c` (20 lines)
  are thin one-line vector forwarders to `mdrv_uart_irq_handler()` guarded by
  `MDRV_UART_DEFINE_IRQ_HANDLERS` (F1: `USART1..3_IRQHandler`; F4:
  `USART1/2/6_IRQHandler`); `src/port/h7/irq_uart.c` lists the 8 H7 vectors.
- Per §3, per-family vector symbol lists are acceptable because Cortex-M
  startup tables bind distinct `*_IRQHandler` symbols directly to constant
  instance IDs. The contradiction in the earlier §3f summary is resolved: no
  further refactoring of `irq_uart.c` is required for Refactor #1.

### 8.4 Deferred DMA tick contract (`dma_port.h` vs `dma_deferred_tick_impl`)

- **Verified consistent (no blocking mismatch):**
  - `src/dma/dma.c:525-531` defines `mdrv_dma_deferred_tick()` (declared in
    `src/core/irq_bindings.h:107`), delegating to `dma_deferred_tick_impl()`
    (`src/dma/dma_internal.h:428-446`) under `#if MDRV_ENABLE_DMA`.
  - `dma_deferred_tick_impl()` matches `src/dma/dma_port.h`
    (`mdrv_dma_port_irq_ack` docstring) and `src/core/irq_bindings.h`:
    - walks only RAM `mdrv_dma_owners[ci][si]` pointers and header flags
      (`hdr_is_init && ACTIVE && hdr_is_deferred`) under short
      `mdrv_crit_lock()` (never scans hardware registers of idle channels);
    - invokes `mdrv_dma_port_irq_ack()` only for flagged deferred handles, at
      most once per slot per tick (`n < total`), bounded by
      `DMA_DEFER_TICK_BUDGET = 4U`;
    - rotates `start = mdrv_tick_now_ms() % total` (`total =
      MDRV_DMA_MAX_CONTROLLERS * 8U`) with no mutable static cursor;
    - clears `DMA_DEFER_BIT` on abort/deinit (`dma.c:194,226`), start
      (`dma.c:366`), failed-start rollback (`dma_internal.h:271`), and
      terminal commit (`dma_internal.h:309`).
  - All three backends (`dma_f1.c`, `dma_f4.c`, `dma_h7.c`) return `false`
    with `*out_status = MDRV_ERR_TIMEOUT` to signal deferral, matching
    `dma_service_finish()` (`dma_internal.h:364-396`) and passing
    `test_driver_dma_deferred_{f1,f4,h7}` (8/8 each).
  - **Non-blocking observation:** because `start` advances by 1 slot per 1 ms
    tick rather than over only deferred entries, >4 unevenly spaced deferred
    handles can receive unequal consecutive turns, though every deferred handle
    is still revisited repeatedly in rotation within `total` ticks (8 ms F1,
    16 ms F4/H7), matching `dma_port.h`.

### 8.5 Snapshot metrics and remaining non-Refactor-#1 items

- **Host & coverage (`hostres.log`, `covres.log`, `coverage.md`):**
  - `hostres.log`: **57/57 passed** (100%).
  - `covres.log`: **57/57 passed** (8.23 s).
  - `coverage.md` sums verified directly:
    - `src/dma/* + src/uart/*` (P1 drivers): 1195/1243 (96.14%) lines, 594/720
      (82.50%) branches.
    - `src/core/* + src/dma/* + src/uart/*` (portable total matching
      coordinator report): **1292/1346 (95.99%) lines**, **644/770 (83.64%)
      branches**.
    - `src/port/*` (all backends/common/IRQ glue): **1256/1384 (90.75%)
      lines**, **639/685 (93.28%) branches**. (`irq_dma.c` line % is 42.86% F1,
      25.00% F4, 25.00% H7 because host glue tests invoke one representative
      vector per controller/family.)
- **Snapshot firmware build logs (18 logs: `{bluepill,blackpill,h743}` ×
  `debug/release/off/dmaonly/irqoff/bothoff`):** **0 warnings, 0 errors** in
  every log. Release sizes (`FLASH`):
  - BluePill: blink 4896 B, dma_mem2mem 15864 B, uart_echo 13428 B
  - BlackPill: blink 6044 B, dma_mem2mem 17636 B, uart_echo 14796 B
  - H743: blink 6816 B (DTCM 1152 B), dma_mem2mem 18504 B (DTCM 1440 B,
    SRAM_DMA 64 B), uart_echo 15528 B (DTCM 1344 B)
  - Note: blink growth vs `64d5e81` (3824 / 4572 / 5648 B) reflects the
    accepted `287543f` `SysTick_Handler()` call to `mdrv_dma_deferred_tick()`
    when `MDRV_ENABLE_DMA=1`; `bluepill-bothoff` remains 2272 B FLASH / 1056 B
    RAM (Debug).
- **Coordinator-reported checks (not re-run in this session):** native
  `-Werror` regular/coverage runs, 443 functions passing complexity, and
  layers/forbidden/suppressions/docs-links clean; **18/18 `-DMDRV_WERROR=ON`
  Arm builds** verified on `review-queue12` (each board: `debug`/`release`
  default, UART-only `-off`, DMA-only `-dmaonly`, both disabled `-bothoff`,
  IRQ handlers off `-irqoff`), **ELF `nm`** verified strong default DMA/UART
  vectors vs weak IRQ-off vectors and `mdrv_dma_deferred_tick()` linked when
  DMA is on and absent when DMA is off, and **all 338 tracked files** match
  the reviewed sources.
- **Remaining items outside Refactor #1 (not Refactor #1 blockers):**
  - Hardware HIL: `UNTESTED-HW`; DevEBox H743 schematic / OQ-21 open.
  - Local environment gaps: `host-test-asan` unavailable on MSYS2;
    clang-tidy/cppcheck/gcovr/doxygen absent locally (CI/Linux scope).
  - Housekeeping before P1 close: `REQ-ARCH-DRV-003.md` line 8 still reads
    `Open — A2 to fix and answer` in the snapshot; A3
    `ci/coverage-baseline.json` re-baseline for P1 modules; coordinator final
    P1 merge sign-off.
  - Deferred to Refactor #2 (P2): `spin_until_masked_eq()` 3-way BSP copy,
    DMA F4/H7 stream skeleton extraction (2 copies), and CMake source-selection
    table if P2/P3 branches grow.
