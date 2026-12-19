# Register notes (per family / IP version)

Register names and bit positions are taken from the CMSIS device headers vendored by A1
(`third_party/cmsis_device_{f1,f4,h7}/Include/`). Behaviour and sequences come from the
RM revisions in `sources.md`. This file records what the port backends will use; it is
not a substitute for the RM.

## 1. Base-address resolution (one point per backend)

Each backend resolves the register block of an instance through one static table or
helper in the backend `.c` file (for example `port_uart_regs(id)` returning
`uintptr_t`), then accesses fields through `src/port/common/reg.h` with explicit
offsets. No `USART1->CR1`-style dereference is spread across the code; the CMSIS
`USART_TypeDef` layout is only used to confirm offsets, never as a C struct overlay.

| Peripheral | F1 (`stm32f103xb.h`) | F4 (`stm32f411xe.h`) | H7 (`stm32h743xx.h`) |
|---|---|---|---|
| USART1 | `USART1_BASE` (APB2) | `USART1_BASE` (APB2) | `USART1_BASE` (APB2) |
| USART2/3 | `USART2_BASE`, `USART3_BASE` (APB1) | `USART2_BASE` (APB1) | `USART2_BASE`, `USART3_BASE` (APB1) |
| USART6 | — | `USART6_BASE` (APB2) | `USART6_BASE` (APB2) |
| UART4/5/7/8 | — | — | `UART4/5/7/8_BASE` (APB1) |
| SPI1 | `SPI1_BASE` (APB2) | `SPI1_BASE` (APB2) | `SPI1_BASE` (APB2) |
| SPI2/3 | `SPI2_BASE` (APB1) | `SPI2_BASE`, `SPI3_BASE` (APB1) | `SPI2_BASE`, `SPI3_BASE` (APB1) |
| SPI4/5 | — | `SPI4_BASE`, `SPI5_BASE` (APB2) | `SPI4_BASE`, `SPI5_BASE` (APB2) |
| SPI6 | — | — | `SPI6_BASE` (APB4) |
| I2C1/2 | `I2C1_BASE`, `I2C2_BASE` (APB1) | `I2C1_BASE`, `I2C2_BASE` (APB1) | `I2C1_BASE`, `I2C2_BASE` (APB1) |
| I2C3 | — | `I2C3_BASE` (APB1) | `I2C3_BASE` (APB1) |
| I2C4 | — | — | `I2C4_BASE` (APB4) |
| DMA1 | `DMA1_BASE` (AHB), `DMA1_Channel1..7_BASE` | `DMA1_BASE`, `DMA1_Stream0..7_BASE` (AHB1) | `DMA1_BASE`, `DMA1_Stream0..7_BASE` (D2 AHB1) |
| DMA2 | — | `DMA2_BASE`, `DMA2_Stream0..7_BASE` | `DMA2_BASE`, `DMA2_Stream0..7_BASE` |
| DMAMUX1 | — | — | `DMAMUX1_BASE` |
| BDMA/DMAMUX2 | — | — | `BDMA_BASE`, `DMAMUX2_BASE` (stretch) |
| CAN1 (bxCAN) | `CAN1_BASE` (APB1) | — | — |
| FDCAN1/2 | — | — | `FDCAN1_BASE`, `FDCAN2_BASE`, `SRAMCAN_BASE` (message RAM) |
| RCC | `RCC_BASE` | `RCC_BASE` | `RCC_BASE` |

## 2. USART/UART

### 2.1 USART v1 — F1 (RM0008 Rev 21 §27, register map §27.6.8) and F4 (RM0383 Rev 4 §19, §19.6.8)

| Register | Offset | Used bits (CMSIS names) |
|---|---|---|
| `SR` | 0x00 | `PE`(0) `FE`(1) `NE`(2) `ORE`(3) `IDLE`(4) `RXNE`(5) `TC`(6) `TXE`(7) |
| `DR` | 0x04 | data 8/9 bits; write clears `TXE`, read clears `RXNE`/`IDLE` |
| `BRR` | 0x08 | `DIV_Mantissa[11:0]` bits 15:4, `DIV_Fraction[3:0]` bits 3:0 (RM0008 §27.6.3, RM0383 §19.6.3) |
| `CR1` | 0x0C | `SBK` `RWU` `RE` `TE` `IDLEIE` `RXNEIE` `TCIE` `TXEIE` `PEIE` `PS` `PCE` `WAKE` `M` `UE`; **F4 also `OVER8` bit 15** (RM0383 §19.6.4) |
| `CR2` | 0x10 | `STOP[1:0]` bits 13:12 (`00`=1 stop, `10`=2 stop), `CLKEN`, `CPOL`, `CPHA`, `LBCL`, `LBDIE`, `LBDL`, `ADD` |
| `CR3` | 0x14 | `EIE`(0), `IREN`(1), `IRLP`(2), `HDSEL`(3), `NACK`(4), `SCEN`(5), `DMAR`(6), `DMAT`(7), `RTSE`(8), `CTSE`(9), `CTSIE`(10) |
| `GTPR` | 0x18 | `PSC[7:0]`, `GT[7:0]` (not used in v1.0 scope) |

