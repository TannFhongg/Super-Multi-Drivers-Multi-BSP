# Boards (`boards/<board>/`) — owned by A1

| Board | MCU | Core | SYSCLK | HCLK | PCLK1 | PCLK2 | PCLK3/PCLK4 | Flash | RAM | HSE |
|---|---|---|---|---|---|---|---|---|---|---|
| `bluepill` | STM32F103C8T6 | Cortex-M3 | 72 MHz | 72 MHz | 36 MHz | 72 MHz | — | 64 KB (128 KB clone via `-DMDRV_FLASH_KB=128`) | 20 KB | 8 MHz |
| `blackpill` | STM32F411CEU6 | Cortex-M4F | 100 MHz | 100 MHz | 50 MHz | 100 MHz | — | 512 KB | 128 KB | 25 MHz |
| `h743vit6` | STM32H743VIT6 | Cortex-M7 | 480 MHz | 240 MHz | 120 MHz | 120 MHz | 120 / 60 MHz | 2 MB | 1 MB (DTCM 128 KB + SRAM1 128 KB DMA) | 25 MHz (DevEBox, P0 config) |

Per board:
- `startup.c` — vector table from the CMSIS IRQn list, `Reset_Handler`, weak handlers.
- `board.c` — clock tree, flash latency, SysTick, LED, `board_pinmux`, `board_dma_addr_ok`,
  I2C recovery hook, core `mdrv_crit_*` / `mdrv_tick_now_ms` hooks.
- `board_config.h` — clock/pin/memory constants with RM/DS citations.
- `<board>.ld` — linker script.
- `main.c` — P0 LED blink skeleton.
- `openocd.cfg` — ST-Link SWD flashing configuration.

All board code is `UNTESTED-HW` in P0 (built only; no physical board was run).
