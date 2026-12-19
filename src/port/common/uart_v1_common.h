/* uart_v1_common.h — shared USART v1 register backend body for STM32F1/F4.
 *
 * Private to src/port/{f1,f4}/uart_v1.c. The including translation unit must
 * include "uart/uart_port.h" first: the layer rules forbid src/port/common/
 * from including peripheral headers directly.
 *
 * Register access goes through src/port/common/reg.h with offsets from the
 * CMSIS USART_TypeDef layout. Sources:
 *  - RM0008 Rev 21 §27.3.4 (baud generator), §27.6.1 (SR), §27.6.3 (BRR),
 *    §27.6.4 (CR1: M/PS/PCE), §27.6.5 (CR2 STOP), §27.6.6 (CR3 DMA/EIE).
 *  - RM0383 Rev 4 §19.3.4 (baud generator), §19.6.1 (SR), §19.6.3 (BRR),
 *    §19.6.4 (CR1: M/PS/PCE/OVER8), §19.6.5 (CR2 STOP), §19.6.6 (CR3 DMA/EIE).
 *  - ES096 Rev 15 §2.9.1/§2.9.3 (wait RXNE before clearing PE; TX DR write
 *    can clear PE in full duplex), ES0287 Rev 6 §2.10.2.
 *
 * Frame formats (RM0008 §27.6.4 / RM0383 §19.6.4):
 *  - M=0: 8-bit word; with PCE=1 the MSB is parity -> 7 data bits + parity.
 *  - M=1: 9-bit word; with PCE=1 the MSB is parity -> 8 data bits + parity.
 *  - 7N1 has no v1 encoding (M=1 gives 9-bit frames, M=0 gives 8 data bits).
 *  - 9-bit formats are rejected by the byte-oriented uint8_t public API.
 *  - F4 OVER8 is kept 0 (OVER16 only, ADR-0013).
 */
#ifndef MDRV_PORT_COMMON_UART_V1_COMMON_H
#define MDRV_PORT_COMMON_UART_V1_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mdrv/board.h"
#include "mdrv/status.h"
#include "mdrv/types.h"
#include "mdrv/uart.h"
#include "port/common/mdrv_cmsis.h"
#include "port/common/nvic.h"
#include "port/common/rcc_periph.h"
#include "port/common/reg.h"

_Static_assert(offsetof(USART_TypeDef, SR) == 0x00U, "USART_SR offset");
_Static_assert(offsetof(USART_TypeDef, DR) == 0x04U, "USART_DR offset");
_Static_assert(offsetof(USART_TypeDef, BRR) == 0x08U, "USART_BRR offset");
_Static_assert(offsetof(USART_TypeDef, CR1) == 0x0CU, "USART_CR1 offset");
_Static_assert(offsetof(USART_TypeDef, CR2) == 0x10U, "USART_CR2 offset");
_Static_assert(offsetof(USART_TypeDef, CR3) == 0x14U, "USART_CR3 offset");

/* RM0008 §27.6.1 / RM0383 §19.6.1: only CTS (9), LBD (8), TC (6) and RXNE (5)
 * are rc_w0 in USART_SR; TXE/IDLE/ORE/NE/FE/PE are read-only and bits 31:10
 * are reserved. Guard the TC-clear write value against CMSIS macro drift. */
_Static_assert((USART_SR_CTS | USART_SR_LBD | USART_SR_TC | USART_SR_RXNE) ==
                   ((1UL << 9U) | (1UL << 8U) | (1UL << 6U) | (1UL << 5U)),
               "USART_SR rc_w0 bit positions differ from RM0008/RM0383");

/* Per-family USART v1 instance descriptor (base, RCC gate, NVIC line). */
typedef struct {
    mdrv_uart_id_t id;
    uintptr_t base;
    rcc_periph_t rcc;
    uint32_t irqn;
} mdrv_uart_v1_inst_t;

/* Per-family instance table passed to every shared helper. */
typedef struct {
    const mdrv_uart_v1_inst_t *items;
    size_t count;
} mdrv_uart_v1_table_t;

/* Backend state stored in mdrv_uart_port_state_t::words[]. */
enum {
    UART_V1_PS_MAGIC = 0,
    UART_V1_PS_ID,
    UART_V1_PS_MASK,
    UART_V1_PS_WORDS
};
#define UART_V1_PS_MAGIC_VALUE 0x56315541UL /* "U1AV" */

#define UART_V1_DATA_MASK_7 0x7FU
#define UART_V1_DATA_MASK_8 0xFFU

