/* uart_v1.c — USART v1 register backend for STM32F103 (no OVER8 bit on F103).
 *
 * Register access goes through src/port/common/reg.h with offsets from the
 * CMSIS USART_TypeDef layout. Sources:
 *  - RM0008 Rev 21 §27.3.4 (baud generator, oversampling by 16 only), §27.3.5
 *    (frame formats, 7-bit data with parity via M/PCE), §27.6.1 (SR), §27.6.3
 *    (BRR), §27.6.4 (CR1), §27.6.5 (CR2 STOP), §27.6.6 (CR3 DMA/EIE).
 *  - ES096 Rev 15 §2.9.1 (wait RXNE before clearing PE; SR->DR sequence),
 *    §2.9.3 (PE can be cleared by writing DR: check RX errors first).
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mdrv/board.h"
#include "mdrv/caps.h"
#include "mdrv/uart.h"
#include "nvic.h"
#include "port/common/reg.h"
#include "port/common/rcc_periph.h"
#include "uart/uart_port.h"

_Static_assert(offsetof(USART_TypeDef, SR) == 0x00U, "USART_SR offset");
_Static_assert(offsetof(USART_TypeDef, DR) == 0x04U, "USART_DR offset");
_Static_assert(offsetof(USART_TypeDef, BRR) == 0x08U, "USART_BRR offset");
_Static_assert(offsetof(USART_TypeDef, CR1) == 0x0CU, "USART_CR1 offset");
_Static_assert(offsetof(USART_TypeDef, CR2) == 0x10U, "USART_CR2 offset");
_Static_assert(offsetof(USART_TypeDef, CR3) == 0x14U, "USART_CR3 offset");

#ifdef USART_CR1_OVER8
#error "STM32F103xB USART v1 has no OVER8 bit (RM0008 27.3.4)"
#endif

enum { PS_MAGIC = 0, PS_BASE_LO, PS_BASE_HI, PS_ID, PS_WORDS_USED };
#define PS_MAGIC_VALUE 0x56315541UL /* "U1AV" */

/* Single base-address resolution point for the backend. */
static uintptr_t uart_v1_base(mdrv_uart_id_t id) {
    if (id == MDRV_UART1) {
        return (uintptr_t)USART1_BASE;
    }
    if (id == MDRV_UART2) {
        return (uintptr_t)USART2_BASE;
    }
    return (id == MDRV_UART3) ? (uintptr_t)USART3_BASE : 0U;
}

static rcc_periph_t uart_v1_rcc(mdrv_uart_id_t id) {
    if (id == MDRV_UART1) {
        return RCC_PERIPH_USART1;
    }
    return (id == MDRV_UART2) ? RCC_PERIPH_USART2 : RCC_PERIPH_USART3;
}

static uint32_t uart_v1_irqn(mdrv_uart_id_t id) {
    if (id == MDRV_UART1) {
        return (uint32_t)USART1_IRQn;
    }
    return (id == MDRV_UART2) ? (uint32_t)USART2_IRQn : (uint32_t)USART3_IRQn;
}

bool mdrv_uart_port_id_valid(mdrv_uart_id_t id) {
    return (id == MDRV_UART1) || (id == MDRV_UART2) || (id == MDRV_UART3);
}

bool mdrv_uart_port_format_supported(mdrv_uart_format_t fmt) {
    /* v1: 7E1/7O1 use M=0 + PCE=1; 7N1 has no v1 encoding; 9-bit frames cannot
     * be represented by the byte-oriented uint8_t API without truncation. */
    return ((uint32_t)fmt <= (uint32_t)MDRV_UART_FMT_7O1) && (fmt != MDRV_UART_FMT_7N1);
}

uint32_t mdrv_uart_port_clock_hz(mdrv_uart_id_t id) {
    if (!mdrv_uart_port_id_valid(id)) {
        return 0U;
    }
    return board_periph_clock_hz(MDRV_PERIPH_UART, (uint8_t)id);
}

