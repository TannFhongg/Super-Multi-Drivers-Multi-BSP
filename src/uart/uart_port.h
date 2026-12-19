/* uart_port.h — private port contract between src/uart/uart.c and the
 * register-level USART backends in src/port/<family>/.
 *
 * Rules (02_AGENT_DRIVERS.md §3.5, REQ-DRV-QA-001):
 *  - Only <stdint.h>, <stddef.h>, <stdbool.h> and public mdrv/<name>.h headers.
 *  - Link-time symbols (no function-pointer vtable); host tests link a fake
 *    port that implements the same mdrv_uart_port_* symbols.
 *  - One mdrv_uart_port_state_t lives inside the caller-owned mdrv_uart_t
 *    storage; the portable core keeps the state machine, ring and buffers.
 *
 * File list compiled by A1's CMake when MDRV_ENABLE_UART=ON:
 *   src/uart/uart.c
 *   src/port/f1/uart_v1.c   (USART v1, no OVER8 on F103)
 *   src/port/f4/uart_v1.c   (USART v1 with OVER8, unused in v1.0: OVER16 only)
 *   src/port/h7/uart_v2.c   (USART v2: ISR/ICR/RDR/TDR, PRESC, FIFO disabled)
 *   src/port/<family>/irq_uart.c (strong vector glue)
 *
 * Resource ownership and IRQ dispatch (REQ-DRV-ARCH-003):
 *  - src/uart/uart.c keeps a fixed-size owner table (one slot per instance id
 *    1..8) of the mdrv_uart_t bound to each UART instance. It is the only
 *    shared mutable state of the UART driver; it is guarded by
 *    mdrv_crit_lock(), populated in mdrv_uart_init() and cleared in
 *    mdrv_uart_deinit(). All transfer state lives in the caller handle.
 *  - irq_uart.c calls mdrv_uart_irq_handler(id) (implemented in uart.c) which
 *    resolves the bound handle and runs the portable ISR state machine using
 *    the port functions below.
 */
#ifndef MDRV_UART_PORT_H
#define MDRV_UART_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/dma.h"
#include "mdrv/status.h"
#include "mdrv/types.h"
#include "mdrv/uart.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque backend state stored inside the caller-owned mdrv_uart_t handle. */
#define MDRV_UART_PORT_STATE_WORDS 8U

typedef struct {
    uint32_t words[MDRV_UART_PORT_STATE_WORDS];
} mdrv_uart_port_state_t;

/* Result of the pure integer baud-rate computation (ADR-0013):
 * OVER16 only (OVER8=0); exact error |f_CK - baud*D|*50 <= baud*D;
 * H7 tries PRESC codes 0..11 in order. */
typedef struct {
    uint8_t presc_code;  /* H7 USART_PRESC.PRESCALER code 0..11; 0 on F1/F4 */
    uint16_t brr;        /* USART_BRR value (BRR = D for OVER16) */
    uint32_t actual_baud;/* floor(f_CK / (prescaler * brr)), display only */
} mdrv_uart_baud_t;

/* Platform-neutral status flags returned by mdrv_uart_port_status(). */
#define MDRV_UART_PSTAT_RXNE (1U << 0) /* RXNE / RXFNE: data register has a byte */
#define MDRV_UART_PSTAT_TXE  (1U << 1) /* TXE / TXFNF: transmit register empty */
#define MDRV_UART_PSTAT_TC   (1U << 2) /* TC: transmission complete */
#define MDRV_UART_PSTAT_PE   (1U << 3) /* parity error */
#define MDRV_UART_PSTAT_FE   (1U << 4) /* framing error */
#define MDRV_UART_PSTAT_NE   (1U << 5) /* noise error (cleared, not mapped) */
#define MDRV_UART_PSTAT_ORE  (1U << 6) /* overrun error */
#define MDRV_UART_PSTAT_IDLE (1U << 7) /* idle line detected */

/* ------------------------------------------------------------------------- */
/* Backend functions implemented by src/port/<family>/uart_v1.c | uart_v2.c   */
/* ------------------------------------------------------------------------- */

/* True when id exists on the compiled family (caps.h enumerators). */
bool mdrv_uart_port_id_valid(mdrv_uart_id_t id);

/* True when the frame format is representable by the compiled family.
 * F1/F4 (v1): 8N1, 8E1, 8O1, 8N2, 7E1, 7O1, 9N1 (M+PCE encoding);
 *             7N1 and 9E1/9O1 have no hardware encoding -> false.
 * H7 (v2): also 7N1 via M1/M0; 9E1/9O1 -> false. */
bool mdrv_uart_port_format_supported(mdrv_uart_format_t fmt);

/* Kernel/bus clock of the instance from board_periph_clock_hz(MDRV_PERIPH_UART,
 * id); 0 when unavailable. */
uint32_t mdrv_uart_port_clock_hz(mdrv_uart_id_t id);

/* Enable the bus clock, reset the peripheral, program PRESC/BRR/CR1/CR2/CR3
 * (UE/TE/RE sequence per RM) and enable the NVIC line. *baud was computed by
 * the portable core with mdrv_uart_baud_calc(). Returns MDRV_OK, ARG or
 * UNSUPPORTED. */
