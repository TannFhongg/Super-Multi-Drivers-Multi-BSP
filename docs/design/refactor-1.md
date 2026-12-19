# Refactor #1 — end of P1 vertical slice (DMA + UART)

- **Status:** Cross-review completed on actual P1 code; **P1 NOT accepted**
  (driver defects open, A2 fixing). Reviewed base: A2 `64d5e81` + A3 `d0712ef`
  (which includes `ed85321` and earlier A3 work) overlaid on `0d870fb` +
  A1 `c18ff53` (A1 follow-up doc/contract commits `64c7d32`/`1a9a5ca`/`c0a8606`
  were folded into the fresh overlay; later A1 contract corrections are
  recorded below). Final review of corrected A2 code is deferred.
- **Date:** 2026-12-19 (updated after coordinator evidence correction)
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

- Refactor #1 is **not closed** at `64d5e81`: mandatory USART v1 F1/F4 body
  unification (and F1/F4 UART IRQ glue) is required; the defect list §3a must
  be fixed and re-reviewed. Refactor #2 (P2) will own `spin_until_masked_eq`
  unification, DMA F4/H7 stream skeleton extraction if still duplicated, and
  CMake P1 source selection table if SPI/I2C/CAN branches grow.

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
