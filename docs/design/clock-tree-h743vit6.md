# Clock tree — H743VIT6 (STM32H743VIT6, LQFP100, Cortex-M7)

Sources: RM0433 Rev 9 §8.5 (clock generation), §8.5.8 Table 60 (kernel clock
distribution), §8.7.2 (RCC_CR), §8.7.7 (RCC_CFGR), §8.7.8–§8.7.10
(D1CFGR/D2CFGR/D3CFGR), §8.7.11 (RCC_PLLCKSELR), §8.7.12 (RCC_PLLCFGR),
§8.7.13 (RCC_PLL1DIVR), §8.7.20–§8.7.22 (D2CCIP1R/D2CCIP2R/D3CCIPR),
§6.4.4 (VOS0 activation), §6.8.4 (PWR_CR3), §4.3.8 Table 17 (FLASH_ACR),
§2.3.1 Table 7 (memory map), §2.1.6 (DMA1/DMA2 reach);
DS12110 Rev 11 Table 112 (fCPU/fHCLK/fPCLK limits), Table 34 (HSE 4–48 MHz).
Board (ADR-0010): DevEBox STM32H743VIT6 board (LQFP100), 25 MHz HSE on
PH0/PH1 (P0 clock configuration; crystal not measured), LED PE3 active high
(P0 blink user-confirmed), USB-C on PA11/PA12. P0 assumed a WeAct CoreBoard;
the binary configuration is unchanged so P0 behavior is preserved. DevEBox
board-level pin routing (including whether an on-board USB-UART bridge shares
PA9/PA10) still needs schematic confirmation.
Implementation: `boards/h743vit6/board.c`, `boards/h743vit6/board_config.h`.

## 1. Tree

```
HSE 25 MHz (PH0/PH1 crystal)
  └─ PLLSRC=10 (HSE), DIVM1=5 → ref 5 MHz (PLL1RGE=10b: 4–8 MHz)
       └─ DIVN1=192 (encoded 191), FRACN1=0 → VCO 960 MHz (wide range 192–960)
            ├─ DIVP1=2 (encoded 1) → pll1_p_ck 480 MHz = SYSCLK
            └─ DIVQ1=8 (encoded 7) → pll1_q_ck 120 MHz (SPI1–3, FDCAN1/2)
                 └─ SW=011 (PLL1) → sys_ck 480 MHz
                      ├─ D1CPRE=/1 → rcc_c_ck (CPU) 480 MHz, SysTick 480000/ms
                      ├─ HPRE=/2   → rcc_hclk3 / rcc_aclk 240 MHz (max 240)
                      ├─ D1PPRE=/2 → rcc_pclk3 120 MHz
                      ├─ D2PPRE1=/2 → rcc_pclk1 120 MHz (max 120)
                      ├─ D2PPRE2=/2 → rcc_pclk2 120 MHz (max 120)
                      └─ D3PPRE=/4  → rcc_pclk4 60 MHz (max 100 per DS12110 diagram)
```

### Kernel clocks (`board_periph_clock_hz`)

| Peripheral | Mux field | Selection | Frequency |
|---|---|---|---|
| I2C1–3 | `D2CCIP2R.I2C123SEL=00` | rcc_pclk1 | 120 MHz |
| I2C4 | `D3CCIPR.I2C4SEL=00` | rcc_pclk4 | 60 MHz |
| SPI1–3 | `D2CCIP1R.SPI123SEL=000` | pll1_q_ck | 120 MHz |
| SPI4–5 | `D2CCIP1R.SPI45SEL=000` | rcc_pclk2 | 120 MHz |
| SPI6 | `D3CCIPR.SPI6SEL=000` | rcc_pclk4 | 60 MHz |
| USART1, USART6 | `D2CCIP2R.USART16SEL=000` | rcc_pclk2 | 120 MHz |
| USART2/3, UART4/5/7/8 | `D2CCIP2R.USART28SEL=000` (RM0433 name `USART234578SEL`) | rcc_pclk1 | 120 MHz |
| FDCAN1/2 | `D2CCIP1R.FDCANSEL=01` | pll1_q_ck | 120 MHz |
| DMA1/2 | AHB (no kernel mux) | rcc_hclk | 240 MHz |

RM0433 Table 60 limits at VOS0: I2C 125 MHz, SPI1–3 200 MHz, SPI4–5/6 125 MHz,
USART 125 MHz, FDCAN 125 MHz — all selections are within limits.

## 2. Constraints checked at compile time (`_Static_assert` in `board.c`)

| Constraint | Limit | Source |
|---|---|---|
| HSE | 4–48 MHz | DS12110 Table 34 |
| DIVM1 | 1..63; ref 1–16 MHz | RM0433 §8.7.11, §8.7.13 |
| PLL1RGE | 10b ↔ ref 4–8 MHz | RM0433 §8.7.12 |
| DIVN1 | 4..512; VCO wide 192–960 MHz | RM0433 §8.7.13 |
| DIVP1 | even 2..128 | RM0433 §8.7.13 |
| CPU clock | ≤ 480 MHz (VOS0) | DS12110 Table 112 |
| HCLK | ≤ 240 MHz (VOS0) | DS12110 Table 112 |
| APB1–4 | ≤ 120 MHz (VOS0) | DS12110 Table 112 |
| Flash latency | 4 WS, WRHIGHFREQ=10b for 225 < AXI ≤ 240 MHz at VOS0 | RM0433 Table 17 |

## 3. Startup sequence (`board_early_init` + `h7_clock_init`)

