# Clock requirements (per family, with H7 kernel-clock muxes)

Sources: RM0008 Rev 21 §7 (RCC); RM0383 Rev 4 §6 (RCC); RM0433 Rev 9 §8.5.8 (kernel
clock selection, Table 60), §8.5.10 (peripheral allocation), §8.7.8–§8.7.10
(D1CFGR/D2CFGR/D3CFGR), §8.7.19–§8.7.22 (RCC_D1CCIPR, RCC_D2CCIP1R, RCC_D2CCIP2R,
RCC_D3CCIPR), §8.7.41/§8.7.43 (clock enables); datasheets DS5319/DS10314/DS12110 for
maximum frequencies.

The driver contract is `board_periph_clock_hz(mdrv_periph_t p, uint8_t instance)`
(A1 `include/mdrv/board.h`): it must return the **actual kernel clock** feeding the
peripheral (after any mux and before any in-peripheral prescaler such as USART PRESC or
I2C TIMINGR.PRESC).

## 1. F1 (BluePill, STM32F103C8T6)

No kernel-clock mux: peripherals are clocked by the APB/AHB bus they sit on.

| Peripheral | Bus | Max bus clock | Notes |
|---|---|---|---|
| USART1, SPI1 | APB2 (PCLK2) | 72 MHz | |
| USART2, USART3, SPI2, I2C1, I2C2, CAN1 | APB1 (PCLK1) | 36 MHz | RM0008 §7.2 (APB1 max 36 MHz at 72 MHz SYSCLK) |
| DMA1 | AHB (HCLK) | 72 MHz | |

- I2C v1: `FREQ` field requires 2..50 MHz PCLK1; Sm needs PCLK1 >= 2 MHz, Fm needs
  PCLK1 >= 4 MHz (RM0008 §26.6.8, DS5319 Table 41 note 2).
- USART v1: BRR formula uses PCLK1/PCLK2 (`baud = f_CK / BRR` for OVER16, RM0008
  §27.3.4); fractional `USARTDIV >= 1` (i.e. raw `BRR >= 0x10`) limits the maximum baud
  to `f_CK / 16` (RM0383 §19.3.4: "the maximum speed is limited to maximum fPCLK/16");
  OVER8 is not available on F1. RM0008 does not state a numeric USARTDIV minimum; the
  fPCLK/16 limit is the operative bound (see `timing-uart.md` §2).
- CAN bxCAN: APB1 clock; timing formula in `timing-can.md`.
- A1's proposed clock tree (00 §2, 01 §3): HSE 8 MHz → PLL ×9 = 72 MHz, APB1 = /2
  (36 MHz), APB2 = /1 (72 MHz). Drivers read the resulting frequencies via
  `board_periph_clock_hz`; no frequency is hardcoded.

## 2. F4 (BlackPill, STM32F411CEU6)

No kernel-clock mux: peripherals use PCLK1/PCLK2.

| Peripheral | Bus | Max bus clock (F411 @ 100 MHz) |
|---|---|---|
| USART1, USART6, SPI1, SPI4, SPI5 | APB2 (PCLK2) | 100 MHz |
| USART2, SPI2, SPI3, I2C1, I2C2, I2C3 | APB1 (PCLK1) | 50 MHz |
| DMA1, DMA2 | AHB1 (HCLK) | 100 MHz |

- RM0383 §6.2: APB1 max 50 MHz, APB2 max 100 MHz (at 100 MHz SYSCLK).
- I2C v1 `FREQ` 2..50 MHz: PCLK1 = 50 MHz fits the 50 MHz limit exactly; at PCLK1 =
  50 MHz the 400 kHz fast mode gives CCR = round(50e6/(3*400e3)) = 42 (`timing-i2c.md`).
- USART v1 supports `OVER8` on F4 (RM0383 §19.3.4, §19.6.4): with OVER8=1 the maximum
  speed is `f_CK / 8` (fractional `USARTDIV >= 1`, raw `BRR >= 0x10`); RM0383 gives
  the fPCLK/16 and fPCLK/8 limits directly and states no numeric USARTDIV minimum.
  The H7 rule (RM0433 §48.5.7 "USARTDIV >= 16" as the raw BRR value) is documented
  separately in `timing-uart.md` §1/§2.