- **F1 has no `OVER8`**: the F103 USART is oversampling-by-16 only (RM0008 §27.3.4;
  `stm32f103xb.h` has no `USART_CR1_OVER8`). F4 has `OVER8` (`stm32f411xe.h` has
  `USART_CR1_OVER8_Pos` = 15, RM0383 §19.3.4).
- `STOP[1:0]` encoding: RM0008 §27.6.5 / RM0383 §19.6.5 — `00`: 1 stop bit, `01`: 0.5,
  `10`: 2 stop bits, `11`: 1.5 (smartcard). v1.0 uses `00` and `10`.
- `M` bit: `0` = 8 data bits, `1` = 9 data bits. 7-bit data is obtained with `M=1` and
  parity enabled (7 data + parity in 8-bit frame): RM0008 §27.6.4 `M` description.
- Flag clearing: `RXNE` cleared by reading `DR`; `TC` cleared by write to `DR` or by
  `SR` read followed by `DR` write; `PE/FE/NE/ORE` cleared by `SR` read followed by `DR`
  read (RM0008 §27.6.1; RM0383 §19.6.1). `IDLE` cleared by `SR` read followed by `DR`
  read.
- `USART_SR` + `USART_DR` are kept as separate offsets in the CMSIS struct; there is no
  separate `ICR`/`RDR`/`TDR` on v1.

### 2.2 USART v2 — H7 (RM0433 Rev 9 §48, registers §48.8)

| Register | Offset | Used bits |
|---|---|---|
| `CR1` | 0x00 | `UE`(0) `UESM`(1) `RE`(2) `TE`(3) `WAKE`(11) `M0`(12) `MME`(13) `CMIE`(14) `OVER8`(15) `DEDT[4:0]` bits 20:16 `DEAT[4:0]` bits 25:21 `RTOIE`(26) `EOBIE`(27) `M1`(28) `FIFOEN`(29) `TXFEIE`(30) `RXFFIE`(31) |
| `CR2` | 0x04 | `STOP[1:0]` bits 13:12, `CLKEN`, `CPOL`, `CPHA`, `LBCL`, `LBDIE`, `LBDL`, `ADD`, `RTOEN`, `ABREN`, `ABRMOD` |
| `CR3` | 0x08 | `EIE`(0), `IREN`(1), `IRLP`(2), `HDSEL`(3), `NACK`(4), `SCEN`(5), `DMAR`(6), `DMAT`(7), `RTSE`(8), `CTSE`(9), `CTSIE`(10), `ONEBIT`(11), `OVRDIS`(12), `DDRE`(13), `DEM`(14), `DEP`(15), `TXFTIE`(23), `RXFTCFG[2:0]` bits 27:25, `RXFTIE`(28), `TXFTCFG[2:0]` bits 31:29 |
| `BRR` | 0x0C | `BRR[15:0]` = USARTDIV (12-bit mantissa + 4-bit fraction when OVER8=0; fraction 3 bits when OVER8=1) |
| `GTPR` | 0x10 | `PSC[3:0]` (deprecated in favour of `PRESC`), `GT` |
| `RTOR` | 0x14 | not used |
| `RQR` | 0x18 | `TXFRQ`, `RXFRQ`, `MMRQ`, `SBKRQ`, `ABRRQ` |
| `ISR` | 0x1C | `PE`(0) `FE`(1) `NE`(2) `ORE`(3) `IDLE`(4) `RXNE`(5) `TC`(6) `TXE`(7) `RXFNE`(8) `RXFF`(9) `TXFE`(10) `TXFNF`(11) `TCBGT` `RXFT` `TXFT` `BUSY` `REACK` `TEACK` |
| `ICR` | 0x20 | `PECF` `FECF` `NECF` `ORECF` `IDLECF` `TCCF` `TXCFF` `RXFTCF` `EOBCF` `RTOCF` `CMCF` — write 1 to clear |
| `RDR` | 0x24 | read data |
| `TDR` | 0x28 | write data |
| `PRESC` | 0x2C | `PRESCALER[3:0]` bits 3:0: 0000 /1, 0001 /2, 0010 /4, 0011 /6, 0100 /8, 0101 /10, 0110 /12, 0111 /16, 1000 /32, 1001 /64, 1010 /128, 1011 /256 (RM0433 §48.8.14) |

- `PRESC` can only be written with `UE = 0` (RM0433 §48.8.14).
- `ICR` is write-1-to-clear; error flags are cleared by writing the corresponding
  `ICR` bit (RM0433 §48.8.11).
- FIFO mode (`FIFOEN`) changes the reset value of some `ISR` bits; thresholds are in
  `CR3.RXFTCFG/TXFTCFG` (RM0433 §48.5.4). v1.0 will either use FIFO disabled (default
  `RXNE`/`TXE`) or FIFO enabled with a fixed threshold documented in the P1 port.

