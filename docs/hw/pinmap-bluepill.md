# Pinmap — BluePill (STM32F103C8T6, LQFP48)

Sources: DS5319 Rev 20 Table 5 (medium-density pin definitions, pages 28–32); RM0008
Rev 21 §9.3.8–§9.3.10 (AFIO remaps), §9.4.2 (`AFIO_MAPR` bits); ES096 2.3.1
(USART1_RTS / CAN_TX on PA12). GPIO is configured by the BSP (`board_pinmux`), not by
drivers; this file is the request to A1 for the `boards/bluepill/` pin tables.

## 1. GPIO configuration rules (F1)

- Output alternate function (push-pull, 50 MHz): `GPIOx_CRL/CRH` `MODE=11`, `CNF=10`
  (AF push-pull); input floating: `MODE=00`, `CNF=01` (RM0008 §9.2.1–§9.2.2).
- I2C pins: `CNF=11` (alternate function open-drain) with external pull-ups to 3.3 V
  (2.2–4.7 kΩ typical; DS5319 Table 41 allows up to 400 pF bus capacitance).
- SPI SCK/MOSI/NSS: AF push-pull output; MISO: input floating (or AF input).
- USART TX: AF push-pull output; USART RX: input floating (or pull-up).
- `AFIO` clock (`RCC_APB2ENR.AFIOEN`) must be enabled before any remap write;
  `RCC_PERIPH_AFIO` in `src/port/common/rcc_periph.h`.
- SWJ: PA13 (SWDIO) / PA14 (SWCLK) must remain in SWD mode; JTAG pins PA15/PB3/PB4 are
  released only with `AFIO_MAPR.SWJ_CFG = 010` (JTAG-DP disabled, SW-DP enabled) —
  required if SPI1 remap (PA15/PB3/PB4) or PB3/PB4 functions are used (RM0008 §9.4.2
  `SWJ_CFG`).

## 2. Recommended pins per peripheral (default mapping, no remap unless noted)

| Peripheral | Signal | Pin | AF / mode | Notes |
|---|---|---|---|---|
| USART1 | TX | PA9 | AF PP 50 MHz | default (no remap) |
| USART1 | RX | PA10 | input floating | |
| USART1 (remap) | TX/RX | PB6/PB7 | AF PP / input | `AFIO_MAPR.USART1_REMAP = 1` |
| USART2 | TX | PA2 | AF PP | default |
| USART2 | RX | PA3 | input floating | |
| USART3 | TX | PB10 | AF PP | default |
| USART3 | RX | PB11 | input floating | |
| USART3 (partial remap) | TX/RX | PC10/PC11 | AF PP / input | `USART3_REMAP = 01` (64-pin package has PC10/PC11) |
| SPI1 | SCK/MISO/MOSI | PA5 / PA6 / PA7 | AF PP / input / AF PP | default; PA4 (SPI1_NSS) can be used as a GPIO chip-select for software CS |
| SPI1 (remap) | SCK/MISO/MOSI | PB3 / PB4 / PB5 | AF PP / input / AF PP | `SPI1_REMAP = 1`; requires SWJ JTAG disable (`SWJ_CFG=010`) and `AFIO_MAPR` write |
| SPI2 | SCK/MISO/MOSI | PB13 / PB14 / PB15 | AF PP / input / AF PP | default (RM0008 Table 5: PB13 SPI2_SCK, PB14 SPI2_MISO, PB15 SPI2_MOSI) |
| I2C1 | SCL/SDA | PB6 / PB7 | AF open-drain | default; conflicts with USART1 remap (PB6/PB7) |
| I2C1 (remap) | SCL/SDA | PB8 / PB9 | AF open-drain | `I2C1_REMAP = 1` |
| I2C2 | SCL/SDA | PB10 / PB11 | AF open-drain | default; conflicts with USART3 (PB10/PB11) |
| CAN1 | RX/TX | PA11 / PA12 | input floating / AF PP | default; **shares PA11/PA12 with USB D−/D+** |
| CAN1 (remap) | RX/TX | PB8 / PB9 | input floating / AF PP | `CAN_REMAP = 10`; conflicts with I2C1 remap (PB8/PB9) |
| CAN1 (remap) | RX/TX | PD0 / PD1 | input floating / AF PP | `CAN_REMAP = 11`; PD0/PD1 not bonded on LQFP48 (100/144-pin only) — not usable on BluePill |
| DMA1 | — | — | — | no pins |

## 3. Conflicts and constraints (important for examples)

1. **CAN1 vs USB (PA11/PA12)**: the BluePill's USB D−/D+ pins are PA11/PA12, the same
   pins as CAN1_RX/CAN1_TX (default mapping). Additionally the bxCAN and USB device
   share the same 512-byte SRAM and cannot be used concurrently (RM0008 §24.3: "The USB
   and CAN can be used in the same application but not at the same time"). The BSP keeps
   USB disabled; CAN examples must state that the USB port is unusable while CAN runs.
   If USB is required, CAN can be remapped to PB8/PB9 (`CAN_REMAP=10`), which then
   conflicts with I2C1 remap and with PB8/PB9 used as GPIO.
2. **ES096 2.3.1 (USART1_RTS and CAN_TX)**: when USART1 is clocked and CAN is not
   clocked and PA12 is configured as AF output, PA12 is driven by USART1_RTS even if
   CAN_TX is unused. Workaround: do not configure PA12 as AF output when using USART1
   without CAN; or keep CAN clock enabled.
3. **SPI1 remap vs SWJ**: PB3/PB4 are JTDO/JTRST after reset; the BSP must set
   `SWJ_CFG=010` before using them, and PA15/PB3/PB4 are unavailable for debug.
4. **I2C1 (PB6/PB7) vs USART1 remap (PB6/PB7)**: mutually exclusive.
5. **I2C2 (PB10/PB11) vs USART3 (PB10/PB11)**: mutually exclusive (I2C2 has no remap on
   F103).
6. **SPI2 (PB13/PB14/PB15) vs USART3 CK/CTS/RTS (PB12/PB13/PB14)**: USART3 TX/RX
   (PB10/PB11) do not conflict with SPI2, but CTS/RTS/CK do.
7. **I2C1/I2C2 pin choice for examples**: `i2c_scan` default I2C1 PB6/PB7; if the
   board also uses USART1 default (PA9/PA10) there is no conflict.
8. **CAN loopback example** (no transceiver): PA11/PA12 still need to be configured as
   CAN AF or left unconnected; internal loopback (`LBKM=1`) works without external
   wiring; the USB port must stay unused.
9. **LED**: PC13 is the BluePill on-board LED (active low); owned by A1's `board.c`.

## 4. Default instance choice for examples (proposal to A1)

| Example | Instance | Pins | Wiring |
|---|---|---|---|
| `uart_echo` | USART1 | PA9 (TX), PA10 (RX) | USB-UART adapter on PA9/PA10 (or ST-Link VCP if wired) |
| `spi_loopback_master` | SPI1 | PA5 (SCK), PA6 (MISO), PA7 (MOSI) + GPIO CS (e.g. PA4) | jumper MOSI↔MISO; CS optional |
| `i2c_scan` / `i2c_mem` | I2C1 | PB6 (SCL), PB7 (SDA) | 4.7 kΩ pull-ups to 3.3 V; device on bus |
| `dma_mem2mem` | DMA1 ch1 | none | none (reports via USART1 or LED) |
| `can_loopback` | CAN1 | PA11 (RX), PA12 (TX) | internal loopback, no transceiver; USB port unused |
