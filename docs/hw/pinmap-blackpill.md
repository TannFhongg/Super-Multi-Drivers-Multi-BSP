# Pinmap — BlackPill (STM32F411CEU6, UFQFPN48)

Sources: DS10314 Rev 8 Table 8 (pin definitions, UFQFPN48 column) and Table 9
(alternate function mapping, AF0..AF15, pages 48–52); RM0383 Rev 4 §8 (GPIO/SYSCFG,
AF selection via `GPIOx_AFRL/AFRH`). GPIO is configured by the BSP (`board_pinmux`);
this file is the request to A1 for `boards/blackpill/` pin tables.

## 1. GPIO configuration rules (F4)

- Alternate function: `GPIOx_MODER = 10`, `GPIOx_OSPEEDR` as needed, `GPIOx_PUPDR`
  (00 none, 01 pull-up), and `GPIOx_AFRL/AFRH` field = AF number (0..15) from Table 9.
- I2C pins: `MODER = 10` alternate function with open-drain output type
  (`GPIOx_OTYPER` bit = 1) and external pull-ups (2.2–4.7 kΩ to 3.3 V); AF4 for I2C1–3.
- SPI: SCK/MOSI/NSS `MODER = 10` push-pull; MISO `MODER = 10` (AF input) or input.
- USART: TX `MODER = 10` push-pull; RX `MODER = 10` with `PUPDR = 01` (pull-up) is
  recommended on the BlackPill USB-UART wiring.
- `SYSCFG` clock is only needed for EXTI/remap-like configuration; AF selection itself
  needs only the GPIO clock. Enable with `rcc_periph_enable(RCC_PERIPH_GPIOx)`.
- No AFIO remap block on F4: pins are fixed per AF number (Table 9).

## 2. Available package pins, board routing and default conflicts (DS10314 Table 8, UFQFPN48)

**UFQFPN48 bonded GPIO** (DS10314 Rev 8 Table 8, UFQFPN48 pin-number column):
- Port A: PA0–PA15 (all; PA0 is pin 10, PA13/PA14 SWD, PA15 pin 38)
- Port B: PB0–PB10 (PB0 pin 18, PB3 pin 39, PB4 pin 40, PB5 pin 41, PB6 pin 42,
  PB7 pin 43, PB8 pin 45, PB9 pin 46, PB10 pin 21), PB12–PB15 (pins 25–28)
- Port C: PC13–PC15 (pins 2–4 only)
- **Not bonded on UFQFPN48**: PB11, PC0–PC12, PD0–PD15, PE0–PE15, PF*, PG*, PH*.

Peripheral pin availability = (package pin bonded) AND (alternate function exists in
Table 9) AND (the WeAct board routes the pin to a header). This file lists the first
two; board routing must be confirmed against the WeAct schematic (OQ-14). A
peripheral is *unavailable* only when no usable pin combination exists — a missing
default pin does not make the peripheral unavailable if an alternate mapping exists.

### 2.1 Alternate-function table for peripheral pins (DS10314 Table 9, AF numbers)

| Peripheral | Signal | Pin | AF | Package / notes |
|---|---|---|---|---|
| USART1 | TX / RX | PA9 / PA10 | AF7 | default; PA9 also OTG_FS_VBUS, PA10 OTG_FS_ID (no conflict with PA11/PA12) |
| USART1 (alt) | TX / RX | PB6 / PB7 | AF7 | bonded; conflicts with I2C1 AF4 on the same pins |
| USART1 (alt) | TX / RX | PA15 / PB3 | AF7 | bonded; JTAG pins after reset |
| USART2 | TX / RX | PA2 / PA3 | AF7 | default; PD5/PD6 AF7 not bonded |
| USART6 | TX / RX | PA11 / PA12 | AF8 | bonded; **same pins as USB OTG FS D−/D+** |
| USART6 (alt) | TX / RX | PC6 / PC7 | AF8 | **not bonded on UFQFPN48** (PC6/PC7 are LQFP64+ only) |
| SPI1 | SCK / MISO / MOSI | PA5 / PA6 / PA7 | AF5 | default; NSS PA4 (AF5) usable as GPIO CS |
| SPI1 (alt) | SCK / MISO / MOSI | PB3 / PB4 / PB5 | AF5 | bonded; JTAG pins |
| SPI2 | SCK / MISO / MOSI | PB13 / PB14 / PB15 | AF5 | bonded; NSS PB12 (AF5) |
| SPI3 | SCK / MISO / MOSI | PB3 / PB4 / PB5 | AF6 | bonded; JTAG pins |
| SPI3 (alt) | SCK / MISO / MOSI | PC10 / PC11 / PC12 | AF6 | **not bonded on UFQFPN48** |
| SPI4 | SCK / MISO / MOSI | PE2 / PE5 / PE6 | AF5 | PE* not bonded; alternates PB12 (NSS, AF6), PB13 (SCK, AF6), PA11 (MISO, AF6), PA1 (MOSI, AF5) are bonded → **SPI4 is available on UFQFPN48 via PB13/PB12/PA11/PA1 AF6/AF5** (no single AF for all four; see note) |
| SPI5 | SCK / MISO / MOSI | PB0 / PA12 / PA10 (or PB8) | AF6 | **bonded pins exist**: PB0 = SPI5_SCK AF6, PA12 = SPI5_MISO AF6, PA10 or PB8 = SPI5_MOSI AF6, PB1 = SPI5_NSS AF6 (Table 9). SPI5 is available on UFQFPN48 with these AF6 pins (default PE* pins are not bonded) |
| I2C1 | SCL / SDA | PB6 / PB7 | AF4 | default; bonded |
| I2C1 (alt) | SCL / SDA | PB8 / PB9 | AF4 | bonded |
| I2C2 | SCL / SDA | PB10 / PB11 | AF4 | default; **PB11 not bonded on UFQFPN48** |
| I2C2 (alt) | SCL / SDA | PB10 (SCL, AF4) / PB3 (SDA, AF9) or PB9 (SDA, AF9) | AF4 / AF9 | **bonded combination exists**: PB10 = I2C2_SCL AF4; SDA can be PB3 (AF9) or PB9 (AF9). I2C2 is **available** on UFQFPN48 using PB10 + PB3 (or PB9); PB3/PB9 are not the default SDA pin |
| I2C3 | SCL / SDA | PA8 / PC9 | AF4 | default; **PC9 not bonded on UFQFPN48** |
| I2C3 (alt) | SCL / SDA | PA8 (SCL, AF4) / PB4 (SDA, AF9) or PB8 (SDA, AF9) | AF4 / AF9 | **bonded combination exists**: PA8 = I2C3_SCL AF4; SDA can be PB4 (AF9) or PB8 (AF9). I2C3 is **available** on UFQFPN48 using PA8 + PB4 (or PB8) |
| DMA | — | — | — | no pins |