## 3. SPI

### 3.1 SPI v1 — F1 (RM0008 §25) and F4 (RM0383 §20)

| Register | Offset | Used bits |
|---|---|---|
| `CR1` | 0x00 | `CPHA`(0) `CPOL`(1) `MSTR`(2) `BR[2:0]` bits 5:3 `SPE`(6) `LSBFIRST`(7) `SSI`(8) `SSM`(9) `RXONLY`(10) `DFF`(11) `CRCNEXT` `CRCEN` `BIDIOE` `BIDIMODE` |
| `CR2` | 0x04 | `RXDMAEN`(0) `TXDMAEN`(1) `SSOE`(2) `ERRIE`(5) `RXNEIE`(6) `TXEIE`(7) |
| `SR` | 0x08 | `RXNE`(0) `TXE`(1) `CHSIDE`(2) `UDR`(3) `CRCERR`(4) `MODF`(5) `OVR`(6) `BSY`(7) `TIFRFE` |
| `DR` | 0x0C | data (16-bit access for `DFF=1`) |
| `CRCPR` | 0x10 | not used (CRC out of scope) |
| `I2SCFGR` | 0x1C | `I2SMOD` must stay 0 for SPI |

- `BR[2:0]` (RM0008 §25.5.1, RM0383 §20.5.1): 000 `/2`, 001 `/4`, 010 `/8`, 011 `/16`,
  100 `/32`, 101 `/64`, 110 `/128`, 111 `/256`.
- `DFF` (RM0008 §25.5.1): `0` = 8-bit, `1` = 16-bit.
- `SSM=1, SSI=1` selects software NSS (master must keep `SSI=1` to avoid `MODF`);
  `SSOE` not used with software CS.
- `OVR` cleared by reading `DR` then reading `SR` (RM0008 §25.3.10); `MODF` cleared by
  `SR` read followed by `CR1` write; `CRCERR` cleared by `SR` read followed by `DR`
  write (CRC out of scope).
- Disabling: wait `BSY = 0` before clearing `SPE` (RM0008 §25.3.8).

### 3.2 SPI v2 — H7 (RM0433 §50, registers §50.11)

| Register | Offset | Used bits |
|---|---|---|
| `CR1` | 0x00 | `SPE`(0) `MASRX`(8) `CSTART`(9) `CSUSP`(10) `SSI`(12) |
| `CR2` | 0x04 | `TSIZE[15:0]` bits 15:0, `TSER[15:0]` bits 31:16 |
| `CFG1` | 0x08 | `DSIZE[4:0]` bits 4:0 (0..15 = 1..16 bits, RM0433 §50.11.3), `FTHLV[3:0]` bits 9:6, `UDRDET` `UDRCFG` `RXDMAEN`(14) `TXDMAEN`(15) `CRCSIZE` `CRCEN` `MBR[2:0]` bits 30:28 |
| `CFG2` | 0x0C | `MSSI[3:0]` bits 3:0, `MIDI[3:0]` bits 7:4, `MASTER`(22), `LSBFRST`(23), `CPHA`(24), `CPOL`(25), `SSM`(26), `SSIOP`(28), `SSOE`(29), `AFCNTR`(31) |
| `IER` | 0x10 | `RXPIE`(0) `TXPIE`(1) `DXPIE`(2) `EOTIE`(3) `TXTFIE`(4) `UDRIE`(5) `OVRIE`(6) `CRCEIE`(7) `TIFREIE`(8) `MODFIE`(9) `TSERFIE`(10) |
| `SR` | 0x14 | `RXP`(0) `TXP`(1) `DXP`(2) `EOT`(3) `TXTF`(4) `UDR`(5) `OVR`(6) `CRCE`(7) `TIFRE`(8) `MODF`(9) `TSERF`(10) `RXPLVL` `RXWNE` `CTSIZE` |
| `IFCR` | 0x18 | write 1 to clear: `EOTC` `TXTFC` `UDRC` `OVRC` `CRCEC` `TIFREC` `MODFC` `TSERFC` `SUSPC` |
| `TXDR` | 0x20 | write data (8/16/32-bit access) |
| `RXDR` | 0x30 | read data |

- `MBR[2:0]` (RM0433 §50.11.3): 000 `/2`, 001 `/4`, 010 `/8`, 011 `/16`, 100 `/32`,
  101 `/64`, 110 `/128`, 111 `/256`.
- `DSIZE` = number of bits - 1: 0x07 = 8 bits, 0x0F = 16 bits; minimum 4 bits
  (RM0433 §50.4.9).
- Transfer size `TSIZE` is in *data units* (frames) and `CSTART` starts the transfer;
  `EOT` is raised at the end when `TSIZE > 0` (RM0433 §50.4.11, §50.4.12).
- `OVR`, `UDR`, `MODF`, `EOT` flags cleared through `IFCR` (RM0433 §50.11.7).
- **Errata**: ES0392 2.22.2 (master stall if `CSTART` set within 1 SCK of EOT), 2.22.4
  (TXP/TXC interrupt while disabled), 2.22.5 (CRCSIZE default), 2.22.6 (truncation on
  disable after EOT) — see `errata-h7.md`.

