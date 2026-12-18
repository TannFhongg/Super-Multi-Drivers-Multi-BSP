# Errata notes — H7 (STM32H743VIT6, LQFP100)

Source: **ES0392 Rev 16 (October 2026)** — "STM32H742xI/G, STM32H743xI/G, STM32H750xB,
STM32H753xI device errata". Applicable to STM32H743VIT6. Silicon revisions in ES0392
Table 3: Rev Y/W, Rev X, Rev T/V/4/5/6 (columns). Board silicon revision unknown
(OQ-01); where applicability differs per revision it is noted.

## 1. I2C errata

| Section | Limitation | Status | Handling |
|---|---|---|---|
| 2.19.3 | Wrong data sampling when t_SU;DAT is shorter than one I2C kernel clock period | P | Keep `i2c_ker_ck >= 4 MHz` (Sm) / `>= 10 MHz` (Fm) / `>= 20 MHz` (Fm+) (ES0392 workaround); the driver checks the kernel clock at init. |
| 2.19.4 | Spurious bus error detection in controller mode | A | In controller mode, if BERR is set, clear `BERRCF` and continue the transfer (no abort) unless another error is present. |
| 2.19.5 | Last-received byte loss in reload mode (controller receiver, RELOAD=1, NBYTES>1, stretching on) | P (some revs) | Avoid RELOAD mode with NBYTES > 1: split transfers > 255 bytes into <= 255-byte chunks with repeated START, or use NBYTES=1 reload. P2 design note for `i2c_v2.c`. |
| 2.19.9 | Transmission stalled after first byte transfer (first byte not prepared in TXDR, two successive TXIS/DMA requests, first written < 2 i2c_ker_ck after request, APB/ker ratio 1.5..3) | A | **I2C v2**: write the first data byte to `I2C_TXDR` before setting `START` (or ensure APB/ker ratio outside 1.5..3). `i2c_v2.c` P2 must preload TXDR before START. |
| 2.19.8 | OVR flag not set in underrun condition | N | Documented; error detection relies on other flags. |
| 2.19.2 | Wrong behavior in Stop mode when wake-up disabled (documentation inaccuracy) | doc | Disable I2C (`PE=0`) before Stop mode; out of v1.0 (low-power modes not implemented). |
| 2.19.6 | Spurious controller transfer upon own target address match | P | Target mode only; out of v1.0 (controller only). |
| 2.19.10 | SDA held low upon SMBus timeout expiry in target mode | A | Target/SMBus out of scope. |
| 2.19.7 | START bit cleared upon setting ADDRCF, not upon address match (documentation inaccuracy) | doc | Target mode; no action. |

## 2. USART errata

| Section | Limitation | Status | Handling |
|---|---|---|---|
| 2.20.4 | DMA stream locked when transferring data to/from USART | A (Rev X, T/V/4/5/6; not Y/W) | **DMA/USART v2**: set bit 20 of `DMA_SxCR` (reserved "alternative peripheral DMA channel protocol") on the stream serving a USART. `dma_h7.c` must expose a way to set this bit for USART streams (see `open-questions.md` OQ-17). |
| 2.20.5 | Received data corrupted upon clearing ABREN | A | Auto baud rate out of scope; keep `ABREN=0`. |
| 2.20.6 | Noise error flag set while ONEBIT set | N | Do not use `ONEBIT` (keep 0). |
| 2.20.1 | UDR flag set while SPI slave transmitter disabled | A | Slave out of scope. |
| 2.20.2 | Anticipated EOT signalling in SPI slave mode | A | Slave out of scope. |
| 2.20.3 | Data corruption due to noisy receive line | A | Hardware/board note. |

## 3. SPI errata

| Section | Limitation | Status | Handling |
|---|---|---|---|
| 2.22.1 | Spurious DMA Rx transaction after simplex Tx traffic | A | After a completed simplex TX transfer, before enabling DMA RX, perform a hardware reset of SPI (or keep full-duplex); `spi_v2.c` P2 note. |
| 2.22.2 | Master data transfer stall at system clock much faster than SCK (CSTART within 1 SCK cycle of EOT) | A | After EOT, wait at least one SCK cycle before setting CSTART (or disable/enable SPI between transfers); P2. |
| 2.22.4 | TXP interrupt occurring while SPI disabled | A | Keep TXP/TXC interrupts disabled while `SPE=0`. |
| 2.22.5 | Possible corruption of last received data if CRCSIZE < 7 with CRCEN=0 and TSIZE>0 | A | Keep `CRCSIZE` at reset default (00111); CRC out of scope. |
| 2.22.6 | Truncation of SPI output signals after EOT when disabling immediately | A | Wait/delay before disabling SPI after EOT, or reduce PCLK/SCK ratio; P2. |
| 2.22.3 | Corrupted CRC return at non-zero UDRDET | P | Slave/CRC out of scope. |

## 4. FDCAN errata

| Section | Limitation | Status | Handling |
|---|---|---|---|
| 2.24.1 | Writing FDCAN_TTTS during initialization corrupts FDCAN_TTTMC | A (Rev Y/W, X) | TTCAN out of scope; never write `TTTS`. |
| 2.24.2 | Wrong data read from message RAM by CPU when using two FDCANs simultaneously | N (some revs) | If both FDCAN1 and FDCAN2 are used, CPU reads of message RAM may be wrong while both are active; document limitation, or use one FDCAN at a time (P3). |
| 2.24.3 | Desynchronization with edge filtering enabled (`CCCR.EFBI=1`) | A | Keep `EFBI=0`. |
| 2.24.4 | Tx FIFO messages inverted under specific buffer usage/priority | A | Use Tx FIFO only (no mixed dedicated buffers + FIFO) or wait TFE between requests; P3 design. |
| 2.24.5 | DAR mode transmission failure due to lost arbitration | A | `mdrv_can_config_t.auto_bus_off` relates to bus-off, not DAR (`CCCR.DAR`); keep DAR=0 by default. |

## 5. DMAMUX / BDMA errata (stretch scope)

- 2.6.x DMAMUX: "Wrong input DMA request routed upon specific DMAMUX_CxCR", "SOFx not
  asserted when writing DMAMUX_CFR", "OFx not asserted for trigger event coinciding with
  last DMAMUX..." — see ES0392 §2.6; relevant only if DMAMUX sync/trigger is used
  (not in v1.0; plain `DMAREQ_ID` only). **(verify)** exact text before enabling
  DMAMUX interrupts.
- 2.5.4/2.5.5 MDMA/DMAMUX documentation errata — stretch.

## 6. Handling status in mdrv

- Code-impact items for v1.0: I2C 2.19.3/2.19.4, USART 2.20.4 (DMA bit 20), SPI
  2.22.1/2.22.2/2.22.4/2.22.5/2.22.6, FDCAN 2.24.2–2.24.5.
- Open: OQ-17 (DMA bit 20 for USART streams) and OQ-18 (FDCAN errata applicability per
  silicon revision) to confirm before P1/P3 implementation.
- All `UNTESTED-HW`.
