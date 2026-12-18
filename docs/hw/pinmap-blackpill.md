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

## 2. Recommended pins per peripheral (DS10314 Table 9, AF numbers)

| Peripheral | Signal | Pin | AF | Notes |
|---|---|---|---|---|
| USART1 | TX / RX | PA9 / PA10 | AF7 | default; PA9 also OTG_FS_VBUS, PA10 OTG_FS_ID (USB pins are PA11/PA12 — no conflict) |
| USART1 (alt) | TX / RX | PB6 / PB7 | AF7 | alternative mapping; conflicts with I2C1 (AF4) on the same pins |
| USART1 (alt) | TX / RX | PA15 / PB3 | AF7 | PA15/PB3 are JTAG pins after reset; requires SWJ JTAG release |
| USART2 | TX / RX | PA2 / PA3 | AF7 | default; also PD5/PD6 AF7 (PD not bonded on UFQFPN48) |
| USART6 | TX / RX | PA11 / PA12 | AF8 | **PA11/PA12 are USB D−/D+ on the BlackPill** — do not use USART6 on PA11/PA12 while USB is connected; alternative PC6/PC7 (not bonded on UFQFPN48) |
| USART6 (alt) | TX / RX | PC6 / PC7 | AF8 | PC6/PC7 are LQFP64+ only, not on UFQFPN48 |
| SPI1 | SCK / MISO / MOSI | PA5 / PA6 / PA7 | AF5 | default; PA4 (SPI1_NSS, AF5) usable as GPIO CS |
| SPI1 (alt) | SCK / MISO / MOSI | PB3 / PB4 / PB5 | AF5 | JTAG pins; SWJ release needed |
| SPI2 | SCK / MISO / MOSI | PB13 / PB14 / PB15 | AF5 | PB13/PB14/PB15 are bonded on UFQFPN48; NSS PB12 (AF5) |
| SPI3 | SCK / MISO / MOSI | PB3 / PB4 / PB5 | AF6 | JTAG pins; SWJ release needed |
| SPI3 (alt) | SCK / MISO / MOSI | PC10 / PC11 / PC12 | AF6 | PC10–PC12 not bonded on UFQFPN48 (LQFP64+ only) |
| SPI4 | — | — | — | **SPI4 pins are PE2/PE5/PE6/PE13/PE14 (AF5) or PE*/PB*/PC* alternates; none of PE2/PE5/PE6/PE13/PE14 are bonded on UFQFPN48** (DS10314 Table 8 marks all PE* as "-" for UFQFPN48). SPI4 is not usable on the BlackPill UFQFPN48 unless an alternate pin exists — to verify in P2. |
| SPI5 | — | — | — | SPI5 pins on UFQFPN48: PB8/PA10 (SPI5_MOSI AF6), PA12 (SPI5_MISO AF6), PB0 (SPI5_SCK? — Table 9 shows PB0 AF5 SPI5_SCK? verify), PB9/PE*/... — **not fully verified; SPI5 support on BlackPill is `UNTESTED`** (OQ-14). |
| I2C1 | SCL / SDA | PB6 / PB7 | AF4 | default; PB6/PB7 are bonded on UFQFPN48 (pins 42/43); conflict with USART1 alt (PB6/PB7) |
| I2C1 (alt) | SCL / SDA | PB8 / PB9 | AF4 | alternative; both bonded on UFQFPN48 (pins 45/46) |
| I2C2 | SCL / SDA | PB10 / PB11 | AF4 | **PB11 is not bonded on UFQFPN48** (DS10314 Table 8: PB11 is "-" for UFQFPN48, LQFP64+ only) → I2C2 is **not usable on the BlackPill UFQFPN48** with the default mapping. Alternate I2C2 pins: PB3 (SDA, AF9) and ... (SCL: PB10 is the only bonded SCL candidate; PH4 is not bonded) — so **I2C2 is N/A on BlackPill UFQFPN48** unless a non-standard mapping exists. Return `MDRV_ERR_UNSUPPORTED` for I2C2 on F4 boards without PB11 (OQ-14). |
| I2C3 | SCL / SDA | PA8 / PC9 | AF4 | **PC9 is not bonded on UFQFPN48** (Table 8: PC9 "-") → I2C3 default mapping not usable on BlackPill UFQFPN48. Alternate SDA: PB4 (AF9), PB8 (AF9); SCL alternate: PA8 (AF4) only → I2C3 with PA8/PB4 (AF4/AF9) is possible if PB4 (NJTRST) is released. **Verify in P2** (OQ-14). |
| DMA | — | — | — | no pins |

> **BlackPill UFQFPN48 bonding (DS10314 Table 8, verified by table extraction)**:
> bonded GPIO: PA0–PA15 (all), PB0–PB10, PB12–PB15, PC13–PC15; **not bonded**: PB11,
> PC0–PC12, all PD*, all PE*. PC13 is pin 2 on UFQFPN48 (on-board LED, active low).
>
> Consequences for drivers/BSP on the WeAct BlackPill (F411CEU6, UFQFPN48):
> - I2C1 PB6/PB7 is the only fully-bonded I2C bus (PB8/PB9 alternative also bonded).
> - I2C2 (PB10/PB11) and I2C3 (PA8/PC9) are not fully bonded; check the WeAct board
>   schematic before enabling them in `board_pinmux`.
> - SPI4/SPI5 are not bonded; SPI1 (PA5/6/7), SPI2 (PB13/14/15), SPI3 (PB3/4/5) are.

## 3. Conflicts and constraints

1. **USART6 (PA11/PA12) vs USB OTG FS (PA11/PA12)**: same pins; the BlackPill's USB
   connector is on PA11/PA12. `uart_echo` must use USART1 (PA9/PA10) or USART2
   (PA2/PA3), not USART6.
2. **JTAG pins PA15/PB3/PB4**: after reset they are JTDI/JTDO/NJTRST (AF0); using them
   for SPI1/SPI3/USART1-alt requires setting `GPIOx_MODER`/AF (the F4 SWJ debug port is
   controlled by `DBGMCU_CR`/`AFIO`-equivalent in `SYSCFG`? — on F4, JTAG pins are
   released by configuring them as GPIO/AF in `GPIOx_MODER`; SWD PA13/PA14 stay).
3. **I2C1 PB6/PB7 vs USART1 alt**: mutually exclusive.
4. **LED**: PC13 is the WeAct BlackPill on-board LED (active low); owned by A1's
   `board.c`. PC13 is bonded on UFQFPN48 (pin 2 per Table 8).
5. **No CAN**: F411 has no CAN peripheral; no pin conflict analysis needed.

## 4. Default instance choice for examples (proposal to A1)

| Example | Instance | Pins | Wiring |
|---|---|---|---|
| `uart_echo` | USART1 | PA9 (TX), PA10 (RX) | USB-UART adapter / ST-Link VCP |
| `spi_loopback_master` | SPI1 | PA5 (SCK), PA6 (MISO), PA7 (MOSI) + GPIO CS (PA4) | jumper MOSI↔MISO |
| `i2c_scan` / `i2c_mem` | I2C1 | PB6 (SCL), PB7 (SDA) | pull-ups to 3.3 V |
| `dma_mem2mem` | DMA2 stream 0 (MEM2MEM is DMA2-only on F4) | none | reports via USART1 |
| CAN | — | — | N/A on BlackPill (`MDRV_HAS_CAN=0`) |