## 4. I2C

### 4.1 I2C v1 — F1 (RM0008 §26) and F4 (RM0383 §18)

| Register | Offset | Used bits |
|---|---|---|
| `CR1` | 0x00 | `PE`(0) `SMBUS` `SMBTYPE` `ENARP` `ENPEC` `ENGC` `NOSTRETCH` `START`(8) `STOP`(9) `ACK`(10) `POS`(11) `PEC` `ALERT` `SWRST`(15) |
| `CR2` | 0x04 | `FREQ[5:0]` bits 5:0, `ITERREN`(8) `ITEVTEN`(9) `ITBUFEN`(10) `DMAEN`(11) `LAST`(12) |
| `OAR1`/`OAR2` | 0x08/0x0C | not used (controller only) |
| `DR` | 0x10 | data byte |
| `SR1` | 0x14 | `SB`(0) `ADDR`(1) `BTF`(2) `ADD10` `STOPF`(4) `RxNE`(6) `TxE`(7) `BERR`(8) `ARLO`(9) `AF`(10) `OVR`(11) `PECERR` `TIMEOUT` `SMBALERT` |
| `SR2` | 0x18 | `MSL`(0) `BUSY`(1) `TRA`(2) `GENCALL` `SMBDEFAULT` `SMBHOST` `DUALF` `PEC[7:0]` |
| `CCR` | 0x1C | `CCR[11:0]` bits 11:0, `DUTY`(14), `F/S`(15) |
| `TRISE` | 0x20 | `TRISE[5:0]` bits 5:0 |
| `FLTR` | 0x24 | **F4 only**: `ANOFF`(4), `DNF[3:0]` bits 3:0 (RM0383 §18.6.10). F103 has no `FLTR` (`stm32f103xb.h` has no `I2C_FLTR`). |

- `FREQ[5:0]` = APB1 clock in MHz, range 2..50 MHz (RM0008 §26.6.2, RM0383 §18.6.2).
- `CCR` minimum: 0x04 in Sm/Fm duty=0, 0x01 in Fm duty=1 (RM0008 §26.6.8).
- `TRISE`: `(t_rise_max / T_PCLK1) + 1` (RM0008 §26.6.9).
- Flag clearing sequences (RM0008 §26.6.6/§26.6.7): `ADDR` cleared by reading `SR1`
  then `SR2`; `SB`, `BTF`, `TxE`, `RxNE`, `BERR`, `ARLO`, `AF`, `OVR` cleared by
  `SR1` read then `SR2` read, or by writing `CR1`; `STOPF` cleared by reading `SR1`
  followed by writing `CR1` (PE=0 or START) — the exact sequence must be quoted in the
  backend when implemented.
- Errata ES096 2.8.x / ES0287 2.9.x — see `errata-f1.md`, `errata-f4.md`.

### 4.2 I2C v2 — H7 (RM0433 §47, registers §47.9)

| Register | Offset | Used bits |
|---|---|---|
| `CR1` | 0x00 | `PE`(0) `TXIE` `RXIE` `ADDRIE` `NACKIE` `STOPIE` `TCIE` `ERRIE` `DNF[3:0]` `ANFOFF` `TXDMAEN`(14) `RXDMAEN`(15) `SBC` `NOSTRETCH` `WUPEN` |
| `CR2` | 0x04 | `SADD[9:0]` bits 9:0, `RD_WRN`(10), `ADD10`(11), `HEAD10R`(12), `START`(13), `STOP`(14), `NACK`(15), `NBYTES[7:0]` bits 23:16, `RELOAD`(24), `AUTOEND`(25), `PECBYTE`(26) |
| `OAR1`/`OAR2` | 0x08/0x0C | not used |
| `TIMINGR` | 0x10 | `SCLL[7:0]` bits 7:0, `SCLH[7:0]` bits 15:8, `SDADEL[3:0]` bits 19:16, `SCLDEL[3:0]` bits 23:20, `PRESC[3:0]` bits 31:28 |
| `TIMEOUTR` | 0x14 | optional (SMBus timeout) |
| `ISR` | 0x18 | `TXE`(0) `TXIS`(1) `RXNE`(2) `ADDR`(3) `NACKF`(4) `STOPF`(5) `TC`(6) `TCR`(7) `BERR`(8) `ARLO`(9) `OVR`(10) `PECERR` `TIMEOUT` `ALERT` `BUSY`(15) `DIR`(16) `ADDCODE[6:0]` |
| `ICR` | 0x1C | `ADDRCF`(3) `NACKCF`(4) `STOPCF`(5) `BERRCF`(8) `ARLOCF`(9) `OVRCF`(10) — write 1 to clear |
| `PECR` | 0x20 | not used |
| `RXDR` | 0x24 | read data |
| `TXDR` | 0x28 | write data |

