# Errata notes — F4 (STM32F411CEU6, BlackPill)

Source: **ES0287 Rev 6 (February 2025)** — "STM32F411xC/xE device errata". Applicable to
STM32F411CEU6. Silicon revision codes in ES0287 Table 2: device marking A (REV_ID
0x1000), 1, 2; board revision unknown (OQ-01). Where the errata table columns are
Rev A / 1 / 2 the status letters are listed per revision below.

## 1. Peripheral errata relevant to the drivers

| Section | Limitation | Status (Rev A / 1 / 2) | Impact on mdrv / planned handling |
|---|---|---|---|
| 2.9.1 | Spurious bus error detection in controller mode (BERR flag may be set without transfer impact) | A / A / A | **I2C v1 (F4)**: when BERR appears in controller mode, clear it and continue the transfer (do not abort) unless another error (NACK/AF) is present — RM/ES0287 workaround. |
| 2.9.2 | SMBus standard not fully supported | A | SMBus out of scope. |
| 2.9.3 | Start cannot be generated after a misplaced Stop | A | I2C: reset peripheral with `SWRST` after a misplaced STOP; `mdrv_i2c_bus_recover` + SWRST. |
| 2.9.4 | Mismatch on "Setup time for a repeated Start condition" (88–100 kHz standard mode) | A / A / A | I2C: document; avoid 88–100 kHz standard mode with repeated START if strict timing required. |
| 2.9.5 | Data valid time (tVD;DAT) violated without the OVR flag being set | A | I2C: documented; no code change. |
| 2.9.6 | Both SDA and SCL max rise times violated when VDD_I2C > ((VDD+0.3)/0.7) V | A | Board electrical note. |
| 2.10.1 | Idle frame not detected if receiver clock speed deviated | N | UART: do not rely on IDLE for correctness. |
| 2.10.2 | In full-duplex mode the PE flag can be cleared by writing the data register | A | UART: check errors before starting TX (same as F1 2.9.3). |
| 2.10.3 | PE flag not set when receiving in Mute mode with address mark detection | N | Mute mode out of scope. |
| 2.10.4 | Break frame transmitted regardless of CTS | N | Flow control/break out of scope. |
| 2.10.5 | RTS signal abnormally driven low after protocol violation | A | Flow control out of scope. |
| 2.10.6 | Start bit detected too soon when sampling for NACK (smartcard) | N | Out of scope. |
| 2.10.7 | Break request can prevent TC flag from being set | A | Break out of scope. |
| 2.10.8 | Guard time not respected when data sent on TXE events | A | Smartcard/guard time out of scope. |
| 2.10.9 | RTS active while RE or UE = 0 | A | Flow control out of scope. |
| 2.11.1 | BSY bit may stay high when SPI is disabled (master TX with TXE low; master RX-only before first SCK edge; slave NSS removed) | A / A / A | **SPI v1 (F4)**: in master TX, disable SPE only when `TXE=1` and `BSY=0`; in master RX-only, ignore `BSY` when disabling; never wait forever on BSY (use timeout). |
| 2.11.2 | Anticipated communication upon SPI transit from slave receiver to master | A | Slave out of scope; driver always starts from disabled SPI and writes MSTR+SPE together (RM0383 §20.3.3) — avoids the issue. |
| 2.11.3 | Wrong CRC calculation when polynomial is even | A | CRC out of scope. |
| 2.11.4 | Corrupted last bit in master mode with delayed SCK feedback | A | SPI master: APB clock <= 100 MHz and internal feedback delay up to 2 APB periods tolerated; use normal configuration (not I2S odd prescaler). |
| 2.11.5 | BSY flag may stay high at end of transfer in slave mode | A | Slave out of scope. |
| 2.11.6 | I2S slave WS level | A | I2S out of scope. |
| 2.5.1 | DMA request not automatically cleared by clearing DACEN (DAC) | A | Not applicable (no DAC driver). |
| 2.6.1 | DMA underrun flag not set on internal trigger cycle (RTC/timers) | N | Not applicable. |
| 2.2.11 | DMA2 data corruption when managing AHB and APB2 peripherals concurrently (multiple DMA2 accesses on the AHB peripheral port; impacted: QUADSPI, FSMC, GPIO as destination) | A (all revs) | **DMA F4**: internal SRAM transfers through the DMA2 AHB peripheral port are not corrupted; peripheral TX/RX on APB1/APB2 (USART/SPI/I2C) are not listed as impacted. GPIO-as-DMA-destination and QUADSPI/FSMC are out of scope. No driver change; documented for `dma_f4.c`. |

## 2. Core / system errata

- 2.1.x Cortex-M4 core errata (interrupted loads to SP, etc.) — compiler/startup level.
- 2.2.14 Full JTAG configuration without NJTRST — BSP SWD setup only.
- 2.3.x GPIO PH1 in HSE bypass mode — BSP clock only.

## 3. Handling status in mdrv

- Code-impact items: I2C 2.9.1/2.9.3, UART 2.10.2, SPI 2.11.1/2.11.2.
- All `UNTESTED-HW`.