static inline const mdrv_uart_v1_inst_t *uart_v1_lookup(const mdrv_uart_v1_table_t *table,
                                                        mdrv_uart_id_t id) {
    for (size_t i = 0U; i < table->count; i++) {
        if (table->items[i].id == id) {
            return &table->items[i];
        }
    }
    return NULL;
}

static inline const mdrv_uart_v1_inst_t *uart_v1_decode(const mdrv_uart_port_state_t *ps,
                                                        const mdrv_uart_v1_table_t *table) {
    if ((ps == NULL) || (ps->words[UART_V1_PS_MAGIC] != UART_V1_PS_MAGIC_VALUE)) {
        return NULL;
    }
    return uart_v1_lookup(table, (mdrv_uart_id_t)ps->words[UART_V1_PS_ID]);
}

static inline volatile uint32_t *uart_v1_reg(uintptr_t base, size_t off) {
    return (volatile uint32_t *)(base + (uintptr_t)off);
}

static inline uint32_t uart_v1_data_mask(const mdrv_uart_port_state_t *ps) {
    return (ps->words[UART_V1_PS_MASK] == UART_V1_DATA_MASK_7) ? UART_V1_DATA_MASK_7
                                                                : UART_V1_DATA_MASK_8;
}

static inline bool uart_v1_format_supported(mdrv_uart_format_t fmt) {
    /* 7N1 has no v1 encoding; 9-bit formats cannot be represented by uint8_t. */
    return ((uint32_t)fmt <= (uint32_t)MDRV_UART_FMT_7O1) && (fmt != MDRV_UART_FMT_7N1);
}

static inline uint32_t uart_v1_format_bits(mdrv_uart_format_t fmt) {
    uint32_t v = 0U;
    if ((fmt == MDRV_UART_FMT_8E1) || (fmt == MDRV_UART_FMT_8O1) ||
        (fmt == MDRV_UART_FMT_7E1) || (fmt == MDRV_UART_FMT_7O1)) {
        v |= USART_CR1_PCE;
    }
    if ((fmt == MDRV_UART_FMT_8O1) || (fmt == MDRV_UART_FMT_7O1)) {
        v |= USART_CR1_PS;
    }
    /* 8E1/8O1 need M=1 (9-bit word: 8 data + parity); 7E1/7O1 use M=0. */
    if ((fmt == MDRV_UART_FMT_8E1) || (fmt == MDRV_UART_FMT_8O1)) {
        v |= USART_CR1_M;
    }
    return v;
}

static inline uint32_t uart_v1_format_mask(mdrv_uart_format_t fmt) {
    return ((fmt == MDRV_UART_FMT_7E1) || (fmt == MDRV_UART_FMT_7O1)) ? UART_V1_DATA_MASK_7
                                                                       : UART_V1_DATA_MASK_8;
}

static inline bool uart_v1_id_valid(const mdrv_uart_v1_table_t *table, mdrv_uart_id_t id) {
    return uart_v1_lookup(table, id) != NULL;
}

static inline uint32_t uart_v1_clock_hz(const mdrv_uart_v1_table_t *table, mdrv_uart_id_t id) {
    if (uart_v1_lookup(table, id) == NULL) {
        return 0U;
    }
    return board_periph_clock_hz(MDRV_PERIPH_UART, (uint8_t)id);
}

static inline mdrv_status_t uart_v1_init(const mdrv_uart_v1_table_t *table,
                                         mdrv_uart_port_state_t *ps, mdrv_uart_id_t id,
                                         const mdrv_uart_config_t *cfg,
                                         const mdrv_uart_baud_t *baud) {
    if ((ps == NULL) || (cfg == NULL) || (baud == NULL)) {
        return MDRV_ERR_ARG;
    }
    const mdrv_uart_v1_inst_t *inst = uart_v1_lookup(table, id);
    if (inst == NULL) {
        return MDRV_ERR_ARG;
    }
    if (!uart_v1_format_supported(cfg->format)) {
        return MDRV_ERR_UNSUPPORTED;
    }
    (void)rcc_periph_enable(inst->rcc);
    (void)rcc_periph_reset_pulse(inst->rcc);
    uintptr_t base = inst->base;
    volatile uint32_t *cr1 = uart_v1_reg(base, offsetof(USART_TypeDef, CR1));
    volatile uint32_t *cr2 = uart_v1_reg(base, offsetof(USART_TypeDef, CR2));
    volatile uint32_t *cr3 = uart_v1_reg(base, offsetof(USART_TypeDef, CR3));
    /* RM0008 §27.6.4 / RM0383 §19.6.4: keep UE=0 while writing BRR/CR1/CR2/CR3.
     * OVER8 stays 0 on F4 (OVER16 only, ADR-0013). */
    reg_write32(cr1, 0U);
    reg_write32(cr2, (cfg->format == MDRV_UART_FMT_8N2) ? USART_CR2_STOP_1 : 0U);
    reg_write32(cr3, 0U);
    reg_write32(uart_v1_reg(base, offsetof(USART_TypeDef, BRR)), (uint32_t)baud->brr);
    reg_write32(cr1, uart_v1_format_bits(cfg->format) | USART_CR1_UE | USART_CR1_TE |
                         USART_CR1_RE);
    /* Drop any stale pending vector before unmasking the NVIC line. */
    nvic_clear_pending(inst->irqn);
    nvic_enable_irq(inst->irqn);
    (void)memset(ps, 0, sizeof(*ps));
    ps->words[UART_V1_PS_MAGIC] = UART_V1_PS_MAGIC_VALUE;
    ps->words[UART_V1_PS_ID] = (uint32_t)id;
    ps->words[UART_V1_PS_MASK] = uart_v1_format_mask(cfg->format);
    return MDRV_OK;
}

