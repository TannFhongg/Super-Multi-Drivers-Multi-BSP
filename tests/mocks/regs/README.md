# Register Shim & Shadow CMSIS Fakes (`tests/mocks/regs/`)

Owned by Agent 3 (Quality).

Provides deterministic host RAM register backing (`mdrv_reg_shim.{h,c}`), recording
NVIC/D-cache hooks (`mdrv_host_hooks.{h,c}`), and per-family shadow CMSIS headers +
side-effect engines (`shadow/`) for STM32F103xB (F1), STM32F411xE (F4), and
STM32H743xx (H7).

## Layout

- `shadow/mdrv_shadow_common.{h,c}`: bounded RX byte/error ring, TX capture buffer,
  delay/loopback/violation counters (zero CMSIS dependency).
- `shadow/f1/{stm32f1xx,stm32f103xb}.h` + `shadow/mdrv_shadow_f1.{h,c}`:
  RCC reset/clock tracking, DMA1 channels 1..7 (`IFCR` W1C, ES096 §2.4.1 `CGIF`
  active counter, delayed `EN` clear, 64-bit-safe `dma_step`), USART1..3 v1
  (`SR -> DR` error clear, `TC` RC_W0, `BRR` write-protect, loopback, stalls, no
  `OVER8`).
- `shadow/f4/{stm32f4xx,stm32f411xe}.h` + `shadow/mdrv_shadow_f4.{h,c}`:
  RCC reset/clock tracking, DMA1/2 streams 0..7 (`LIFCR`/`HIFCR` W1C, `FCR` reset
  `0x21`, RM0383 §9.3.6 `DMA1` MEM2MEM rejection, delayed `EN` clear, `dma_step`),
  USART1/2/6 v1 with `OVER8`.
- `shadow/h7/{stm32h7xx,stm32h743xx}.h` + `shadow/mdrv_shadow_h7.{h,c}`:
  RCC reset/clock tracking, DMA1/2 streams 0..7 + DMAMUX1 channels 0..15 (`CSR`/`CFR`
  W1C, `DMA_SxCR_TRBUFF` ES0392 §2.20.4 tracking), USART1/2/3/6 & UART4/5/7/8 v2
  (`RDR` read-only, `TDR` capture, `ICR` W1C, `RQR.RXFRQ`, `PRESC`/`BRR`
  write-protect while `UE=1`, `TEACK`/`REACK` delay, `OVRDIS`).

## Integration Rules

1. Under `MDRV_HOST_TEST=1`, `src/port/common/reg.h` delegates to `mdrv_reg_shim_*`,
   and `nvic.h`/`cache.h` delegate to `mdrv_host_hooks.*`.
2. Resolve peripheral base addresses inside a helper function (for example
   `port_uart_regs(id)` returning `(uintptr_t)USART1_BASE`), NOT in a file-scope
   `static const uintptr_t[]` initializer (strict ISO C11 rejects pointer-to-integer
   casts in static initializers).
3. Use `mdrv_add_port_test(target family ...)` in `tests/CMakeLists.txt`; it attaches
   the matching family shadow CMSIS headers, generated `mdrv/caps.h`, `include/`, and
   `src/port/common/`. Pass `NO_SHADOW_CMSIS` only for pure non-CMSIS tests.
4. `tests/unit/tools/test_shadow_cmsis_sync.py` asserts every struct size, field
   offset, `*_Pos`, and `IRQn` matches the vendored `third_party/` CMSIS headers.
