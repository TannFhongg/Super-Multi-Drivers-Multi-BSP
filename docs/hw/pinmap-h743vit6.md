# Pinmap — H743VIT6 (STM32H743VIT6, LQFP100)

> **Board identity (P1, ADR-0010)**: the physical H743 board is a **DevEBox
> STM32H743VIT6** board, not the WeAct CoreBoard assumed in P0. The MCU package is
> LQFP100, so the LQFP100 bonding analysis below still applies. However the DevEBox
> schematic has not been inspected in-repo: the HSE crystal value (P0 config keeps
> 25 MHz), LED (P0 keeps PE3 active-high, user-confirmed blink), whether an on-board
> USB-UART bridge exists and which pins it uses (PA9/PA10 USART1 default vs another
> UART), and header pinout are **unverified** (OQ-21). `board_pinmux` keeps the LQFP100
> default pins (USART1 PA9 TX / PA10 RX AF7) for the P1 UART example; treat as
> `UNTESTED-HW` until a DevEBox schematic or HIL log confirms routing.

Sources: DS12110 Rev 11 Table 9 (pin/ball definition, LQFP100 column) and Table 10
(alternate functions AF0..AF15, pages 90–101); RM0433 Rev 9 §11 (GPIO, `GPIOx_AFRL/AFRH`,
`GPIOx_MODER`). GPIO is configured by the BSP (`board_pinmux`); this file is the
request to A1 for `boards/h743vit6/` pin tables.

## 1. LQFP100 bonded GPIO

From DS12110 Table 9 (LQFP100 column): PA0–PA15, PB0–PB15, PC0–PC15, PD0–PD15,
PE0–PE15, and only PH0/PH1 (oscillator pins). **PF*, PG*, PI*, PJ*, PK*, PH2–PH15 are
not bonded on LQFP100.** This matters for pin selection: e.g. SPI4 on PE2/PE5/PE6/PE11–
PE14 is available; SPI5 on PH6/PH7/PF*/PG* is **not** available; SPI6 on PG12–PG14 is
**not** available on LQFP100 (only PA4/PA5/PA6/PA7 AF8 = SPI6_NSS/SCK/MISO/MOSI and
PB3/PB4/PB5 AF8 are available).

## 2. GPIO configuration rules (H7)

- Alternate function: `GPIOx_MODER = 10`, `GPIOx_OSPEEDR` (set very high for SPI/FDCAN
  pins if needed), `GPIOx_OTYPER` (open-drain for I2C), `GPIOx_PUPDR`, and
  `GPIOx_AFRL/AFRH` = AF number (Table 10).
- I2C pins: open-drain (`OTYPER = 1`) + external pull-ups to 3.3 V.
- FDCAN pins: `PA11/PA12` (AF9) or `PB8/PB9` (AF9) or `PD0/PD1` (AF9) for FDCAN1;
  `PB5/PB6` (AF9) or `PB12/PB13` (AF9) for FDCAN2. A transceiver is required for bus
  operation; internal loopback (`TEST.LBCK`) needs no transceiver.
- `SYSCFG` clock is needed for `SYSCFG_*` remap/compensation settings only; GPIO AF
  needs the GPIO clock (`rcc_periph_enable(RCC_PERIPH_GPIOx)`).

## 3. Recommended pins per peripheral (DS12110 Table 10, LQFP100-bonded pins only)