static bool ps_decode(const mdrv_uart_port_state_t *ps, uintptr_t *base, mdrv_uart_id_t *id) {
    if ((ps == NULL) || (ps->words[PS_MAGIC] != PS_MAGIC_VALUE)) {
        return false;
    }
    mdrv_uart_id_t i = (mdrv_uart_id_t)ps->words[PS_ID];
    if (!mdrv_uart_port_id_valid(i)) {
        return false;
    }
    *base = (uintptr_t)(((uint64_t)ps->words[PS_BASE_HI] << 32) | (uint64_t)ps->words[PS_BASE_LO]);
    *id = i;
    return true;
}

static volatile uint32_t *reg_at(uintptr_t base, size_t off) {
    return (volatile uint32_t *)(base + (uintptr_t)off);
}

static uint32_t cr1_format_bits(mdrv_uart_format_t fmt) {
    uint32_t v = 0U;
    if ((fmt == MDRV_UART_FMT_8E1) || (fmt == MDRV_UART_FMT_8O1) ||
        (fmt == MDRV_UART_FMT_7E1) || (fmt == MDRV_UART_FMT_7O1)) {
        v |= USART_CR1_PCE;
    }
    if ((fmt == MDRV_UART_FMT_8O1) || (fmt == MDRV_UART_FMT_7O1)) {
        v |= USART_CR1_PS;
    }
    /* RM0008 §27.6.4: M=1 selects 9-bit words (8 data bits + parity when PCE
     * is set). 8N1/8E1/8O1/8N2 use M=0; 7E1/7O1 use M=0 + PCE=1. */
    return v;
}

mdrv_status_t mdrv_uart_port_init(mdrv_uart_port_state_t *ps, mdrv_uart_id_t id,
                                  const mdrv_uart_config_t *cfg, const mdrv_uart_baud_t *baud) {
    if ((ps == NULL) || (cfg == NULL) || (baud == NULL) || !mdrv_uart_port_id_valid(id)) {
        return MDRV_ERR_ARG;
    }
    if (!mdrv_uart_port_format_supported(cfg->format)) {
        return MDRV_ERR_UNSUPPORTED;
    }
    (void)rcc_periph_enable(uart_v1_rcc(id));
    uintptr_t base = uart_v1_base(id);
    volatile uint32_t *cr1 = reg_at(base, offsetof(USART_TypeDef, CR1));
    volatile uint32_t *cr2 = reg_at(base, offsetof(USART_TypeDef, CR2));
    volatile uint32_t *cr3 = reg_at(base, offsetof(USART_TypeDef, CR3));
    /* RM0008 §27.6.3/§27.6.4: disable (UE=0) before writing BRR/CR1. */
    reg_write32(cr1, 0U);
    reg_write32(cr2, (cfg->format == MDRV_UART_FMT_8N2) ? USART_CR2_STOP_1 : 0U);
    reg_write32(cr3, 0U);
    reg_write32(reg_at(base, offsetof(USART_TypeDef, BRR)), (uint32_t)baud->brr);
    reg_write32(cr1, cr1_format_bits(cfg->format) | USART_CR1_UE | USART_CR1_TE | USART_CR1_RE);
    ps->words[PS_MAGIC] = PS_MAGIC_VALUE;
    ps->words[PS_BASE_LO] = (uint32_t)(base & 0xFFFFFFFFU);
    ps->words[PS_BASE_HI] = (uint32_t)((uint64_t)base >> 32);
    ps->words[PS_ID] = (uint32_t)id;
    return MDRV_OK;
}

void mdrv_uart_port_deinit(mdrv_uart_port_state_t *ps) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (ps_decode(ps, &base, &id)) {
        nvic_disable_irq(uart_v1_irqn(id));
        nvic_clear_pending(uart_v1_irqn(id));
        reg_write32(reg_at(base, offsetof(USART_TypeDef, CR1)), 0U);
        (void)rcc_periph_reset_pulse(uart_v1_rcc(id));
        (void)rcc_periph_disable(uart_v1_rcc(id));
    }
    if (ps != NULL) {
        (void)memset(ps, 0, sizeof(*ps));
    }
}