- No CAN on F411 (`MDRV_HAS_CAN=0`).

## 3. H7 (H743VIT6, STM32H743VIT6) — kernel-clock muxes

H7 peripherals have a bus-interface clock (`rcc_pclkX`) and a **kernel clock**
(`*_ker_ck`) selected by RCC_CCIPR registers (RM0433 §8.5.8). Both must be enabled
through the RCC enable bits (`src/port/common/rcc_periph.h`); the kernel clock source
is selected by the mux fields below (A1 configures them in `boards/h743vit6/board.c`).

### 3.1 Mux fields (RM0433 §8.7.20 RCC_D2CCIP1R, §8.7.21 RCC_D2CCIP2R, §8.7.22 RCC_D3CCIPR)

| Peripheral | Mux field (register) | Encoding (reset default in **bold**) |
|---|---|---|
| I2C1, I2C2, I2C3 | `I2C123SEL[1:0]` (D2CCIP2R bits 13:12) | **00 = rcc_pclk1**, 01 = pll3_r_ck, 10 = hsi_ker_ck, 11 = csi_ker_ck |
| I2C4 | `I2C4SEL[1:0]` (D3CCIPR bits 9:8) | **00 = rcc_pclk4**, 01 = pll3_r_ck, 10 = hsi_ker_ck, 11 = csi_ker_ck |
| SPI1, SPI2, SPI3 | `SPI123SEL[2:0]` (D2CCIP1R bits 14:12) | **000 = pll1_q_ck**, 001 = pll2_p_ck, 010 = pll3_p_ck, 011 = I2S_CKIN, 100 = per_ck, others reserved (kernel clock disabled) |
| SPI4, SPI5 | `SPI45SEL[2:0]` (D2CCIP1R bits 18:16) | **000 = APB clock**, 001 = pll2_q_ck, 010 = pll3_q_ck, 011 = hsi_ker_ck, 100 = csi_ker_ck, 101 = hse_ck |
| SPI6 | `SPI6SEL[2:0]` (D3CCIPR bits 30:28) | **000 = rcc_pclk4**, 001 = pll2_q_ck, 010 = pll3_q_ck, 011 = hsi_ker_ck, 100 = csi_ker_ck, 101 = hse_ck |
| USART1, USART6 | `USART16SEL[2:0]` (D2CCIP2R bits 5:3) | **000 = rcc_pclk2**, 001 = pll2_q_ck, 010 = pll3_q_ck, 011 = hsi_ker_ck, 100 = csi_ker_ck, 101 = lse_ck |
| USART2, USART3, UART4, UART5, UART7, UART8 | `USART234578SEL[2:0]` (D2CCIP2R bits 2:0) | **000 = rcc_pclk1**, 001 = pll2_q_ck, 010 = pll3_q_ck, 011 = hsi_ker_ck, 100 = csi_ker_ck, 101 = lse_ck |
| FDCAN1, FDCAN2 | `FDCANSEL[1:0]` (D2CCIP1R bits 29:28) | **00 = hse_ck**, 01 = pll1_q_ck, 10 = pll2_q_ck, 11 = reserved (kernel clock disabled) |

### 3.2 Requested configuration for `board_init()` and `board_periph_clock_hz()`