static inline void uart_v1_deinit(const mdrv_uart_v1_table_t *table, mdrv_uart_port_state_t *ps) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst != NULL) {
        nvic_disable_irq(inst->irqn);
        /* Mask peripheral sources (UE/TE/RE and all IE bits) before dropping
         * any pending vector and releasing the peripheral. */
        reg_write32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, CR1)), 0U);
        nvic_clear_pending(inst->irqn);
        (void)rcc_periph_reset_pulse(inst->rcc);
        (void)rcc_periph_disable(inst->rcc);
    }
    if (ps != NULL) {
        (void)memset(ps, 0, sizeof(*ps));
    }
}

static inline void uart_v1_irq_enable(const mdrv_uart_v1_table_t *table,
                                      mdrv_uart_port_state_t *ps, bool enable) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return;
    }
    if (enable) {
        nvic_enable_irq(inst->irqn);
    } else {
        nvic_disable_irq(inst->irqn);
        nvic_clear_pending(inst->irqn);
    }
}

static inline void uart_v1_tx_irq_set(const mdrv_uart_v1_table_t *table,
                                      mdrv_uart_port_state_t *ps, bool txe_ie, bool tc_ie) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return;
    }
    reg_rmw32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, CR1)),
              USART_CR1_TXEIE | USART_CR1_TCIE,
              (txe_ie ? USART_CR1_TXEIE : 0U) | (tc_ie ? USART_CR1_TCIE : 0U));
}

static inline void uart_v1_rx_irq_set(const mdrv_uart_v1_table_t *table,
                                      mdrv_uart_port_state_t *ps, bool rxne_ie, bool error_ie) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return;
    }
    reg_rmw32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, CR1)),
              USART_CR1_RXNEIE | USART_CR1_PEIE,
              (rxne_ie ? USART_CR1_RXNEIE : 0U) | (error_ie ? USART_CR1_PEIE : 0U));
    reg_rmw32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, CR3)), USART_CR3_EIE,
              error_ie ? USART_CR3_EIE : 0U);
}

static inline void uart_v1_dma_set(const mdrv_uart_v1_table_t *table,
                                   mdrv_uart_port_state_t *ps, bool tx_dma, bool rx_dma) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return;
    }
    reg_rmw32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, CR3)),
              USART_CR3_DMAT | USART_CR3_DMAR,
              (tx_dma ? USART_CR3_DMAT : 0U) | (rx_dma ? USART_CR3_DMAR : 0U));
}

static inline uint32_t uart_v1_status(const mdrv_uart_v1_table_t *table,
                                      mdrv_uart_port_state_t *ps) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return 0U;
    }
    uint32_t sr = reg_read32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, SR)));
    uint32_t p = 0U;
    p |= ((sr & USART_SR_RXNE) != 0U) ? MDRV_UART_PSTAT_RXNE : 0U;
    p |= ((sr & USART_SR_TXE) != 0U) ? MDRV_UART_PSTAT_TXE : 0U;
    p |= ((sr & USART_SR_TC) != 0U) ? MDRV_UART_PSTAT_TC : 0U;
    p |= ((sr & USART_SR_PE) != 0U) ? MDRV_UART_PSTAT_PE : 0U;
    p |= ((sr & USART_SR_FE) != 0U) ? MDRV_UART_PSTAT_FE : 0U;
    p |= ((sr & USART_SR_NE) != 0U) ? MDRV_UART_PSTAT_NE : 0U;
    p |= ((sr & USART_SR_ORE) != 0U) ? MDRV_UART_PSTAT_ORE : 0U;
    p |= ((sr & USART_SR_IDLE) != 0U) ? MDRV_UART_PSTAT_IDLE : 0U;
    return p;
}

