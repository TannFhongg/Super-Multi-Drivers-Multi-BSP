# Capability matrix — peripheral × family/board × mode/feature

Source of truth for instance availability is `include/mdrv/caps.h` (A1, v0.1). This
matrix maps the v1.0 driver scope (02_AGENT_DRIVERS.md §4) onto the three targets.
Legend: **Y** = supported in v1.0; **N** = not supported (returns
`MDRV_ERR_UNSUPPORTED` or is not compiled); **S** = stretch / not v1.0; **N/A** = part
has no such peripheral.

## 1. Boards and instances

| Item | BluePill (STM32F103C8T6) | BlackPill (STM32F411CEU6) | H743VIT6 (STM32H743VIT6) | Source |
|---|---|---|---|---|
| Core | Cortex-M3, no FPU | Cortex-M4F | Cortex-M7, FPU + I/D cache | 00 §2 |
| Max SYSCLK | 72 MHz | 100 MHz (F401: 84) | 480 MHz | 00 §2 |
| USART/UART | USART1, 2, 3 | USART1, 2, 6 | USART1, 2, 3, 6; UART4, 5, 7, 8 | RM0008 Table 5 / `caps.h`; RM0383 §2 / `caps.h`; RM0433 §2.3 / `caps.h` |
| SPI | SPI1, 2 | SPI1..5 | SPI1..6 | `caps.h` |
| I2C | I2C1, 2 | I2C1..3 | I2C1..4 | `caps.h` |
| DMA | DMA1 (7 channels, fixed map) | DMA1, DMA2 (8 streams each, CHSEL) | DMA1, DMA2 (8 streams each) + DMAMUX1; BDMA + DMAMUX2 (stretch) | RM0008 §13; RM0383 §9; RM0433 §15, §17 |
| CAN | CAN1 (bxCAN) | **N/A** (`MDRV_HAS_CAN=0`) | FDCAN1, FDCAN2 | RM0008 §24; RM0383 (no CAN chapter, `stm32f411xe.h` has no CAN); RM0433 §56 |
| D-cache | No | No | Yes (16 KB I + 16 KB D) | CMSIS `__DCACHE_PRESENT`; RM0433 §2 |
| MPU | No | Yes | Yes | `stm32f103xb.h` `__MPU_PRESENT 0`; F4/H7 `1` |

## 2. I2C

| Feature | F1 (`i2c_v1`) | F4 (`i2c_v1`) | H7 (`i2c_v2`) | Notes |
|---|---|---|---|---|
| IP version | v1 (CR1/CR2/SR1/SR2/CCR/TRISE) | v1 + FLTR | v2 (TIMINGR/ISR/ICR/TXDR/RXDR) | RM0008 §26; RM0383 §18; RM0433 §47 |
| Controller mode, 7-bit | Y | Y | Y | |
| Target/slave mode | N | N | N | out of v1.0 scope |
| 10-bit addressing | N | N | N | `MDRV_ERR_UNSUPPORTED` |
| Standard 100 kHz | Y | Y | Y | |
| Fast 400 kHz | Y | Y | Y | |
| Fast-mode Plus (1 MHz) | N | N | Y (`MDRV_HAS_I2C_FAST_MODE_PLUS=1`) | timing algorithm must support Fm+ |
| Analog filter control | fixed (always on, no bit) | `FLTR.ANOFF` | `CR1.ANFOFF` | |
| Digital filter | N (no FLTR on F103) | Y (`FLTR.DNF`) | Y (`CR1.DNF`) | F4-only `I2C_FLTR` (RM0383 §18.6.10) |
| Clock stretching (target stretches SCL) | Y | Y | Y | timeout covers stretching |
| Repeated START (write→read) | Y | Y | Y | v1: POS/ACK handling; v2: CR2 without STOP / RELOAD |
| DMA TX/RX | Y (DMA1) | Y (DMA1/2) | Y (DMAMUX1) for I2C1-3; I2C4 DMA only via BDMA/DMAMUX2 (stretch) → `MDRV_ERR_UNSUPPORTED` in v1.0 | RM0433 Table 124/128 |
| Bus recovery hook | Y (`board_i2c_recover`) | Y | Y | BSP bit-bang |
| SMBus / PEC | N | N | N | |
| Multi-master arbitration (full) | N (ARLO → `MDRV_ERR_BUS`) | N | N | |