| Peripheral | Signal | Pin | AF | Notes |
|---|---|---|---|---|
| USART1 | TX / RX | PA9 / PA10 | AF7 | default; also PB6/PB7 AF7, PB14/PB15 AF4 |
| USART2 | TX / RX | PA2 / PA3 | AF7 | also PD5/PD6 AF7 |
| USART3 | TX / RX | PB10 / PB11 | AF7 | also PC10/PC11 AF7, PD8/PD9 AF7 |
| UART4 | TX / RX | PA0 / PA1 | AF8 | also PC10/PC11 AF8, PD1/PD0 AF8 |
| UART5 | TX / RX | PB13 / PB5 | AF14 | also PB6/PB5 AF14 (PB6 TX, PB5 RX), PC12/PD2 AF8 (TX/RX); PC11 not UART5 on H743 |
| USART6 | TX / RX | PC6 / PC7 | AF7 | also PG14/PG9 AF7 (not bonded on LQFP100) |
| UART7 | TX / RX | PE8 / PE7 | AF7 | also PB4/PB3 AF11, PA15/PA8 AF11 |
| UART8 | TX / RX | PE1 / PE0 | AF8 | |
| SPI1 | SCK / MISO / MOSI | PA5 / PA6 / PA7 | AF5 | default; NSS PA4 (AF5) or PA15 (AF5) |
| SPI1 (alt) | SCK / MISO / MOSI | PB3 / PB4 / PB5 | AF5 | PB3/PB4 are JTAG after reset; released by GPIO config |
| SPI2 | SCK / MISO / MOSI | PB13 / PB14 / PB15 | AF5 | NSS PB12 (AF5); SCK also PB10 (AF5), PA9/PA12 (AF5) |
| SPI3 | SCK / MISO / MOSI | PC10 / PC11 / PC12 | AF6 | NSS PA15/PA4 (AF6), PB12 (AF7 is SPI3_SCK) |
| SPI3 (alt) | SCK / MISO / MOSI | PB3 / PB4 / PB5 | AF6 | JTAG pins |
| SPI4 | SCK / MISO / MOSI | PE2 / PE5 / PE6 | AF5 | NSS PE4 or PE11 (AF5); also PE12/PE13/PE14 AF5 |
| SPI5 | — | — | — | DS12110 Table 10 lists SPI5 only on PF6–PF9/PF11, PH5–PH7, PJ10/PJ11, PK0/PK1 — **none bonded on LQFP100**; SPI5 is not usable on H743VIT6 LQFP100 (P2: verify against board schematic; return `MDRV_ERR_UNSUPPORTED` if no bonded pin) |
| SPI6 | SCK / MISO / MOSI | PA5 / PA6 / PA7 | AF8 | also PB3/PB4/PB5 AF8; PG12–PG14 AF5 not bonded |
| I2C1 | SCL / SDA | PB6 / PB7 | AF4 | default; also PB8/PB9 AF4 |
| I2C2 | SCL / SDA | PB10 / PB11 | AF4 | default; also PF0/PF1 (not bonded), PH4/PH5 (not bonded) |
| I2C3 | SCL / SDA | PA8 / PC9 | AF4 | also PH7/PH8 (not bonded) |
| I2C4 | SCL / SDA | PB6 / PB7 | AF6 | also PB8/PB9 AF6, PD12/PD13 (AF4) |
| FDCAN1 | RX / TX | PA11 / PA12 | AF9 | default; also PB8/PB9 AF9, PD0/PD1 AF9 |
| FDCAN2 | RX / TX | PB5 / PB6 | AF9 | also PB12/PB13 AF9 |
| DMA | — | — | — | no pins |

Notes / open items (OQ-14):
- SPI5 on LQFP100: Table 10 confirms SPI5 is only on PF/PH/PJ/PK pins, none bonded on
  LQFP100 → `MDRV_ERR_UNSUPPORTED` for SPI5 on H743VIT6 LQFP100.
- USART6: PC6/PC7 are bonded (LQFP100) — good default.
- UART5 default (PB13/PB5 AF14) uses PB13 which is also SPI2_SCK (AF5); choose one.

## 4. Conflicts and constraints

1. **FDCAN1 (PA11/PA12) vs USB OTG FS (PA11/PA12, AF10)**: the H743VIT6 dev board's
   USB connector is on PA11/PA12; FDCAN1 default mapping uses the same pins. Use
   FDCAN1 on PB8/PB9 or PD0/PD1, or FDCAN2 on PB5/PB6/PB12/PB13, if USB is needed.
2. **SPI1 (PA5/6/7 AF5) vs SPI6 (PA5/6/7 AF8)**: same pins, different AF; mutually
   exclusive.
3. **I2C1 (PB6/PB7 AF4) vs I2C4 (PB6/PB7 AF6)**: same pins; mutually exclusive unless
   I2C4 uses PD12/PD13 or I2C1 uses PB8/PB9.
4. **USART1 (PA9/PA10 AF7) vs FDCAN1 (PA11/PA12)**: no conflict.
5. **SPI2 (PB13/PB14/PB15 AF5) vs USART3 (PB10/PB11 AF7)**: no conflict; SPI2 NSS PB12
   conflicts with FDCAN2 PB12 (AF9) and USART3_CK (AF7).
6. **JTAG pins** PA13/PA14/PA15/PB3/PB4: PA13/PA14 are SWD; PA15/PB3/PB4 are JTDI/
   JTDO/NJTRST after reset and are used by SPI1-alt/SPI3-alt/SPI6-alt.
7. **LED**: A1's `board.c` chooses the board LED pin (commonly PB0 or PB7 on H743VIT6
   boards — check the specific board schematic; the Nucleo-144 H743ZI uses PB0/PB7/B14;
   not fixed here).

## 5. Default instance choice for examples (proposal to A1)

| Example | Instance | Pins | Wiring |
|---|---|---|---|
| `uart_echo` | USART1 | PA9 (TX), PA10 (RX) | USB-UART adapter / ST-Link VCP |
| `spi_loopback_master` | SPI1 | PA5 (SCK), PA6 (MISO), PA7 (MOSI) + GPIO CS (PA4) | jumper MOSI↔MISO |
| `i2c_scan` / `i2c_mem` | I2C1 | PB6 (SCL), PB7 (SDA) | pull-ups to 3.3 V; device on bus |
| `dma_mem2mem` | DMA1 stream 0 (DMAMUX1 request 0 = no request, MEM2MEM) | none | reports via USART1 |
| `can_loopback` | FDCAN1 | PA11 (RX), PA12 (TX) or PB8/PB9 | internal loopback (`TEST.LBCK`), no transceiver; USB connector on PA11/PA12 must not be used simultaneously |
