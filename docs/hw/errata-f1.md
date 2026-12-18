# Errata notes — F1 (STM32F103C8T6, BluePill)

Source: **ES096 Rev 15 (March 2022)** — "STM32F101x8/B, STM32F102x8/B and
STM32F103x8/B medium-density device errata". Applicable to STM32F103C8. (ES0340/ES0348/
ES0346 are for high/low/XL density parts and are NOT applicable.)

Silicon revision of the board is unknown (`docs/hw/open-questions.md` OQ-01). Status
letters below are from ES096 Table 3 (A = workaround available, N = none, P = partial);
all revisions A..X are listed as affected unless noted.

## 1. Peripheral errata relevant to the drivers

| Section | Limitation | Status | Impact on mdrv / planned handling |
|---|---|---|---|
| 2.4.1 | DMA disable failure and error flag omission upon simultaneous transfer error and global flag clear | A (all revs) | **DMA driver**: never clear `GIFx` while the channel is active; clear only `CTCIFx`/`CHTIFx`/`CTEIFx` via `IFCR`. `dma_f1.c` disable sequence must follow this. |
| 2.4.2 | Byte and half-word accesses not supported (documentation erratum: DMA registers must be accessed as aligned 32-bit words) | doc | All DMA register accesses use `reg_read32`/`reg_write32` (32-bit). |
| 2.8.1 | Some software events must be managed before the current byte is being transferred (EV7, EV7_1, EV6_1, EV6_3, EV2, EV8, EV3) | A | **I2C v1**: use DMA or high-priority IRQ; for master-receiver 1/2-byte cases follow the RM/erratum sequence (ACK/POS). P2: document workaround in `i2c_v1.c`. |
| 2.8.2 | Wrong data read into data register | A | I2C: read DR only when RxNE; handle per erratum (see ES096 §2.8.2 text when implementing). |
| 2.8.4 | Wrong behavior of I2C peripheral in master mode after a misplaced Stop | A | I2C: if `SB` not set within timeout after START or `BERR` with START set → reset peripheral with `SWRST` (`CR1` bit 15). |
| 2.8.5 | Mismatch on the "Setup time for a repeated Start condition" timing parameter (88–100 kHz standard mode) | A | I2C: repeated START at 88–100 kHz may violate t_SU;STA; document; no code workaround (avoid 88–100 kHz standard mode if strict). |
| 2.8.6 | Data valid time (tVD;DAT) violated without the OVR flag being set | A | I2C: documented; no code change. |
| 2.8.7 | I2C analog filter may provide wrong value, locking BUSY flag and preventing master mode entry | A | I2C: bus recovery hook (`board_i2c_recover`, 9 SCL pulses + STOP) and/or `SWRST`; `mdrv_i2c_bus_recover` covers this. |
| 2.9.1 | Parity Error flag (PE) is set again after having been cleared by software | A | **UART v1**: wait for `RXNE` before clearing PE (read SR then DR after RXNE set). |
| 2.9.2 | Idle frame is not detected if receiver clock speed is deviated | N | UART: IDLE detection may miss; not relied on for correctness (ring is fed by RXNE). |
| 2.9.3 | In full-duplex mode, the PE flag can be cleared by writing the data register | A | UART: check error flags after reception and before starting a transmission in the same IRQ handler. |
| 2.9.6 | nRTS signal abnormally driven low after a protocol violation | A | Hardware flow control is out of v1.0 scope. |
| 2.10.1 | CRC still sensitive to communication clock when SPI is in slave mode even with NSS high | A | SPI slave/CRC out of scope. |
| 2.10.2 | SPI CRC may be corrupted when a peripheral connected to the same DMA channel is under DMA transaction near end of transfer | A | SPI CRC out of scope; DMA channel conflicts are tracked in `dma-map.md`. |
| 2.11.1 | bxCAN time-triggered communication mode not supported | N | **CAN bxCAN**: keep `CAN_MCR.TTCM = 0` always. |
| 2.3.1 | USART1_RTS and CAN_TX (PA12 driven by USART1_RTS when USART1 clocked, CAN not clocked, PA12 AF output) | A | Pinmux: do not configure PA12 as AF output when USART1 is used without CAN clock; see `pinmap-bluepill.md`. |
| 2.3.2 | SPI1 in slave mode and USART2 in synchronous mode | N | Out of v1.0 scope (no slave/sync). |
| 2.3.3 | SPI1 in master mode and USART2 in synchronous mode | A | Out of scope (no sync mode). |
| 2.3.6 | I2C2 with SPI2 and USART3 | A | Pin conflict note only (PB10/PB11). |
| 2.3.7 | I2C1 with SPI1 remapped and used in master mode | A | Pinmux: avoid combining; see `pinmap-bluepill.md`. |
| 2.3.8 | I2C1 and TIM3_CH2 remapped | A | Not relevant (no timers). |
| 2.3.9 | USARTx_TX pin usage | A | Pinmux note (USART TX pin sharing AF outputs). |
| 2.3.10 | Wrong behavior of USART1_TX when TIM1_CH2 PWM is enabled without output | A | Not relevant (no timers). |

## 2. Core / system errata (for awareness; BSP/A1 owns startup)

- 2.1.1 Cortex-M3 LDRD with base in list interrupted/faulted; 2.1.3 interrupted loads to
  SP; 2.1.4 SVC/BusFault ordering; 2.1.6 SLEEPONEXIT single-instruction ISR — compiler
  / startup level, not driver.
- 2.2.11 Flash BSY delay vs STRT — BSP flash operations only.
- 2.2.12 LSI stabilization — BSP RTC/IWDG only.

## 3. Handling status in mdrv

- Items with a code impact are recorded in the relevant driver checklists: DMA 2.4.1,
  I2C 2.8.4/2.8.7, UART 2.9.1/2.9.3, CAN 2.11.1, pinmux 2.3.1.
- None of these has been exercised on hardware: status `UNTESTED-HW`.
