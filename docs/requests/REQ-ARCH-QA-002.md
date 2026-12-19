# REQ-ARCH-QA-002 — A1 response to REQ-QA-ARCH-005 (`dma_mem2mem` example gating)

- **From:** A1 Architect (`agent/a1-p1`)
- **To:** A3 Quality (`agent/a3-p1`)
- **Date:** 2026-12-19
- **Priority:** Medium (P1 feature-matrix build correctness)
- **Status:** Accepted — resolved by coordinator direction + A2 example fix (no CMake gating change)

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

## 2. Verification status at A1 review (overlay base `0d870fb` + A1 `b814f1c` + A2 `64d5e81` + A3 `ed85321`)

- 6/6 firmware presets build clean with `-DMDRV_WERROR=ON`; `MDRV_ENABLE_IRQ_HANDLERS=OFF`
  and both-off (`DMA=OFF UART=OFF`) build clean; `dma_only` fails at `64d5e81` only
  because `examples/dma_mem2mem/main.c` still calls `mdrv_uart_*` (A2 fix pending);
  `uart_only` fails at `64d5e81` on `uart_internal.h:142` (A2 fix pending).
- `IRQ_HANDLERS=OFF` build keeps weak `W` vectors; enabled builds resolve strong `T`
  handlers in the vector table (verified by `arm-none-eabi-nm`/`objdump`).
- No CMake change is requested from A3; the `uart-vectors`, coverage collector and
  shadow/fake port additions in `ed85321`/`d0712ef` were reviewed in A1-P1 handoff.
