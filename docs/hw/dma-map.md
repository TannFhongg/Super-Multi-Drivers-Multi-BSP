# DMA request / channel / stream / DMAMUX map (draft)

Sources: RM0008 Rev 21 §13.3.7 (Table 78, Figure 50), RM0383 Rev 4 §9.3.3 (Tables 27, 28),
RM0433 Rev 9 §17.3.2 (Tables 124, 125), §15.3.5. Tables were extracted from the PDFs
with a table-aware extractor (pdfplumber) to avoid column mis-reads; the raw rows are
quoted below.

This map is the input for `src/port/<family>/dma_map_*.c` (P1). Entries marked
**(verify)** are cross-checked against a single RM only and should be re-read on the
PDF before coding.

## 1. F1 — DMA1 fixed channels (RM0008 §13.3.7 Table 78)

Only DMA1 exists on STM32F103C8 (medium-density; RM0008 §13.3.7 note under Table 78:
DMA2 is available only on high/XL-density and connectivity line devices). Requests on
the same channel are logically ORed inside DMA1, so **only one request per channel may
be enabled at a time** (RM0008 §13.3.7).

| Channel | Peripherals (RM0008 Table 78) |
|---|---|
| 1 | ADC1; TIM2_CH3; TIM4_CH1 |
| 2 | SPI1_RX; USART3_TX; TIM1_CH1; TIM2_UP; TIM3_CH3 |
| 3 | SPI1_TX; USART3_RX; TIM1_CH2; TIM3_CH4; TIM3_UP |
| 4 | SPI2/I2S2_RX; USART1_TX; I2C2_TX; TIM1_CH4; TIM1_TRIG; TIM1_COM; TIM4_CH2 |
| 5 | SPI2/I2S2_TX; USART1_RX; I2C2_RX; TIM1_UP; TIM2_CH1; TIM4_CH3 |
| 6 | USART2_RX; I2C1_TX; TIM1_CH3; TIM3_CH1; TIM3_TRIG |
| 7 | USART2_TX; I2C1_RX; TIM2_CH2; TIM2_CH4; TIM4_UP |

Driver-relevant summary:

| Peripheral | TX | RX |
|---|---|---|
| USART1 | DMA1 ch4 | DMA1 ch5 |
| USART2 | DMA1 ch7 | DMA1 ch6 |
| USART3 | DMA1 ch2 | DMA1 ch3 |
| SPI1 | DMA1 ch3 | DMA1 ch2 |
| SPI2 | DMA1 ch5 | DMA1 ch4 |
| I2C1 | DMA1 ch6 | DMA1 ch7 |
| I2C2 | DMA1 ch4 | DMA1 ch5 |

Conflicts to detect (`MDRV_ERR_BUSY` on the DMA handle): every pair sharing a channel,
e.g. USART1_TX / I2C2_TX / SPI2_RX on ch4; USART1_RX / I2C2_RX / SPI2_TX on ch5;
USART2_TX / I2C1_RX on ch7; USART2_RX / I2C1_TX on ch6; SPI1_RX / USART3_TX on ch2;
SPI1_TX / USART3_RX on ch3.

Note: USART3_RX and SPI1_TX are on the same channel (ch3) but **cannot** be used
simultaneously on F1. I2C1 and I2C2 pairs never share a channel with each other, but
I2C1_TX (ch6) conflicts with USART2_RX and I2C1_RX (ch7) with USART2_TX.

## 2. F4 — DMA1 / DMA2 streams × channel (RM0383 §9.3.3 Tables 27, 28)

Each stream selects one of 8 request channels through `DMA_SxCR.CHSEL[2:0]`. A stream
can carry only one channel at a time; two peripherals requesting the same (stream,
channel) conflict. The same request may appear on several (stream, channel) pairs —
choose one.

### 2.1 DMA1 (Table 27)

