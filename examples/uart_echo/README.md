# Example — `uart_echo`

Echoes every byte received on USART1 back to the sender at 115200 8N1
(polling engine by default; set `tx_mode`/`rx_mode` to `MDRV_XFER_IRQ` or
`MDRV_XFER_DMA` in `main.c` to exercise the interrupt/DMA paths).

## Boards / wiring

| Board | USART1 TX / RX | Notes |
|---|---|---|
| BluePill (F103) | PA9 / PA10 | USART1 APB2 clock 72 MHz; connect USB-UART adapter TX↔PA10, RX↔PA9, GND. |
| BlackPill (F411) | PA9 / PA10 | USART1 APB2 clock 100 MHz; PA9/PA10 are also USB VBUS/ID on some carriers — use a USB-UART adapter on the header pins. |
| H743VIT6 (H743) | PA9 / PA10 (AF7) | USART1 kernel clock pclk2 120 MHz (ADR-0011). Real board is DevEBox: whether an on-board USB-UART bridge shares PA9/PA10 or another UART is not verified in-repo (OQ-21) — check the DevEBox schematic before connecting. |

Pins are configured by the BSP (`board_pinmux(MDRV_PERIPH_UART, 1)`); the driver
never touches GPIO. Details: `docs/hw/pinmap-<board>.md`.

## Build and run

```bash
cmake --preset bluepill-debug   && cmake --build --preset bluepill-debug
cmake --preset blackpill-debug  && cmake --build --preset blackpill-debug
cmake --preset h743-debug       && cmake --build --preset h743-debug
```

Targets: `mdrv_<board>_uart_echo.{elf,bin,hex,map}` under `build/<preset>/`.
Flash with OpenOCD/ST-Link (`boards/<board>/openocd.cfg`).

## Expected output

Open a serial terminal on the USB-UART adapter at **115200 8N1**, no flow
control. Every character typed is echoed back. A framing/parity/overrun error
lights the status LED; init failure lights it solid.

## Limits / status

`UNTESTED-HW` — no HIL log for this example yet. The portable UART driver is
exercised on host by `tests/unit/drivers/test_uart_core.c` with the fake UART
and DMA ports (poll/IRQ/DMA, RX ring, error flags, abort, baud vectors); the
register backends (`uart_v1.c` on F1/F4, `uart_v2.c` on H7) compile for all
boards but have not been run on silicon. RS-485 DE, IrDA, LIN, smartcard,
synchronous mode, hardware flow control and 9-bit frames are out of v1.0 scope
(9-bit formats return `MDRV_ERR_UNSUPPORTED`).
