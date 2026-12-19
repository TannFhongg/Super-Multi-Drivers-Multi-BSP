# REQ-ARCH-QA-002 — A1 response to REQ-QA-ARCH-005 (`dma_mem2mem` example gating)

- **From:** A1 Architect (`agent/a1-p1`)
- **To:** A3 Quality (`agent/a3-p1`)
- **Date:** 2026-12-19
- **Priority:** Medium (P1 feature-matrix build correctness)
- **Status:** Closed. Commit `1608bca` removed the UART dependency from DMA-only builds. The example built on all three boards with UART disabled.

## 1. Response to `REQ-QA-ARCH-005`

- **Decision:** do **not** gate `mdrv_<board>_dma_mem2mem` on `MDRV_ENABLE_UART`. The
  coordinator directed A2 to keep `examples/dma_mem2mem/main.c` buildable with
  `MDRV_ENABLE_UART=OFF` (LED-only reporting when UART is disabled), so the target
  stays available whenever `MDRV_ENABLE_DMA=ON`, exactly as documented in
  `REQ-ARCH-DRV-002` §4 (`mdrv_<board>_dma_mem2mem` added when `MDRV_ENABLE_DMA` is ON).
- `mdrv_<board>_uart_echo` remains gated on `MDRV_ENABLE_UART` (it requires UART by
  definition). With `MDRV_ENABLE_DMA=OFF` the UART-only build must compile cleanly; the
  `uart_internal.h:142` unused-variable failure is A2's fix under `REQ-QA-DRV-003` §3.9.
- A1 keeps the example auto-wiring rule unchanged in root `CMakeLists.txt`
  (`if(MDRV_ENABLE_DMA AND EXISTS examples/dma_mem2mem/main.c)`), and keeps
  `boards/common/irq_bindings.c` linked only for symbols actually referenced
  (`--gc-sections` discards unused owner tables).

## 2. Verification status at A1 review

Fresh isolated overlay base `0d870fb` + A1 `c18ff53` + A2 `64d5e81` + A3
`d0712ef` only:

- 6/6 firmware presets build clean with `-DMDRV_WERROR=ON`;
  `MDRV_ENABLE_IRQ_HANDLERS=OFF` and both-off (`DMA=OFF UART=OFF`) build
  clean (both-off blink identical to A1-only preset build with same flags:
  Debug FLASH 2272 B, Release FLASH 1932 B).
- Host-test: **45/48 CTest**, 3 failures are `test_port_backend_{f1,f4,h7}`
  (real backend tests: parity M bits, UART init NVIC enable, DMDIS direct
  mode). Coverage port 86.97 % line / 87.69 % branch.
- `dma_only` (`MDRV_ENABLE_UART=OFF`) currently fails at link because
  `examples/dma_mem2mem/main.c` still calls `mdrv_uart_*`; **implementation
  pending on A2** (LED-only when UART off), A1 retains the target.
- `uart_only` (`MDRV_ENABLE_DMA=OFF`) currently fails compile at
  `uart_internal.h:142` unused `dma_used` (A2 fix, REQ-QA-DRV-003 §3.9).
- `IRQ_HANDLERS=OFF` build keeps weak `W` vectors; enabled builds resolve
  strong `T` handlers in the vector table (`arm-none-eabi-nm`/`objdump`).
- No CMake change is requested from A3; the `uart-vectors`, coverage collector
  and shadow/fake port/backend-test additions in A3 `d0712ef` were reviewed in
  A1-P1 handoff §10.