- `TIMINGR` formulas (RM0433 §47.4.9): `t_SCL = t_SYNC1 + t_SYNC2 +
  [(SCLH+1)+(SCLL+1)] * (PRESC+1) * t_I2CCLK`, `t_SCLDEL = (SCLDEL+1) * t_PRESC`,
  `t_SDADEL = SDADEL * t_PRESC + t_I2CCLK`, with `t_PRESC = (PRESC+1) * t_I2CCLK`.
  Minimum `SCLL` = 0x9? — no: RM0433 §47.9.5 requires `SCLH >= 0`? See `timing-i2c.md`
  and `open-questions.md` (OQ-04) for the exact lower-bound rule.
- `ICR` flags must be cleared by writing the bit (RM0433 §47.9.8).
- Clock requirements (RM0433 §47.4.3): `t_I2CCLK < (t_LOW - t_filters) / 4`,
  `t_I2CCLK < t_HIGH`, `t_PCLK < 4/3 t_SCL`.
- Errata ES0392 2.19.x — see `errata-h7.md`.

## 5. DMA

### 5.1 F1 DMA1 (RM0008 §13, registers §13.4)

| Register | Offset | Used bits |
|---|---|---|
| `ISR` | 0x00 | per channel `GIF`, `TCIF`, `HTIF`, `TEIF` (bits 0..3 + 4*(ch-1)) |
| `IFCR` | 0x04 | per channel `CGIF`, `CTCIF`, `CHTIF`, `CTEIF` (write 1 to clear) |
| `CCR` (x=1..7) | 0x08 + 0x14*(x-1) | `EN`(0) `TCIE`(1) `HTIE`(2) `TEIE`(3) `DIR`(4) `CIRC`(5) `PINC`(6) `MINC`(7) `PSIZE[1:0]` bits 9:8 `MSIZE[1:0]` bits 11:10 `PL[1:0]` bits 13:12 `MEM2MEM`(14) |
| `CNDTR` | +0x04 | `NDT[15:0]` bits 15:0 |
| `CPAR` | +0x08 | peripheral address |
| `CMAR` | +0x0C | memory address |

- `PSIZE/MSIZE`: 00 = 8-bit, 01 = 16-bit, 10 = 32-bit.
- `PL`: 00 low, 01 medium, 10 high, 11 very high.
- **Erratum ES096 2.4.1**: do not clear `GIFx` while the channel is active (clear only
  `CTCIFx`/`CHTIFx`/`CTEIFx`). **ES096 2.4.2** (documentation): DMA registers must be
  accessed as aligned 32-bit words.
- No `RSTR` bit for DMA1 on F1 (`RCC_AHBENR_DMA1EN` only, RM0008 §7.3.6).
- DMA1 requests are logically ORed per channel: only one request per channel may be
  enabled at a time (RM0008 §13.3.7).

### 5.2 F4 DMA1/DMA2 (RM0383 §9, registers §9.5)

| Register | Offset | Used bits |
|---|---|---|
| `LISR` | 0x00 | streams 0..3 flags: `FEIF`(0) `DMEIF`(2) `TEIF`(3) `HTIF`(4) `TCIF`(5) per stream (stride 6) |
| `HISR` | 0x04 | streams 4..7 flags (same layout) |
| `LIFCR` | 0x08 | `CFEIF` `CDMEIF` `CTEIF` `CHTIF` `CTCIF` per stream (write 1 to clear) |
| `HIFCR` | 0x0C | streams 4..7 |
| `SxCR` (x=0..7) | 0x10 + 0x18*x | `EN`(0) `DMEIE`(1) `TEIE`(2) `HTIE`(3) `TCIE`(4) `PFCTRL`(5) `DIR[1:0]` bits 7:6 `CIRC`(8) `PINC`(9) `MINC`(10) `PSIZE[1:0]` bits 12:11 `MSIZE[1:0]` bits 14:13 `PL[1:0]` bits 17:16 `PINCOS` `MBURST[1:0]` bits 24:23 `PBURST[1:0]` bits 22:21 `CHSEL[2:0]` bits 27:25 |
| `SxNDTR` | +0x04 | `NDT[15:0]` |
| `SxPAR` | +0x08 | peripheral address |
| `SxM0AR` | +0x0C | memory 0 address |
| `SxM1AR` | +0x10 | memory 1 address (double-buffer only) |
| `SxFCR` | +0x14 | `FTH[1:0]` bits 1:0, `DMDIS`(2), `FS[2:0]` bits 5:3 (read-only FIFO status), `FEIE`(7) |

- `DIR`: 00 peripheral-to-memory, 01 memory-to-peripheral, 10 memory-to-memory
  (RM0383 §9.3.6).