## 3. SPI

| Feature | F1 (`spi_v1`) | F4 (`spi_v1`) | H7 (`spi_v2`) | Notes |
|---|---|---|---|---|
| IP version | v1 | v1 | v2 (CFG1/CFG2/CR2.TSIZE/CSTART/FIFO) | RM0008 §25; RM0383 §20; RM0433 §50 |
| Master mode | Y | Y | Y | |
| Slave/target | N | N | N | |
| Modes 0..3 (CPOL/CPHA) | Y | Y | Y | |
| 8-bit / 16-bit frame | Y | Y | Y | H7 DSIZE supports 4..16; v1.0 accepts 8/16, others → `MDRV_ERR_UNSUPPORTED` (see REQ-DRV-ARCH-001 §2.11) |
| MSB / LSB first | Y | Y | Y | |
| Software CS via device hook | Y | Y | Y | `mdrv_spi_device_t.cs` |
| Prescaler | BR[2:0] /2../256 | BR[2:0] /2../256 | MBR[2:0] /2../256 | `timing-spi.md` |
| Poll / IRQ / DMA | Y | Y | Y (SPI1-5 via DMAMUX1; SPI6 DMA only via BDMA/DMAMUX2 → `MDRV_ERR_UNSUPPORTED` in v1.0) | RM0433 Table 124/128 |
| TX-only / RX-only (dummy frames) | Y | Y | Y | |
| TI mode, CRC, hardware NSS | N | N | N | |
| Quad/octal | N | N | N | |
| DMA FIFO threshold control | N (no DMA FIFO on F1) | Y (`MDRV_HAS_DMA_FIFO=1`, optional) | Y (`MDRV_HAS_DMA_FIFO=1`, optional) | |

## 4. USART/UART

| Feature | F1 (`uart_v1`) | F4 (`uart_v1`) | H7 (`uart_v2`) | Notes |
|---|---|---|---|---|
| IP version | v1 | v1 | v2 (ISR/ICR/RDR/TDR, PRESC, FIFO) | RM0008 §27; RM0383 §19; RM0433 §48 |
| Poll TX/RX | Y | Y | Y | |
| IRQ TX/RX + errors | Y | Y | Y | |
| DMA TX/RX | Y (DMA1) | Y (DMA1/2) | Y (DMAMUX1) for I2C1-3; I2C4 DMA only via BDMA/DMAMUX2 (stretch) → `MDRV_ERR_UNSUPPORTED` in v1.0 | RM0433 Table 124/128 |
| Full duplex | Y | Y | Y | |
| Data bits 7/8/9 | Y (via M + PCE) | Y | Y | |
| Parity none/even/odd | Y | Y | Y | |
| Stop bits 1/2 | Y | Y | Y | |
| Oversampling by 16 | Y | Y | Y | |
| Oversampling by 8 (`OVER8`) | **N** (F103 has no OVER8) | Y | Y | `stm32f103xb.h` has no `USART_CR1_OVER8`; RM0383 §19.6.4 |
| Hardware prescaler (`PRESC`) | N | N | Y (0000..1011, /1../256) | RM0433 §48.8.14 |
| TX/RX FIFO | N | N | Y (`FIFOEN`; optional in v1.0) | RM0433 §48.5.4 |
| RX ring (IRQ mode) | Y | Y | Y | software ring in handle |
| Hardware flow control (RTS/CTS) | N | N | N | `MDRV_ERR_UNSUPPORTED` |
| RS-485 DE, IrDA, LIN, smartcard, sync, wakeup | N | N | N | out of v1.0 |