| Ch \ Stream | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| 0 | SPI3_RX | I2C1_TX | SPI3_RX | SPI2_RX | SPI2_TX | SPI3_TX | - | SPI3_TX |
| 1 | I2C1_RX | I2C3_RX | - | - | - | I2C1_RX | I2C1_TX | I2C1_TX |
| 2 | TIM4_CH1 | - | I2S3_EXT_RX | TIM4_CH2 | I2S2_EXT_TX | I2S3_EXT_TX | TIM4_UP | TIM4_CH3 |
| 3 | I2S3_EXT_RX | TIM2_UP / TIM2_CH3 | I2C3_RX | I2S2_EXT_RX | I2C3_TX | TIM2_CH1 | TIM2_CH2 / TIM2_CH4 | TIM2_UP / TIM2_CH4 |
| 4 | - | - | - | - | - | USART2_RX | USART2_TX | - |
| 5 | - | - | TIM3_CH4 / TIM3_UP | - | TIM3_CH1 / TIM3_TRIG | TIM3_CH2 | - | TIM3_CH3 |
| 6 | TIM5_CH3 / TIM5_UP | TIM5_CH4 / TIM5_TRIG | TIM5_CH1 | TIM5_CH4 / TIM5_TRIG | TIM5_CH2 | I2C3_TX | TIM5_UP | USART2_RX |
| 7 | - | - | I2C2_RX | I2C2_RX | - | - | - | I2C2_TX |

Driver-relevant choices on DMA1 (one valid (stream, ch) per direction):

| Peripheral | TX options | RX options |
|---|---|---|
| USART2 | (6, ch4) | (5, ch4) or (7, ch6) |
| I2C1 | (1, ch0), (6, ch1), (7, ch1) | (0, ch1) or (5, ch1) |
| I2C2 | (7, ch7) | (2, ch7) or (3, ch7) |
| I2C3 | (4, ch3) or (5, ch6) | (1, ch1) or (2, ch3) |
| SPI2 | (4, ch0) | (3, ch0) |
| SPI3 | (5, ch0) or (7, ch0) | (0, ch0) or (2, ch0) |

### 2.2 DMA2 (Table 28)

| Ch \ Stream | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| 0 | ADC1 | - | - | - | ADC1 | - | TIM1_CH1 / TIM1_CH2 / TIM1_CH3 | - |
| 1 | - | - | - | - | - | - | - | - |
| 2 | - | - | SPI1_TX | SPI5_RX | SPI5_TX | - | - | - |
| 3 | SPI1_RX | - | SPI1_RX | SPI1_TX | - | SPI1_TX | - | - |
| 4 | SPI4_RX | SPI4_TX | USART1_RX | SDIO | SPI4_RX | USART1_RX | SDIO | USART1_TX |
| 5 | - | USART6_RX | USART6_RX | SPI4_RX | SPI4_TX | SPI5_TX | USART6_TX | USART6_TX |
| 6 | TIM1_TRIG | TIM1_CH1 | TIM1_CH2 | TIM1_CH1 / TIM1_CH4 / TIM1_TRIG / TIM1_COM | TIM1_UP | TIM1_CH3 | - | - |
| 7 | - | - | - | - | - | SPI5_RX | SPI5_TX | - |

Driver-relevant choices on DMA2:

| Peripheral | TX options | RX options |
|---|---|---|
| USART1 | (7, ch4) | (2, ch4) or (5, ch4) |
| USART6 | (6, ch5) or (7, ch5) | (1, ch5) or (2, ch5) |
| SPI1 | (2, ch2), (3, ch3), (5, ch3) | (0, ch3), (2, ch3) |
| SPI4 | (1, ch4), (4, ch5) | (0, ch4), (3, ch5), (4, ch4) |
| SPI5 | (4, ch2) | (3, ch2), (5, ch7) |

MEM2MEM on F4: **DMA2 only** (RM0383 §9.3.6: "Only the DMA2 controller is able to
perform memory-to-memory transfers", confirmed by the footnote to Figure 26: the DMA1
AHB peripheral port is not connected to the bus matrix). MEM2MEM with circular/direct
FIFO modes is not allowed (RM0383 §9.3.6).

## 3. H7 — DMA1/DMA2 streams + DMAMUX1 request lines (RM0433 §17.3.2 Table 124)