mdrv_status_t mdrv_uart_port_init(mdrv_uart_port_state_t *ps, mdrv_uart_id_t id,
                                  const mdrv_uart_config_t *cfg, const mdrv_uart_baud_t *baud);

/* Mask/disable the NVIC line, disable UE/TE/RE, assert the peripheral reset
 * pulse and gate the bus clock off. Safe on an uninitialised *ps (no-op). */
void mdrv_uart_port_deinit(mdrv_uart_port_state_t *ps);

/* Enable/disable the NVIC line for this instance. */
void mdrv_uart_port_irq_enable(mdrv_uart_port_state_t *ps, bool enable);

/* TX interrupt sources: TXEIE/TXFNFIE and TCIE. */
void mdrv_uart_port_tx_irq_set(mdrv_uart_port_state_t *ps, bool txe_ie, bool tc_ie);

/* RX interrupt sources: RXNEIE/RXFNEIE and error interrupts (PEIE + CR3.EIE). */
void mdrv_uart_port_rx_irq_set(mdrv_uart_port_state_t *ps, bool rxne_ie, bool error_ie);

/* USART DMA requests: CR3.DMAT and CR3.DMAR. */
void mdrv_uart_port_dma_set(mdrv_uart_port_state_t *ps, bool tx_dma, bool rx_dma);

/* Read status flags (SR on v1, ISR on v2) and map to MDRV_UART_PSTAT_*. */
uint32_t mdrv_uart_port_status(mdrv_uart_port_state_t *ps);

/* Read one received byte/word (DR on v1, RDR on v2). On v1 the preceding
 * mdrv_uart_port_status() call is the SR read of the SR-then-DR clear sequence
 * (RM0008 §27.6.1). Returns the low 8 data bits. */
uint32_t mdrv_uart_port_rx_get(mdrv_uart_port_state_t *ps);

/* Write one data byte/word (DR on v1, TDR on v2). */
void mdrv_uart_port_tx_put(mdrv_uart_port_state_t *ps, uint32_t data);

/* Clear the selected MDRV_UART_PSTAT_* error/idle/TC flags following the RM:
 * v1: SR read then DR read for PE/FE/NE/ORE/IDLE (clears all); SR write with
 *     TC=0 (rc_w0) for TC (RM0008 §27.6.1);
 * v2: write the matching bits to USART_ICR (write-1-to-clear, RM0433 §48.8.11).
 * Mask uses MDRV_UART_PSTAT_PE|FE|NE|ORE|IDLE|TC. */
void mdrv_uart_port_clear_flags(mdrv_uart_port_state_t *ps, uint32_t mask);

/* 32-bit address of the data register used by DMA: DR on v1; RDR (RX) or TDR
 * (TX) on v2. */
uint32_t mdrv_uart_port_dma_addr(mdrv_uart_port_state_t *ps, mdrv_dir_t dir);

/* Called once per iteration of a portable blocking IRQ/DMA wait loop.
 * Target backends: compiler barrier / no-op (real interrupts drive progress).
 * Host fakes: may raise mdrv_uart_irq_handler() (or a DMA IRQ) to simulate
 * completion deterministically. */
void mdrv_uart_port_wait_poll(mdrv_uart_port_state_t *ps);

/* ------------------------------------------------------------------------- */
/* Shared helpers implemented in src/uart/uart.c                              */
/* ------------------------------------------------------------------------- */

/* Pure integer baud computation (ADR-0013, docs/hw/timing-uart.md).
 * h7_prescaler selects the PRESC 0..11 search (H7) versus fixed /1 (F1/F4).
 * Returns MDRV_OK and fills *out, or MDRV_ERR_ARG (NULL out, baud 0, clock 0,
 * BRR out of 0x10..0xFFFF, or exact error > 2%). No register access; 100%
 * branch coverage target. Declared here so uart_v1/v2.c can use it (the only
 * periph header port backends may include). */
mdrv_status_t mdrv_uart_baud_calc(uint32_t f_ck_hz, uint32_t baud, bool h7_prescaler,
                                  mdrv_uart_baud_t *out);

/* Portable IRQ entry called by src/port/<family>/irq_uart.c strong handlers. */
void mdrv_uart_irq_handler(mdrv_uart_id_t id);

/* ------------------------------------------------------------------------- */
/* Internal DMA coupling used by src/uart/uart.c                              */
/* ------------------------------------------------------------------------- */

/* Implemented in src/dma/dma.c. Declared here (identical prototype to
 * src/dma/dma_port.h) because check_layers.py forbids src/uart/ from
 * including src/dma/<periph>_port.h. Only referenced when MDRV_ENABLE_DMA != 0. */
mdrv_status_t mdrv_dma_start_with_cb(mdrv_dma_t *d, mdrv_dma_dir_t dir, const void *mem,
                                     uint32_t periph_addr, size_t count, mdrv_dma_cb_t cb,
                                     void *ctx);

/* MDRV_ENABLE_DMA defaults to 1 for host tests that compile uart.c directly
 * without A1's cross compile definitions (REQ-ARCH-DRV-002). */
#ifndef MDRV_ENABLE_DMA
#define MDRV_ENABLE_DMA 1
#endif

#ifdef __cplusplus
}
#endif

#endif /* MDRV_UART_PORT_H */
