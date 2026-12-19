# Example — `dma_mem2mem`

DMA memory-to-memory copy smoke test for all three boards. Copies 32 bytes
between two `.dma_buffer` buffers through the mdrv DMA core
(`mdrv_dma_buf_check` -> `mdrv_dma_init` -> `mdrv_dma_start(MDRV_DMA_MEM2MEM)` ->
`mdrv_dma_wait`), then reports PASS/FAIL on the status LED and, when the UART
driver is enabled, on USART1 (`DMA MEM2MEM PASS\r\n` / `DMA MEM2MEM FAIL\r\n`,
115200 8N1).

With `-DMDRV_ENABLE_UART=OFF` the example still builds and runs the same copy;
the USART1 report is compiled out and the status LED alone carries the result.
The target is added whenever `MDRV_ENABLE_DMA=ON` (REQ-ARCH-QA-002,
REQ-QA-ARCH-005).

## Boards / wiring

| Board | DMA resource used | Status LED | Serial report |
|---|---|---|---|
| BluePill (F103) | DMA1 channel 1 (`MDRV_DMA1`, ch 1) | PC13, active low | USART1 PA9 TX |
| BlackPill (F411) | DMA2 stream 0 (`MDRV_DMA2`, s0, CHSEL 0; MEM2MEM is DMA2-only per RM0383 §9.3.6) | PC13, active low | USART1 PA9 TX |
| H743VIT6 (H743) | DMA1 stream 0 (`MDRV_DMA1`, s0, DMAMUX1 request 0 = no request) | PE3, active high | USART1 PA9 TX |

The serial report column applies only when `MDRV_ENABLE_UART=ON` (default).

No external wiring is needed for the copy. To observe the serial report connect
a 3.3 V USB-UART adapter to PA9 (TX, adapter RX) and GND; on the DevEBox H743
board an on-board USB-UART bridge may be routed differently — verify against the
schematic (OQ-21). Wiring/pin defaults are also in `docs/hw/pinmap-<board>.md`.

## Build and run

```bash
cmake --preset bluepill-debug   && cmake --build --preset bluepill-debug
cmake --preset blackpill-debug  && cmake --build --preset blackpill-debug
cmake --preset h743-debug       && cmake --build --preset h743-debug
```

DMA only (no UART driver, LED-only report):

```bash
cmake --preset bluepill-debug -B build/bluepill-dma-only -DMDRV_ENABLE_UART=OFF
cmake --build build/bluepill-dma-only --target mdrv_bluepill_dma_mem2mem
```

Targets: `mdrv_<board>_dma_mem2mem.{elf,bin,hex,map}` under
`build/<preset>/`. Flash with OpenOCD/ST-Link using `boards/<board>/openocd.cfg`
(e.g. `openocd -f boards/bluepill/openocd.cfg -c "program build/bluepill-debug/mdrv_bluepill_dma_mem2mem.elf verify reset exit"`).

## Expected output

- LED: on for PASS, off for FAIL (active sense differs per board; see the table).
- USART1 TX at 115200 8N1 (`MDRV_ENABLE_UART=ON` only): one line
  `DMA MEM2MEM PASS` then `\r\n`.

## Limits / status

`UNTESTED-HW` — no HIL log for this example yet. The portable DMA core is
exercised on host by `tests/unit/drivers/test_dma_core.c` with the fake DMA
port; the register backends are compiled for all three boards but not yet run on
silicon. DMA FIFO mode, burst and double-buffer are not used (direct mode).
