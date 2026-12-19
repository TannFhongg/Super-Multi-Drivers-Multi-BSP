# Clock tree — BlackPill (STM32F411CEU6, WeAct, Cortex-M4F)

Sources: RM0383 Rev 4 §6.2 (clock tree, APB1 ≤ 50 MHz, APB2 ≤ 100 MHz),
§6.3.1–§6.3.3 (RCC_CR/PLLCFGR/CFGR), §3.4.1 Table 5 (FLASH_ACR wait states),
§5.4.1 (PWR_CR.VOS), §5.4.2 (PWR_CSR.VOSRDY); DS10314 Rev 8 Table 37 (HSE 4–26 MHz).
Board: WeAct BlackPill (25 MHz HSE crystal, PC13 LED active low).
Implementation: `boards/blackpill/board.c`, `boards/blackpill/board_config.h`.

## 1. Tree

```
HSE 25 MHz
  └─ PLLSRC=1 (HSE), PLLM=25 → 1 MHz VCO input (1..2 MHz allowed)
       └─ PLLN=200 → VCO = 200 MHz (100..432 MHz allowed)
            └─ PLLP=2 (00b) → SYSCLK = 100 MHz
                 └─ SW=10 (PLL) → SYSCLK 100 MHz
                      ├─ HPRE=0xxx (/1)  → HCLK 100 MHz
                      │    ├─ APB1 PPRE1=100 (/2) → PCLK1 50 MHz (max 50 MHz)
                      │    ├─ APB2 PPRE2=0xx (/1) → PCLK2 100 MHz (max 100 MHz)
                      │    └─ SysTick: HCLK/1000 = 100000 cycles → 1 ms
                      └─ PLLQ=4 → 50 MHz (not routed to any peripheral in P0)
```

| Clock | Frequency | Where used |
|---|---|---|
| SYSCLK / HCLK | 100 MHz | CPU, DMA1/DMA2, SysTick source |
| PCLK1 | 50 MHz | USART2, SPI2/3, I2C1/2/3 |
| PCLK2 | 100 MHz | USART1/6, SPI1/4/5 |

Voltage scaling: `PWR_CR.VOS = 11` (Scale 1, fHCLK ≤ 100 MHz), enabled by
setting `RCC_APB1ENR.PWREN` and reading it back first. Reset value is Scale 2
(≤ 84 MHz), so Scale 1 is mandatory for 100 MHz. Per RM0383 §5.4.1, `VOS[1:0]`
must be written while the main PLL is off (`PLLON = 0`, `PLLRDY = 0`), and
`PWR_CSR.VOSRDY` only asserts once the PLL is enabled (`PLLON = 1`).

## 2. Constraints checked at compile time (`_Static_assert` in `board.c`)

| Constraint | Limit | Source |
|---|---|---|
| HSE | 4–26 MHz | DS10314 Table 37 |
| PLLM | 2..63, VCO input 1–2 MHz | RM0383 §6.3.2 |
| PLLN | 50..432, VCO output 100–432 MHz | RM0383 §6.3.2 |
| PLLP | 2, 4, 6, 8 | RM0383 §6.3.2 |
| SYSCLK | = VCO / PLLP ≤ 100 MHz | RM0383 §6.2, DS10314 Table 112 |
| APB1 | ≤ 50 MHz | RM0383 §6.2 |
| APB2 | ≤ 100 MHz | RM0383 §6.2 |
| Flash latency | 3 WS when 90 < HCLK ≤ 100 MHz (2.7–3.6 V) | RM0383 §3.4.1 Table 5 |

Note: the F401CC variant (84 MHz max) is not selected by this build; it needs
a different PLLN/VOS table (ADR-0010).

## 3. Startup sequence (`blackpill_clock_init`)

1. Verify `SWS == HSI` and PLL off (`PLLON = 0`, `PLLRDY = 0`); if active or not
   on HSI, run `blackpill_clock_fallback()` first and confirm `PLLRDY == 0`.
2. Enable `RCC_APB1ENR.PWREN` and read back `RCC_APB1ENR`; write `PWR_CR.VOS = 11`
   (Scale 1) while PLL is off (do **not** poll `PWR_CSR.VOSRDY` yet).
3. `RCC_CR.HSEON = 1`, wait `HSERDY` bounded.
4. `FLASH_ACR.LATENCY = 3`, enable `PRFTEN`, `ICEN`, `DCEN` (ART accelerator), read back `FLASH_ACR`.
5. Verify PLL off, program `RCC_PLLCFGR` (PLLM=25, PLLN=200, PLLP=00 (÷2), PLLSRC=HSE, PLLQ=4), set `RCC_CR.PLLON = 1`, then confirm both `PLLRDY` and `PWR_CSR.VOSRDY` bounded.
6. `RCC_CFGR`: HPRE=/1, PPRE1=/2, PPRE2=/1.
7. `RCC_CFGR.SW = PLL`, wait `(RCC_CFGR & SWS_Msk) == SWS_PLL`.

Failure handling: on any bounded wait failure (including `HSERDY`, `PLLRDY`,
`VOSRDY`, or `SWS`), the BSP ensures `HSIRDY` and confirms `SWS == HSI` before
restoring `/1` prescalers, 0 WS flash latency, and turning off `PLLON`/`HSEON`
(waiting bounded for `PLLRDY == 0`); `board_clock_hz()` then reports 16 MHz everywhere.
If HSI readiness, `SWS == HSI`, or `PLLRDY == 0` fails to confirm, flash latency
and dividers stay unchanged, reported clocks drop to 0 Hz, and SysTick stays off. `UNTESTED-HW`.

## 4. Pins / AF chosen (`board_pinmux`, DS10314 Table 9, UFQFPN48-bonded only)

| Peripheral | Pin | AF | Notes |
|---|---|---|---|
| USART1 TX / RX | PA9 / PA10 | AF7 | default |
| USART2 TX / RX | PA2 / PA3 | AF7 | default |
| SPI1 SCK/MISO/MOSI | PA5 / PA6 / PA7 | AF5 | default |
| SPI2 SCK/MISO/MOSI | PB13 / PB14 / PB15 | AF5 | default |
| SPI3 SCK/MISO/MOSI | PB3 / PB4 / PB5 | AF6 | JTAG pins; released by MODER=AF |
| I2C1 SCL / SDA | PB6 / PB7 | AF4 | open-drain + external pull-ups |
| LED | PC13 | GPIO out | active low |

Not configured on BlackPill UFQFPN48: USART6 (PA11/PA12 are USB; PC6/PC7 not
bonded), I2C2/I2C3 (PB11/PC9 not bonded), SPI4/SPI5 (PE*/PF* not bonded).
`board_periph_clock_hz()` still reports the bus clock for those instances; the
drivers/BSP may return `MDRV_ERR_UNSUPPORTED` where no pins exist (OQ-14).
No CAN: `MDRV_HAS_CAN = 0`, `MDRV_ENABLE_CAN` forced OFF by CMake with a
status message.

## 5. Hardware status

`UNTESTED-HW`.