- DMAMUX1 channels 0..7 ↔ DMA1 streams 0..7; channels 8..15 ↔ DMA2 streams 0..7.
- Any stream can select any request line through `DMAMUX1_CxCR.DMAREQ_ID[6:0]`
  (0 = no request; 1..107 per Table 124).
- Requests are **not** tied to a stream, so the driver picks a free stream and programs
  the request line; conflicts are on the stream (per controller), not on the request.
- `DMAMUX1` is clocked by `DMA1EN`/`DMA2EN` (RM0433 §8.7.41).

Driver-relevant request lines (RM0433 Table 124):

| Request line | Resource | Request line | Resource |
|---|---|---|---|
| 33 | i2c1_rx_dma | 34 | i2c1_tx_dma |
| 35 | i2c2_rx_dma | 36 | i2c2_tx_dma |
| 73 | i2c3_rx_dma | 74 | i2c3_tx_dma |
| 37 | spi1_rx_dma | 38 | spi1_tx_dma |
| 39 | spi2_rx_dma | 40 | spi2_tx_dma |
| 61 | spi3_rx_dma | 62 | spi3_tx_dma |
| 83 | spi4_rx_dma | 84 | spi4_tx_dma |
| 85 | spi5_rx_dma | 86 | spi5_tx_dma |
| 41 | usart1_rx_dma | 42 | usart1_tx_dma |
| 43 | usart2_rx_dma | 44 | usart2_tx_dma |
| 45 | usart3_rx_dma | 46 | usart3_tx_dma |
| 63 | uart4_rx_dma | 64 | uart4_tx_dma |
| 65 | uart5_rx_dma | 66 | uart5_tx_dma |
| 71 | usart6_rx_dma | 72 | usart6_tx_dma |
| 79 | uart7_rx_dma | 80 | uart7_tx_dma |
| 81 | uart8_rx_dma | 82 | uart8_tx_dma |

- **SPI6 and I2C4 have no DMA request line in DMAMUX1 Table 124.** They are served only
  by **DMAMUX2 + BDMA** (RM0433 Table 128: `spi6_rx_dma`=11, `spi6_tx_dma`=12,
  `i2c4_rx_dma`=13, `i2c4_tx_dma`=14; BDMA can access only SRAM4 / D3 resources,
  RM0433 §2.1.6). Consequence for v1.0: SPI6 and I2C4 work with POLL/IRQ only; DMA mode
  on SPI6/I2C4 returns `MDRV_ERR_UNSUPPORTED` unless BDMA/DMAMUX2 is implemented
  (stretch). Also recorded in `capability-matrix.md` and `open-questions.md` OQ-09.
- **FDCAN has no DMA request line** in Table 124 (FDCAN uses interrupts, not DMA).
- DMAMUX2 (Table 128) and BDMA are stretch only.

## 4. DMA memory-region rules (H7)

- DMA1/DMA2 memory bus and peripheral bus can access all internal memories **except
  ITCM and DTCM** (RM0433 §2.1.6 "DMA1 and DMA2 controllers"); BDMA is limited to D3
  resources: SRAM4, backup RAM, AHB4/APB4 peripherals (RM0433 §2.1.6 "BDMA controller").
- `mdrv_dma_buf_check(addr, len)` (P1) uses the board memory-region table (A1
  `boards/h743vit6/board_config.h` / linker symbols) to reject DTCM/ITCM (and SRAM4 for
  DMA1/2) with `MDRV_ERR_ARG`.
- Buffers should live in `.dma_buffer` (A1 linker script, 32-byte aligned, MPU
  non-cacheable) — pending A1 confirmation of the section and region attributes
  (`REQ-DRV-ARCH-001` §3.5–§3.6, `open-questions.md` OQ-07).

## 5. Open items for this map

- OQ-06: H7 DMA1/DMA2 MEM2MEM — RM0433 §15.3.8 says memory-to-memory mode is supported;
  verify whether any stream/controller restriction exists (F4 restricts to DMA2).
- OQ-08: F1 `USART3_TX`/`SPI1_RX` share ch2 and `USART3_RX`/`SPI1_TX` share ch3 — the
  driver's conflict detection must be table-driven per channel.
- OQ-09: confirm Table 128 (DMAMUX2) contents if BDMA becomes in-scope.