static inline uint32_t uart_v1_rx_get(const mdrv_uart_v1_table_t *table,
                                      mdrv_uart_port_state_t *ps) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return 0U;
    }
    /* RM0008 §27.6.1 / RM0383 §19.6.1: the preceding status() SR read followed
     * by this DR read clears RXNE and PE/FE/NE/ORE/IDLE. The parity bit (MSB)
     * is masked off: 7-bit formats return 7 data bits, 8-bit formats 8. */
    return reg_read32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, DR))) &
           uart_v1_data_mask(ps);
}

static inline void uart_v1_tx_put(const mdrv_uart_v1_table_t *table,
                                  mdrv_uart_port_state_t *ps, uint32_t data) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return;
    }
    reg_write32(uart_v1_reg(inst->base, offsetof(USART_TypeDef, DR)),
                data & uart_v1_data_mask(ps));
}

static inline void uart_v1_clear_flags(const mdrv_uart_v1_table_t *table,
                                       mdrv_uart_port_state_t *ps, uint32_t mask) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    if (inst == NULL) {
        return;
    }
    volatile uint32_t *sr_reg = uart_v1_reg(inst->base, offsetof(USART_TypeDef, SR));
    volatile uint32_t *dr_reg = uart_v1_reg(inst->base, offsetof(USART_TypeDef, DR));
    const uint32_t pstat_err_mask = MDRV_UART_PSTAT_PE | MDRV_UART_PSTAT_FE |
                                    MDRV_UART_PSTAT_NE | MDRV_UART_PSTAT_ORE |
                                    MDRV_UART_PSTAT_IDLE;
    if ((mask & pstat_err_mask) != 0U) {
        uint32_t sr = reg_read32(sr_reg);
        if ((sr & (USART_SR_PE | USART_SR_FE | USART_SR_NE | USART_SR_ORE | USART_SR_IDLE)) != 0U) {
            /* RM0008 §27.6.1 / RM0383 §19.6.1: SR read then DR read clears
             * PE/FE/NE/ORE/IDLE. ORE and IDLE can be set without RXNE, so the
             * sequence is not gated on RXNE. Skip the DR read when no flag is
             * pending so a queued RX byte is never consumed; when RXNE is set
             * the portable RX path reads DR (rx_get) before calling this.
             * ES096 §2.9.1: PE clears reliably only once RXNE is set. */
            (void)reg_read32(dr_reg);
        }
    }
    if ((mask & MDRV_UART_PSTAT_TC) != 0U) {
        uint32_t sr = reg_read32(sr_reg);
        if ((sr & USART_SR_TC) != 0U) {
            /* RM0008 §27.6.1 / RM0383 §19.6.1: TC is rc_w0 and can be cleared
             * by writing 0 to it. Only CTS (bit 9), LBD (bit 8), TC (bit 6)
             * and RXNE (bit 5) are rc_w0; writing 1 leaves them unchanged.
             * Never replay the sampled SR value: a byte arriving between the
             * SR read and the write sets RXNE (rc_w0), so writing the stale
             * RXNE=0 would clear it. Write 1 to every other rc_w0 bit, 0 to
             * TC, read-only bits (TXE/IDLE/ORE/NE/NF/FE/PE) and to the
             * reserved bits 31:10, which must be kept at 0. */
            const uint32_t sr_clear_tc = USART_SR_CTS | USART_SR_LBD | USART_SR_RXNE;
            reg_write32(sr_reg, sr_clear_tc);
        }
    }
}

static inline uint32_t uart_v1_dma_addr(const mdrv_uart_v1_table_t *table,
                                        mdrv_uart_port_state_t *ps, mdrv_dir_t dir) {
    const mdrv_uart_v1_inst_t *inst = uart_v1_decode(ps, table);
    (void)dir;
    if (inst == NULL) {
        return 0U;
    }
    return (uint32_t)(inst->base + (uintptr_t)offsetof(USART_TypeDef, DR));
}

static inline void uart_v1_wait_poll(mdrv_uart_port_state_t *ps) {
    (void)ps;
}

#endif /* MDRV_PORT_COMMON_UART_V1_COMMON_H */