- `CHSEL[2:0]` selects the request channel per stream (RM0383 Table 27/28).
- `FCR`: `DMDIS=0` enables direct mode, `DMDIS=1` disables direct mode (FIFO mode
  enabled). `FTH=01` selects the half-full FIFO threshold and matches the reset value
  `0x21` (`FS=100` empty status is read-only, not a written field). Peripheral transfers
  use direct mode; supported `MEM2MEM` (DMA2 only) uses FIFO mode because direct mode is
  forbidden in `MEM2MEM` (RM0383 §9.3.6, §9.5.10; FIFO §9.3.12).
- Disabling a stream: clear `EN`, wait until `EN` reads 0, then clear flags (RM0383
  §9.3.17 / §9.3.13).

### 5.3 H7 DMA1/DMA2 + DMAMUX1 (RM0433 §15, §17)

- DMA stream registers have the same layout as F4 (`LISR/HISR/LIFCR/HIFCR/SxCR/...`,
  RM0433 §15.5); `SxCR.CHSEL` is replaced by the DMAMUX1 channel configuration register
  `DMAMUX1_CxCR` (channel x = 0..7 for DMA1, 8..15 for DMA2; RM0433 §17.3.2).
- `DMAMUX1_CxCR`: `DMAREQ_ID[6:0]` bits 6:0, `SOIE`(8), `EGE`(9), `SE`(16),
  `SPOL[1:0]` bits 17:18, `NBREQ[4:0]` bits 19:23, `SYNC_ID[2:0]` bits 24:26
  (RM0433 §17.6.1, §17.4.4). Request line 0 = no request; Table 124 numbers inputs
  1..115 (116..127 `Reserved`), see `dma-map.md`.
- DMA1/DMA2 clocks: `RCC_AHB1ENR.DMA1EN/DMA2EN` enable DMA and DMAMUX1 together
  (RM0433 §8.7.41); BDMA/DMAMUX2 via `RCC_AHB4ENR.BDMAEN` (§8.7.43).
- DMA1/DMA2 cannot access DTCM/ITCM (RM0433 §2.1.6 "DMA1 and DMA2 controllers");
  BDMA is limited to D3 resources (SRAM4, backup RAM, AHB4/APB4 peripherals).

## 6. CAN

### 6.1 bxCAN — F1 CAN1 (RM0008 §24, registers §24.9)

| Register | Offset | Used bits |
|---|---|---|
| `MCR` | 0x00 | `INRQ`(0) `SLEEP`(1) `TXFP`(2) `RFLM`(3) `NART`(4) `AWUM`(5) `ABOM`(6) `TTCM`(7) `RESET`(15) `DBF`(16) |
| `MSR` | 0x04 | `INAK`(0) `SLAK`(1) `ERRI`(2) `WKUI`(3) `SLAKI`(4) `TXM`(8) `RXM`(9) `SAMP`(10) `RX`(11) |
| `TSR` | 0x08 | mailbox 0: `RQCP0`(0) `TXOK0`(1) `ALST0`(2) `TERR0`(3) `ABRQ0`(7); mailbox 1: same +8; mailbox 2: same +16 (CMSIS `CAN_TSR_*0/1/2_Pos`) |
| `RF0R` | 0x0C | `FMP0[1:0]` bits 1:0 `FULL0`(3) `FOVR0`(4) `RFOM0`(5) |
| `RF1R` | 0x10 | same layout for FIFO1 (`FMP1`, `FULL1`, `FOVR1`, `RFOM1`) |
| `IER` | 0x14 | `TMEIE`(0) `FMPIE0`(1) `FFIE0`(2) `FOVIE0`(3) `FMPIE1`(4) `FFIE1`(5) `FOVIE1`(6) `EWGIE`(8) `EPVIE`(9) `BOFIE`(10) `LECIE`(11) `ERRIE`(15) `WKUIE`(16) `SLKIE`(17) |
| `ESR` | 0x18 | `EWGF`(0) `EPVF`(1) `BOFF`(2) `LEC[2:0]` bits 6:4 `TEC[7:0]` bits 23:16 `REC[7:0]` bits 31:24 |
| `BTR` | 0x1C | `BRP[9:0]` bits 9:0 `TS1[3:0]` bits 19:16 `TS2[2:0]` bits 22:20 `SJW[1:0]` bits 25:24 `LBKM`(30) `SILM`(31) |
| `TxR0R/TxR1R/TxR2R` | 0x180/0x184/0x188 | `TXRQ`(0) `RTR`(1) `IDE`(2) `EXID[17:0]` bits 20:3 `STID[10:0]` bits 31:21 |
| `TxDTR0/1/2R`, `TxDL0/1/2R`, `TxDH0/1/2R` | 0x18C..0x1A0 | `DLC[3:0]` bits 3:0 of `TxDTR`; data bytes in `TxDL` (bytes 0..3) and `TxDH` (bytes 4..7) |
| `RI0R/RDT0R/RDL0R/RDH0R` | 0x1B4..0x1C0 | `STID`/`EXID`/`IDE`(2)/`RTR`(1) in `RI0R`; `DLC[3:0]` bits 3:0 and `FMI[7:0]` bits 15:8 in `RDT0R`; data in `RDL0R`/`RDH0R` (same layout for FIFO1 at 0x1C4..0x1D0) |
| `FMR` | 0x200 | `FINIT`(0) `CAN2SB[5:0]` |
| `FM1R`/`FS1R`/`FFA1R`/`FA1R` | 0x204/0x20C/0x214/0x21C | filter mode/scale/FIFO assignment/active |
| `sFilterRegister[28]` | 0x240 | two 32-bit words per bank (`CAN_FiR1`, `CAN_FiR2`); banks 0..13 on F103C8 |