| Peripheral | Recommended source | Why | `board_periph_clock_hz()` returns |
|---|---|---|---|
| I2C1–3 | reset default `I2C123SEL=000` → rcc_pclk1 | no mux change; must satisfy I2C clock requirements (below) | `rcc_pclk1` (e.g. 120 MHz) |
| I2C4 | reset default `I2C4SEL=00` → rcc_pclk4 | same | `rcc_pclk4` |
| SPI1–3 | either keep reset default `pll1_q_ck` (then report its real frequency) **or** switch `SPI123SEL` to an allowed source; **`pclk2` is not an option for SPI123SEL** | reset default is pll1_q_ck, not pclk2 (corrects the proposal in `REQ-ARCH-DRV-001` §3) | actual `spi_ker_ck` |
| SPI4–5 | reset default `SPI45SEL=000` → APB clock (`rcc_pclk2`; RM0433 Table 60 lists "APB clock") | no change | `rcc_pclk2` |
| SPI6 | reset default `SPI6SEL=000` → rcc_pclk4 | no change | `rcc_pclk4` |
| USART1, USART6 | reset default `USART16SEL=000` → rcc_pclk2 | no change | `rcc_pclk2` |
| USART2/3, UART4/5/7/8 | reset default `USART234578SEL=000` → rcc_pclk1 | no change | `rcc_pclk1` |
| FDCAN1/2 | `FDCANSEL=01` → `pll1_q_ck` (or keep reset default `hse_ck` if PLL1 Q is not configured) | FDCAN needs a stable, known kernel clock; `hse_ck` reset default is also valid if HSE is used | actual `fdcan_ker_ck` |
| DMA1/2 | no kernel clock (AHB) | `DMAMUX1` shares `DMA1EN`/`DMA2EN` (RM0433 §8.7.41) | `hclk` (not used by timing math) |

Constraints the driver checks at init (`MDRV_ERR_ARG` on failure):

- **I2C (RM0433 §47.4.3)**: `t_I2CCLK < (t_LOW - t_filters) / 4` and `t_I2CCLK <
  t_HIGH`; `t_PCLK < (4/3) * t_SCL`; ES0392 2.19.3: `i2c_ker_ck >= 4 MHz` (Sm), `>= 10
  MHz` (Fm), `>= 20 MHz` (Fm+). With pclk1 = 120 MHz these are met for 100 kHz /
  400 kHz / 1 MHz.
- **USART (RM0433 §48.5.7, p. 2034)**: "In case of oversampling by 16 and 8,
  USARTDIV must be greater than or equal to 16." This is the **raw BRR register value
  >= 16 (0x10)** in both modes (for OVER8=0, `BRR = USARTDIV`; for OVER8=1,
  `BRR[15:4] = USARTDIV[15:4]`, `BRR[2:0] = USARTDIV[3:0] >> 1` — RM0433 §48.8.5), NOT
  `16 * USARTDIV >= 16` for OVER8=1 (RM0433's own example `48 MHz / 921 600 OVER8`
  has `BRR = 0x64`). With `PRESC = /1` the max baud is `usart_ker_ck / 16` (OVER16,
  `D >= 16`) or `usart_ker_ck / 8` (OVER8, `D >= 8`, `mantissa >= 1`); PRESC values
  `/1../256` (RM0433 §48.8.14). `baud = usart_ker_ck_pres / D`, `D = BRR` (OVER16) or
  `D = 8*mantissa + frac3` (OVER8).
- **SPI**: `SCK = spi_ker_ck / 2^(MBR+1) <= max_sck_hz`.
- **FDCAN (RM0433 §56.5.7)**: `tq = (NBRP+1)/fdcan_ker_ck`, bit time in 4..81 tq; the
  clock must be known exactly so the bitrate/sample point are exact. With
  `pll1_q_ck` A1 must compute Q from `PLL1DIVR` and report it.
- **DMA**: no timing constraint; `board_periph_clock_hz(MDRV_PERIPH_DMA, 0/1)` may
  return hclk or 0 (not used).

### 3.3 Notes for A1

- `rcc_periph_enable(RCC_PERIPH_DMA1)` / `RCC_PERIPH_DMA2` also enables DMAMUX1; there
  is no separate DMAMUX1 enable bit (RM0433 §8.7.41). `RCC_PERIPH_BDMA` enables
  DMAMUX2 (RM0433 §8.7.43).
- H7 `RCC_APB4ENR` has no PWREN bit (PWR is implicitly allocated; RM0433 §8.5.10); the
  F1/F4 PWREN bit is not present on H7.
- The peripheral allocation (`PERxEN`) must be set before accessing a peripheral's
  registers (RM0433 §8.5.10); `rcc_periph_enable()` does this.
- A1's proposed defaults in `REQ-ARCH-DRV-001` §3 are correct except SPI1–3 (reset
  default `pll1_q_ck`, not `pclk2`) — see `REQ-ARCH-DRV-001` A2 response.