void mdrv_uart_port_irq_enable(mdrv_uart_port_state_t *ps, bool enable) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    if (enable) {
        nvic_enable_irq(uart_v1_irqn(id));
    } else {
        nvic_disable_irq(uart_v1_irqn(id));
        nvic_clear_pending(uart_v1_irqn(id));
    }
}

void mdrv_uart_port_tx_irq_set(mdrv_uart_port_state_t *ps, bool txe_ie, bool tc_ie) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    reg_rmw32(reg_at(base, offsetof(USART_TypeDef, CR1)), USART_CR1_TXEIE | USART_CR1_TCIE,
              (txe_ie ? USART_CR1_TXEIE : 0U) | (tc_ie ? USART_CR1_TCIE : 0U));
}

void mdrv_uart_port_rx_irq_set(mdrv_uart_port_state_t *ps, bool rxne_ie, bool error_ie) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    reg_rmw32(reg_at(base, offsetof(USART_TypeDef, CR1)), USART_CR1_RXNEIE | USART_CR1_PEIE,
              (rxne_ie ? USART_CR1_RXNEIE : 0U) | (error_ie ? USART_CR1_PEIE : 0U));
    reg_rmw32(reg_at(base, offsetof(USART_TypeDef, CR3)), USART_CR3_EIE,
              error_ie ? USART_CR3_EIE : 0U);
}

void mdrv_uart_port_dma_set(mdrv_uart_port_state_t *ps, bool tx_dma, bool rx_dma) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    reg_rmw32(reg_at(base, offsetof(USART_TypeDef, CR3)), USART_CR3_DMAT | USART_CR3_DMAR,
              (tx_dma ? USART_CR3_DMAT : 0U) | (rx_dma ? USART_CR3_DMAR : 0U));
}

uint32_t mdrv_uart_port_status(mdrv_uart_port_state_t *ps) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return 0U;
    }
    uint32_t sr = reg_read32(reg_at(base, offsetof(USART_TypeDef, SR)));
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

uint32_t mdrv_uart_port_rx_get(mdrv_uart_port_state_t *ps) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return 0U;
    }
    /* RM0008 §27.6.1: reading DR after SR clears RXNE and PE/FE/NE/ORE/IDLE. */
    return reg_read32(reg_at(base, offsetof(USART_TypeDef, DR))) & 0x1FFU;
}

void mdrv_uart_port_tx_put(mdrv_uart_port_state_t *ps, uint32_t data) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    reg_write32(reg_at(base, offsetof(USART_TypeDef, DR)), data & 0x1FFU);
}

void mdrv_uart_port_clear_flags(mdrv_uart_port_state_t *ps, uint32_t mask) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    if ((mask & (MDRV_UART_PSTAT_PE | MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_NE |
                 MDRV_UART_PSTAT_ORE | MDRV_UART_PSTAT_IDLE)) != 0U) {
        /* RM0008 §27.6.1: SR read followed by DR read clears these flags.
         * ES096 §2.9.1: wait for RXNE before clearing PE. */
        (void)reg_read32(reg_at(base, offsetof(USART_TypeDef, SR)));
        (void)reg_read32(reg_at(base, offsetof(USART_TypeDef, DR)));
    }
    if ((mask & MDRV_UART_PSTAT_TC) != 0U) {
        /* RM0008 §27.6.1: TC is rc_w0: write 0 to clear. */
        reg_write32(reg_at(base, offsetof(USART_TypeDef, SR)), 0U);
    }
}

uint32_t mdrv_uart_port_dma_addr(mdrv_uart_port_state_t *ps, mdrv_dir_t dir) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    (void)dir;
    if (!ps_decode(ps, &base, &id)) {
        return 0U;
    }
    return (uint32_t)(base + (uintptr_t)offsetof(USART_TypeDef, DR));
}

void mdrv_uart_port_wait_poll(mdrv_uart_port_state_t *ps) {
    (void)ps;
}