- **Filter banks on STM32F103C8**: RM0008 §24.3 says "28 filter banks" for devices with
  CAN2 and "14 filter banks" for devices with a single CAN. F103C8 has CAN1 only, so
  **14 banks** (banks 0..13). The exact sentence in RM0008 §24.3 is "In other devices
  there are 14 scalable/configurable identifier filter banks"; A2 has flagged this for
  confirmation against the F103C8 datasheet (`open-questions.md` OQ-05).
- Initialisation: exit sleep (`SLEEP=0`, wait `SLAK=0`), enter init (`INRQ=1`, wait
  `INAK=1`), configure `BTR`/filters, exit init (`INRQ=0`, wait `INAK=0`) — RM0008
  §24.4.1, §24.9.2.
- Errata ES096 2.11.1: time-triggered mode not supported — keep `TTCM=0`.

### 6.2 FDCAN — H7 FDCAN1/2 (RM0433 §56, registers §56.5)

- Base addresses (RM0433 §2.3.2 Table 7): `FDCAN1 0x4000A000`, `FDCAN2 0x4000A400`,
  `CAN CCU 0x4000A800`, `CAN Message RAM 0x4000AC00` (`SRAMCAN_BASE` in CMSIS).
- Message RAM: 10 KB shared by FDCAN1/2, 32-bit words, configured by start addresses
  in `SIDFC.FLSSA`, `XIDFC.FLESA`, `RXF0C.F0SA`, `RXF1C.F1SA`, `RXBC.RBSA`,
  `TXEFC.EFSA`, `TXBC.TBSA`, `TMC.TMSA` (RM0433 §56.4.3, Figure 738); the FDCAN does
  not check overlapping configuration.
- `CCCR` (offset 0x18): `INIT`(0) `CCE`(1) `ASM` `CSA` `CSR` `MON`(5) `DAR`(6) `TEST`(7)
  `FDOE`(8) `BRSE`(9) `NISO` `TXP` `EFBI` `PXHD` (RM0433 §56.5.6).
- `NBTP` (0x1C): `NTSEG2[6:0]` bits 6:0, `NTSEG1[7:0]` bits 15:8, `NBRP[8:0]`
  bits 24:16, `NSJW[6:0]` bits 31:25 (RM0433 §56.5.7). `tq = (NBRP+1) * t_fdcan_ker_ck`,
  bit time = `(NTSEG1 + NTSEG2 + 3) * tq`.
- `DBTP` (0x0C): `DSJW[3:0]` bits 3:0, `DTSEG2[3:0]` bits 7:4, `DTSEG1[4:0]`
  bits 12:8, `DBRP[4:0]` bits 20:16, `TDC`(23) (RM0433 §56.5.3).
- `TEST` (0x10): `LBCK`(4) internal loopback (RM0433 §56.5.4 — verify bit position in
  CMSIS `FDCAN_TEST_LBCK_Pos` before use).
- Interrupt lines: `ILE.EINT0/EINT1`, `ILS` line select, `IR`/`IE` flags (RM0433 §56.5.15
  – §56.5.18).
- Errata ES0392 2.24.x (message RAM CPU read with two FDCANs, Tx FIFO ordering, DAR
  arbitration, TTTS) — see `errata-h7.md`.

## 7. RCC / clocks

- `src/port/common/rcc_periph.h` holds the per-family offset/bit tables (from CMSIS
  `RCC_TypeDef` layout and `RCC_*_Pos` macros). Kernel-clock mux fields for H7 are in
  `docs/hw/clock-requirements.md`.
- F1: `RCC_APB1ENR`/`RCC_APB2ENR`/`RCC_AHBENR` and `RCC_APB1RSTR`/`RCC_APB2RSTR`
  (no AHB reset register; RM0008 §7.3.4–§7.3.8).
- F4: `RCC_AHB1ENR`/`RCC_APB1ENR`/`RCC_APB2ENR` and `RCC_AHB1RSTR`/`RCC_APB1RSTR`/
  `RCC_APB2RSTR` (RM0383 §6.3.5–§6.3.12).
- H7: `RCC_AHB1ENR`, `RCC_AHB4ENR`, `RCC_APB1LENR`, `RCC_APB1HENR`, `RCC_APB2ENR`,
  `RCC_APB4ENR` and matching `*RSTR` registers (RM0433 §8.7.28–§8.7.48).

## 8. P1 implementation notes (DMA core + UART)

### 8.1 DMA backends (`src/port/<fam>/dma_<fam>.c`, `dma_map_<fam>.c`)