## 5. DMA

| Feature | F1 (`dma_f1`) | F4 (`dma_f4`) | H7 (`dma_h7`) | Notes |
|---|---|---|---|---|
| Controllers | DMA1 only (7 channels) | DMA1, DMA2 (8 streams each) | DMA1, DMA2 (8 streams each) + DMAMUX1 | F103C8 has no DMA2 (medium-density; RM0008 §13.3.7 note) |
| Channel selection | fixed hardware mapping | `SxCR.CHSEL[2:0]` | DMAMUX1 `CxCR.DMAREQ_ID[6:0]` | `dma-map.md` |
| MEM2MEM | Y (any channel) | Y (DMA2 only; RM0383 §9.3.6) | Y (DMA1/2) | |
| FIFO mode | N | Y (4-word FIFO, `FCR`) | Y (`FCR`) | `MDRV_HAS_DMA_FIFO` |
| Circular mode | Y | Y | Y | |
| 8/16/32-bit width | Y | Y | Y | |
| TE/HT/TC interrupts | Y | Y + FE/DME | Y + FE/DME | |
| DMAMUX sync/request generator | N/A | N/A | stretch | v1.0 uses plain `DMAREQ_ID` |
| BDMA + DMAMUX2 | N/A | N/A | S (stretch) | SRAM4-only; not in v1.0 |
| D-cache maintenance | no-op | no-op | clean/invalidate via `cache.h` | |
| Buffer region check | any SRAM | any SRAM | not DTCM/ITCM, not SRAM4 for DMA1/2; 32-byte alignment | `mdrv_dma_buf_check` |

## 6. CAN

| Feature | F1 (`can_bxcan`) | F4 | H7 (`can_fdcan`) | Notes |
|---|---|---|---|---|
| Controller | CAN1 (bxCAN) | **N/A** | FDCAN1, FDCAN2 | |
| Classic CAN 2.0A/B | Y | N/A | Y | 11/29-bit ID, DLC 0..8, RTR |
| CAN FD | N/A | N/A | N (`MDRV_HAS_CAN_FD=0`) | classic-only in v0.1 (A1 caps.h) |
| Normal mode | Y | N/A | Y | |
| Internal loopback | Y (`BTR.LBKM`, `BTR.SILM`) | N/A | Y (`CCCR.TEST` + `TEST.LBCK`) | no transceiver needed |
| Silent / listen-only | Y (`BTR.SILM`) | N/A | Y (`CCCR.MON`) | |
| Acceptance filters | Y (14 banks on F103C8 — OQ-05) | N/A | Y (standard/extended filter lists in Message RAM) | |
| TX/RX interrupt | Y (3 Tx mailboxes, 2 Rx FIFOs × 3) | N/A | Y (Tx FIFO/buffers, Rx FIFO0/1) | |
| Bus-off auto recovery | Y (`MCR.ABOM`) | N/A | Y (`CCCR` / `PSR.BO` re-init) | |
| Time-triggered mode | N (ES096 2.11.1) | N/A | N | |
| Shared resource | CAN1 shares 512 B SRAM with USB (not concurrent) | N/A | Message RAM 10 KB shared FDCAN1/2 at `0x4000AC00` | RM0008 §24.3; RM0433 §56.4.3 |

## 7. Cross-cutting features

| Feature | F1 | F4 | H7 | Source |
|---|---|---|---|---|
| NVIC priority bits | 4 | 4 | 4 | CMSIS `__NVIC_PRIO_BITS` |
| Kernel clock mux | none (APB) | none (APB) | RCC_CCIPRx per peripheral | `clock-requirements.md` |
| Pinmux | AFIO remap (CRL/CRH) | AFRL/AFRH (AF0..15) | AFR (AF0..15) | `pinmap-*.md` |
| IRQ handler glue | `irq_*.c` per family | same | same | `REQ-DRV-ARCH-002` |