Notes:
- F411 I2C pins use AF4 for SCL/SDA in the default mapping; the alternate SDA pins
  (PB3/PB9 for I2C2, PB4/PB8 for I2C3) are **AF9**, and the SCL pin stays PA8/PB10
  AF4. Mixing AF numbers across SCL and SDA of the same I2C instance is legal (each
  pin has its own AF field).
- SPI4 on UFQFPN48: no PE pins are bonded; the bonded AF6/AF5 pins listed above
  (PB13 SCK AF6, PB12 NSS AF6, PA11 MISO AF6, PA1 MOSI AF5) form a valid SPI4 set, but
  PA11 is also USB_FS_DM and PB12/PB13 are also USART3/SPI2 pins. SPI4 is available
  with a non-default pin set; `board_pinmux` decides whether to use it.
- SPI5 on UFQFPN48: PB0 (SCK AF6), PA12 (MISO AF6), PA10 or PB8 (MOSI AF6), PB1
  (NSS AF6) are bonded. Note PA12/PA10 are USB/console pins on the WeAct board — check
  the board schematic before routing SPI5 there (OQ-14).
- **Conclusion**: on the BlackPill UFQFPN48, I2C1, I2C2, I2C3, SPI1, SPI2, SPI3, SPI4
  and SPI5 all have at least one bonded pin combination; none is "unavailable" merely
  because its default pin is missing. Only USART6 alternate PC6/PC7 (not bonded) has no
  UFQFPN48 option — USART6 works on PA11/PA12 but shares those with USB.

## 3. Conflicts and constraints

1. **USART6 (PA11/PA12) vs USB OTG FS (PA11/PA12)**: same pins; the BlackPill's USB
   connector is on PA11/PA12. `uart_echo` must use USART1 (PA9/PA10) or USART2
   (PA2/PA3), not USART6.
2. **JTAG pins PA15/PB3/PB4**: after reset they are JTDI/JTDO/JTRST (AF0, RM0383 §8
   "After reset all I/Os are connected to AF0 ... JTAG/SWD pins assigned as dedicated
   pins"). Using them for SPI1/SPI3/SPI6 or USART1-alt requires programming the pin's
   MODER/AF field to the alternate function (the pins are released from the debug
   function by reconfiguring GPIO; SWD PA13/PA14 remain available). PB4 is also the
   I2C3_SDA AF9 and PB3 is I2C2_SDA AF9.
3. **I2C1 PB6/PB7 vs USART1 alt PB6/PB7**: mutually exclusive.
4. **I2C2 PB10+PB3 (or PB9) / I2C3 PA8+PB4 (or PB8)**: when the alternate SDA is used,
   the pin is shared with JTAG (PB3/PB4) or I2C1 SDA (PB9/PB8) — choose one.
5. **SPI4/SPI5 non-default pins**: PA11/PA12/PA10/PB8/PB9/PB12/PB13 are shared with
   USB/USART1/SPI2/I2C1 — board routing decides.
6. **LED**: PC13 is the WeAct BlackPill on-board LED (active low), UFQFPN48 pin 2;
   owned by A1's `board.c`.
7. **No CAN**: F411 has no CAN peripheral; no pin conflict analysis needed.

## 4. Default instance choice for examples (proposal to A1)

| Example | Instance | Pins | Wiring |
|---|---|---|---|
| `uart_echo` | USART1 | PA9 (TX), PA10 (RX) | USB-UART adapter / ST-Link VCP |
| `spi_loopback_master` | SPI1 | PA5 (SCK), PA6 (MISO), PA7 (MOSI) + GPIO CS (PA4) | jumper MOSI↔MISO |
| `i2c_scan` / `i2c_mem` | I2C1 | PB6 (SCL), PB7 (SDA) | pull-ups to 3.3 V |
| `dma_mem2mem` | DMA2 stream 0 (MEM2MEM is DMA2-only on F4) | none | reports via USART1 |
| CAN | — | — | N/A on BlackPill (`MDRV_HAS_CAN=0`) |