`board_early_init()` (called by `Reset_Handler` before `.data`/`.bss`):
if `PWR_CSR1.ACTVOSRDY == 0` (Run* mode after POR), write `PWR_CR3` with
`LDOEN=1, BYPASS=0, SCUEN=1` (write-once lower byte, RM0433 §6.8.4) and wait
`ACTVOSRDY` bounded (RM0433 §6.4.2).

`board_init()` first configures the MPU (see §5), then `h7_clock_init()`:

1. `RCC_CR.HSEON = 1`, wait `HSERDY` bounded.
2. `PWR_D3CR.VOS = 11` (VOS1), wait `PWR_D3CR.VOSRDY`.
3. `RCC_APB4ENR.SYSCFGEN = 1`; `SYSCFG_PWRCR.ODEN = 1` (VOS0); wait
   `PWR_CSR1.ACTVOSRDY` (RM0433 §6.4.4).
4. `FLASH_ACR.LATENCY = 4`, `WRHIGHFREQ = 10b`, read back (RM0433 §4.3.8).
5. `RCC_PLLCKSELR`: PLLSRC=HSE, DIVM1=5.
6. `RCC_PLLCFGR`: PLL1RGE=10b, PLL1VCOSEL=0 (wide), PLL1FRACEN=0, DIVP1EN=1,
   DIVQ1EN=1.
7. `RCC_PLL1DIVR`: N1=191, P1=1, Q1=7 (factors − 1).
8. `RCC_CR.PLL1ON = 1`, wait `PLL1RDY` bounded.
9. Prescalers `D1CFGR` (D1CPRE=/1, HPRE=/2, D1PPRE=/2), `D2CFGR`
   (D2PPRE1=/2, D2PPRE2=/2), `D3CFGR` (D3PPRE=/4).
10. Kernel muxes: `D2CCIP1R` SPI123SEL=000, FDCANSEL=01; `D2CCIP2R` all 000;
    `D3CCIPR` all 000.
11. `RCC_CFGR.SW = 011` (PLL1), wait `(RCC_CFGR & SWS_Msk) == SWS_PLL1`.

Failure handling: on any bounded wait failure, the BSP ensures `HSIRDY` (and
`HSIDIV=/1`) and confirms `SWS == HSI` before restoring `/1` bus prescalers,
writing 4 WS flash latency, and turning off `PLL1ON`/`HSEON`. CPU/HCLK/APB
clocks then report 64 MHz, while `pll1_q_ck`-derived kernel clocks (`SPI1-3`,
`FDCAN1/2`) report `0 Hz` because `pll1_q_ck` is unavailable. If HSI
readiness or `SWS == HSI` fails to confirm, flash latency and dividers stay
unchanged, all reported clocks drop to 0 Hz, and SysTick stays off. `UNTESTED-HW`.

## 4. Pins / AF chosen (`board_pinmux`, DS12110 Rev 11 Table 10, LQFP100 only)

| Peripheral | Pin | AF | Notes |
|---|---|---|---|
| USART1 TX / RX | PA9 / PA10 | AF7 | default LQFP100 pins; UART review keeps same pins as P0 (DevEBox routing to confirm) |
| USART2 TX / RX | PA2 / PA3 | AF7 | default |
| USART3 TX / RX | PB10 / PB11 | AF7 | default |
| UART4 TX / RX | PA0 / PA1 | AF8 | LQFP100 default |
| UART5 TX / RX | PB13 / PB5 | AF14 | LQFP100 default; PB13 conflicts SPI2_SCK |
| USART6 TX / RX | PC6 / PC7 | AF7 | default |
| UART7 TX / RX | PE8 / PE7 | AF7 | |
| UART8 TX / RX | PE1 / PE0 | AF8 | LQFP100 default |
| SPI1 SCK/MISO/MOSI | PA5 / PA6 / PA7 | AF5 | |
| SPI2 SCK/MISO/MOSI | PB13 / PB14 / PB15 | AF5 | |
| I2C1 SCL / SDA | PB6 / PB7 | AF4 | open-drain + external pull-ups |
| I2C2 SCL / SDA | PB10 / PB11 | AF4 | open-drain |
| FDCAN1 RX / TX | PA11 / PA12 | AF9 | shares pins with USB-C |
| LED | PE3 | GPIO out | active high (ADR-0010, P0 blink user-confirmed) |

SPI5 is not bonded on LQFP100 (only PF/PH/PJ/PK) → not configured. I2C3/4,
SPI3/4/6 have no default pin table entry in `board_pinmux` in P0
(A2 pinmap request; add on demand in P2). P1 added UART4/5/8 so all H743
UART instances in `caps.h` have LQFP100-bonded pins; DevEBox header routing
of these pins remains an open verification item (ADR-0010, A2 OQ-21).

## 5. Memory, MPU and DMA

- Linker: `.isr_vector`/`.text`/`.rodata` in FLASH (0x08000000, 2 MB);
  `.data`/`.bss`/stack in DTCM (0x20000000, 128 KB); `.dma_buffer` (NOLOAD,
  32-byte aligned) in D2 SRAM1 (0x30000000, 128 KB).
- MPU region 0 in `board_init()`: 0x30000000, 128 KB, normal non-cacheable
  (TEX=001, C=0, B=0), AP=full, executable; `PRIVDEFENA=1`.
- `board_dma_addr_ok()` accepts 32-byte aligned ranges in AXI SRAM
  (0x24000000–0x2407FFFF) or D2 SRAM1/2/3 (0x30000000–0x30047FFF); DTCM, ITCM
  and SRAM4 are rejected for DMA1/DMA2 (RM0433 §2.1.6, Table 3).
- The D-cache is not enabled by the BSP in P0; `mdrv_dma_cache_*` remain safe
  no-ops/clean-invalidate and are tested on host with hooks.

## 6. Hardware status

`UNTESTED-HW`.
