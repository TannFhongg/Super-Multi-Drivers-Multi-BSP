# Clock tree — BluePill (STM32F103C8T6, Cortex-M3)

Sources: RM0008 Rev 21 §7.2 (clock tree), §7.3.1–§7.3.2 (RCC_CR/RCC_CFGR),
§3.3.3 (FLASH_ACR wait states); DS5319 Rev 20 Table 22 (HSE 4–16 MHz,
tSU(HSE) 2 ms typ), Table 27 (PLL fPLL_IN 1–25 MHz, fPLL_OUT 16–72 MHz).
Implementation: `boards/bluepill/board.c`, constants `boards/bluepill/board_config.h`.

## 1. Tree

```
HSE 8 MHz (OSC_IN/OSC_OUT crystal)
  └─ PLLSRC=1, PLLXTPRE=0, PLLMUL=0111 (x9)   [RM0008 §7.3.2]
       └─ PLLCLK = 72 MHz  (<= 72 MHz limit)
            └─ SW=10 (PLL) ── SYSCLK 72 MHz
                 ├─ HPRE=0xxx (/1)  → HCLK  72 MHz
                 │    ├─ APB1 PPRE1=100 (/2) → PCLK1 36 MHz  (max 36 MHz)
                 │    ├─ APB2 PPRE2=0xx (/1) → PCLK2 72 MHz  (max 72 MHz)
                 │    └─ SysTick: HCLK/1000 = 72000 cycles → 1 ms
                 └─ (no ADC/USB clock configured)
```

| Clock | Frequency | Where used |
|---|---|---|
| SYSCLK / HCLK | 72 MHz | CPU, DMA1, SysTick source |
| PCLK1 | 36 MHz | USART2/3, SPI2, I2C1/2, CAN1 |
| PCLK2 | 72 MHz | USART1, SPI1 |

`board_clock_hz()` and `board_periph_clock_hz()` return these values after
`board_init()` (stored in RAM, not recomputed from registers).

## 2. Constraints checked at compile time (`_Static_assert` in `board.c`)

| Constraint | Limit | Source |
|---|---|---|
| HSE range | 4–16 MHz | DS5319 Table 22 |
| PLLMUL | x2..x16 | RM0008 §7.3.2 |
| SYSCLK | = HSE × PLLMUL, ≤ 72 MHz | RM0008 §7.3.2 |
| APB1 | ≤ 36 MHz | RM0008 §7.2 |
| APB2 | ≤ 72 MHz | RM0008 §7.2 |
| Flash latency | 2 WS when 48 < SYSCLK ≤ 72 MHz | RM0008 §3.3.3 |

## 3. Startup sequence (`bluepill_clock_init`)

1. `RCC_CR.HSEON = 1`, wait `HSERDY` with bounded spin (`BOARD_HSE_SPIN_LIMIT`).
2. `FLASH_ACR.LATENCY = 2` (010b), `PRFTBE = 1`, read back.
3. `RCC_CFGR`: `PLLSRC=HSE`, `PLLMUL=x9` (encoded `7 = BOARD_PLL_MUL - 2`), wait `PLLRDY` bounded, then `HPRE=/1`, `PPRE1=/2`, `PPRE2=/1`.
4. `RCC_CFGR.SW = PLL`, wait `(RCC_CFGR & SWS_Msk) == SWS_PLL`.

Failure handling: on any bounded wait failure (HSE, PLL, or `SWS == PLL`), the
BSP enables HSI, waits for `HSIRDY`, requests `SW = HSI`, and confirms
`SWS == HSI` before restoring `/1` prescalers, 0 WS flash latency, and turning
off `PLLON`/`HSEON`; `board_clock_hz()` then reports 8 MHz on all buses. If HSI
readiness or `SWS == HSI` fails to confirm, flash latency and dividers are left
untouched, `board_clock_hz()`/`board_periph_clock_hz()` report 0 Hz, and
SysTick stays off. This fallback is `UNTESTED-HW`.

## 4. Flash / memory

- `FLASH_ACR.LATENCY = 2` (48 < SYSCLK ≤ 72 MHz), prefetch enabled (RM0008 §3.3.3).
- Flash 64 KB at 0x08000000; clones with 128 KB: `-DMDRV_FLASH_KB=128`
  (adds `-Wl,--defsym=__flash_kb=128`).
- RAM 20 KB at 0x20000000; `.dma_buffer` section is placed in the same SRAM.

## 5. Pins / AF chosen (`board_pinmux`, RM0008 §9.3, DS5319 Table 5)

| Peripheral | Pin | Function | F1 nibble (CNF:MODE) |
|---|---|---|---|
| USART1 TX / RX | PA9 / PA10 | AF PP 50 MHz / input floating | 0xB / 0x4 |
| USART2 TX / RX | PA2 / PA3 | AF PP / input floating | 0xB / 0x4 |
| USART3 TX / RX | PB10 / PB11 | AF PP / input floating | 0xB / 0x4 |
| SPI1 SCK / MISO / MOSI | PA5 / PA6 / PA7 | AF PP / input floating / AF PP | 0xB / 0x4 / 0xB |
| SPI2 SCK / MISO / MOSI | PB13 / PB14 / PB15 | AF PP / input floating / AF PP | 0xB / 0x4 / 0xB |
| I2C1 SCL / SDA | PB6 / PB7 | AF open-drain 50 MHz | 0xF |
| I2C2 SCL / SDA | PB10 / PB11 | AF open-drain 50 MHz (conflicts USART3) | 0xF |
| CAN1 RX / TX | PA11 / PA12 | input floating / AF PP (shares pins with USB) | 0x4 / 0xB |
| LED | PC13 | output push-pull 2 MHz, active low | 0x2 |

No AFIO remaps are used; `RCC_PERIPH_AFIO` is not needed for the default mappings.
The USB peripheral and its clock are never enabled, so the CAN1/USB shared SRAM
conflict (RM0008 §24.3) is avoided by keeping USB off.

## 6. Hardware status

`UNTESTED-HW`: the clock tree, SysTick and LED blink were compiled and linked
but not observed on a physical BluePill.
