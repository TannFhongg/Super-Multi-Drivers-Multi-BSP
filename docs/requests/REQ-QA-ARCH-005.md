# REQ-QA-ARCH-005 — Gate `dma_mem2mem` Example on UART (or Decouple It)

- **From**: A3 (Quality)
- **To**: A1 (Architect)
- **Phase**: P1 Vertical slice
- **Priority**: Medium (feature-matrix build correctness)
- **Status**: Closed. [A1 approved UART-independent operation](REQ-ARCH-QA-002.md). Commit `1608bca` passed the DMA-only build on all three boards.

## Summary

`examples/dma_mem2mem/main.c` includes `mdrv/uart.h` and calls
`mdrv_uart_init()`, `mdrv_uart_write()`, and `mdrv_uart_deinit()` to report PASS/FAIL
over USART1. Root `CMakeLists.txt:371-373` adds `dma_mem2mem` whenever
`MDRV_ENABLE_DMA` is ON, regardless of `MDRV_ENABLE_UART`; with
`-DMDRV_ENABLE_UART=OFF` the `mdrv` library omits `src/uart/uart.c` and the example
fails to link with undefined `mdrv_uart_*` symbols. The `uart_echo` example is
already gated on `MDRV_ENABLE_UART` (`CMakeLists.txt:374-376`).

## Requested Change

- Either gate the `dma_mem2mem` example on `MDRV_ENABLE_DMA AND MDRV_ENABLE_UART`
  (consistent with its current UART reporting dependency), or coordinate with A2 to
  make the example build without UART when `MDRV_ENABLE_UART=OFF`. Also consider
  adding a `MDRV_ENABLE_DMA=OFF` build check so UART-only configurations compile
  cleanly (A3 has filed the `uart_internal.h:142` unused-variable finding to A2 in
  `REQ-QA-DRV-003` §3.9).

## Impact

Low risk; affects feature-toggle firmware builds only. No public API change.