- **F1 (`dma_f1.c`)**: channel block base `DMA1_BASE + 0x08 + 0x14*(ch-1)` from the
  CMSIS `DMA1_ChannelN_BASE` layout; flags at `4*(ch-1)` in `DMA_ISR`/`DMA_IFCR`.
  Channel disable: clear `CCR.EN`, clear `CTCIF/CHTIF/CTEIF` only (never `CGIF` while
  active, ES096 §2.4.1). `MEM2MEM | CIRC` rejected (`MDRV_ERR_UNSUPPORTED`, RM0008
  §13.3.3). TC leaves `EN=1` (RM0008 §13.4.3) so `irq_ack` clears `EN` and masks IRQ.
- **F4 (`dma_f4.c`)**: stream base `DMAx_BASE + 0x10 + 0x18*s`; status/clear registers
  `LISR/HISR` and `LIFCR/HIFCR` with per-stream shifts `0, 6, 16, 22`. `FCR` keeps
  `FTH=01` (half-full FIFO threshold; the reset value `0x21` combines read-only `FS=100`
  status with `FTH=01`) and selects `DMDIS=0` direct mode for peripheral transfers
  (`0x01`) or `DMDIS=1` FIFO mode for supported `MEM2MEM` (`0x05`) (RM0383
  §9.3.12/§9.5.10; direct mode is forbidden in MEM2MEM, §9.3.6). `MEM2MEM` on DMA1 (or
  with circular) returns `MDRV_ERR_UNSUPPORTED` (RM0383 §9.3.6). Hardware clears `EN` at
  TC (RM0383 §9.3.14); circular wrap reloads `NDTR` and keeps `EN=1` (clear TC/HT,
  non-terminal).
- **H7 (`dma_h7.c`)**: stream layout as F4; request line written to
  `DMAMUX1_CxCR.DMAREQ_ID` (x = 8*ctrl + stream, DMAMUX1 clocked by `DMA1EN/DMA2EN`,
  RM0433 §8.7.41/§17.6.1; line 0 = no request for MEM2MEM, valid lines 1..115 per
  Table 124). `DMA_SxCR` bit 20 (`TRBUFF`) is set when the request line is a USART/UART
  line (41-46, 63-66, 71-72, 79-82; ES0392 §2.20.4). Cache maintenance goes through
  `src/port/common/cache.h` (`SCB_CleanDCache_by_Addr` on TX start,
  `SCB_InvalidateDCache_by_Addr` on RX completion).
- **Buffer check**: `mdrv_dma_buf_check()` delegates to `board_dma_addr_ok()` (ADR-0004):
  F1/F4 any SRAM; H7 32-byte aligned AXI SRAM or D2 SRAM1/2/3 only.
- **Channel claim**: `mdrv_dma_owners[2][8]` (BSP storage, ADR-0015) keyed by
  (ctrl, F1 raw channel 1..7 / F4-H7 stream 0..7); second init on an owned slot returns
  `MDRV_ERR_BUSY`.

### 8.2 USART backends (`src/port/<fam>/uart_v1.c` | `uart_v2.c`)

- **F1/F4 v1**: `SR` flags mapped to `MDRV_UART_PSTAT_*`; error/idle clear by SR read
  then DR read (RM0008 §27.6.1 / RM0383 §19.6.1); TC clear by writing SR with TC=0
  (rc_w0). `M=0` for 8N1/8E1/8O1/8N2/7E1/7O1 (7E1/7O1 add PCE=1 in the 8-bit word);
  7N1 and 9-bit formats are `MDRV_ERR_UNSUPPORTED`. F4 `OVER8` exists in CR1 but stays
  0 (OVER16 only, ADR-0013). Init writes CR1=0, CR2 (STOP=10 for 2 stop bits), CR3=0,
  BRR, then `PCE/PS | UE|TE|RE`.
- **H7 v2**: `PRESC` written while UE=0 (RM0433 §48.8.14), then `BRR`, `ICR` clears
  stale flags, then `CR1` with `M0/M1/PCE/PS` (Table 408), `UE|TE|RE`; FIFOEN stays 0
  (reset default: RXNE/TXE, errors on `ISR`, cleared via `ICR` W1C). `RDR`/`TDR` are
  distinct registers; `mdrv_uart_port_dma_addr()` returns the direction-specific
  address. Overrun detection is enabled (`OVRDIS=0`).
- **Timing math**: `mdrv_uart_baud_calc()` is pure integer (`uint64_t`), OVER16 only,
  exact error check `|f_CK - baud*presc*D|*50 <= baud*presc*D` (ADR-0013), H7 tries
  `PRESC` codes 0..11 in order (`/1,/2,/4,/6,/8,/10,/12,/16,/32,/64,/128,/256`).
- **IRQ**: one vector per instance (`irq_uart.c`), forwarding to
  `mdrv_uart_irq_handler(id)`; the portable ISR handles RX (RXNE + errors, ring push,
  active read) and TX (TXE fill, TC completion).
