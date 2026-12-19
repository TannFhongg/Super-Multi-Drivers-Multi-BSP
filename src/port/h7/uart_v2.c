/* uart_v2.c — USART v2 register backend for STM32H743 (USART1-3/6, UART4/5/7/8).
 *
 * Register access goes through src/port/common/reg.h with offsets from the
 * CMSIS USART_TypeDef layout. Sources:
 *  - RM0433 Rev 9 §48.5.7 (baud rate and USARTDIV, PRESC), §48.5.3 (word
 *    length M0/M1), §48.5.12 Table 408 (frame formats with parity), §48.8.1
 *    (CR1), §48.8.2 (CR2), §48.8.3 (CR3), §48.8.5 (BRR), §48.8.8 (ISR),
 *    §48.8.10 (ICR write-1-to-clear), §48.8.11 (RDR), §48.8.12 (TDR),
 *    §48.8.14 (PRESC, writable only when UE=0).
 *  - ES0392 Rev 16 §2.20.5 (keep ABREN=0), §2.20.6 (keep ONEBIT=0).
 *
 * v1.0 configuration: OVER16 only (ADR-0013), FIFO disabled (FIFOEN=0, the
 * reset default: RXNE/TXE semantics identical to v1), no flow control, no
 * DE/receiver-timeout.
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

_Static_assert(offsetof(USART_TypeDef, CR1) == 0x00U, "USART_CR1 offset");
_Static_assert(offsetof(USART_TypeDef, CR2) == 0x04U, "USART_CR2 offset");
_Static_assert(offsetof(USART_TypeDef, CR3) == 0x08U, "USART_CR3 offset");
_Static_assert(offsetof(USART_TypeDef, BRR) == 0x0CU, "USART_BRR offset");
_Static_assert(offsetof(USART_TypeDef, ISR) == 0x1CU, "USART_ISR offset");
_Static_assert(offsetof(USART_TypeDef, ICR) == 0x20U, "USART_ICR offset");
_Static_assert(offsetof(USART_TypeDef, RDR) == 0x24U, "USART_RDR offset");
_Static_assert(offsetof(USART_TypeDef, TDR) == 0x28U, "USART_TDR offset");
_Static_assert(offsetof(USART_TypeDef, PRESC) == 0x2CU, "USART_PRESC offset");

enum { PS_MAGIC = 0, PS_BASE_LO, PS_BASE_HI, PS_ID, PS_WORDS_USED };
#define PS_MAGIC_VALUE 0x56324841UL /* "H2AV" */

static uintptr_t uart_v2_base(mdrv_uart_id_t id) {
    if (id == MDRV_UART1) {
        return (uintptr_t)USART1_BASE;
    }
    if (id == MDRV_UART2) {
        return (uintptr_t)USART2_BASE;
    }
    if (id == MDRV_UART3) {
        return (uintptr_t)USART3_BASE;
    }
    if (id == MDRV_UART4) {
        return (uintptr_t)UART4_BASE;
    }
    if (id == MDRV_UART5) {
        return (uintptr_t)UART5_BASE;
    }
    if (id == MDRV_UART6) {
        return (uintptr_t)USART6_BASE;
    }
    if (id == MDRV_UART7) {
        return (uintptr_t)UART7_BASE;
    }
    return (id == MDRV_UART8) ? ((uintptr_t)UART8_BASE) : (0U);
}

static rcc_periph_t uart_v2_rcc(mdrv_uart_id_t id) {
    if (id == MDRV_UART1) {
        return RCC_PERIPH_USART1;
    }
    if (id == MDRV_UART2) {
        return RCC_PERIPH_USART2;
    }
    if (id == MDRV_UART3) {
        return RCC_PERIPH_USART3;
    }
    if (id == MDRV_UART4) {
        return RCC_PERIPH_UART4;
    }
    if (id == MDRV_UART5) {
        return RCC_PERIPH_UART5;
    }
    if (id == MDRV_UART6) {
        return RCC_PERIPH_USART6;
    }
    return (id == MDRV_UART7) ? (RCC_PERIPH_UART7) : (RCC_PERIPH_UART8);
}

static uint32_t uart_v2_irqn(mdrv_uart_id_t id) {
    if (id == MDRV_UART1) {
        return (uint32_t)USART1_IRQn;
    }
    if (id == MDRV_UART2) {
        return (uint32_t)USART2_IRQn;
    }
    if (id == MDRV_UART3) {
        return (uint32_t)USART3_IRQn;
    }
    if (id == MDRV_UART4) {
        return (uint32_t)UART4_IRQn;
    }
    if (id == MDRV_UART5) {
        return (uint32_t)UART5_IRQn;
    }
    if (id == MDRV_UART6) {
        return (uint32_t)USART6_IRQn;
    }
    return (id == MDRV_UART7) ? ((uint32_t)UART7_IRQn) : ((uint32_t)UART8_IRQn);
}

bool mdrv_uart_port_id_valid(mdrv_uart_id_t id) {
    return ((uint32_t)id >= 1U) && ((uint32_t)id <= 8U);
}

bool mdrv_uart_port_format_supported(mdrv_uart_format_t fmt) {
    /* v2 supports 7N1 (M[1:0]=10); 9N1/9E1/9O1 cannot be represented by the
     * byte-oriented uint8_t API without silent truncation. */
    return (uint32_t)fmt <= (uint32_t)MDRV_UART_FMT_7O1;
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

/* RM0433 §48.5.3/§48.5.12 Table 408 word length + parity encoding.
 * M[1:0] = 00: 8-bit word, = 01: 9-bit word, = 10: 7-bit word.
 * With PCE=1 the parity bit occupies the MSB of the word, so a 7-data-bit
 * parity frame uses M=01 (8-bit word = 7 data + parity); M=10 gives 6+parity.
 * Table 408: 7E1/7O1 -> M=01 PCE=1; 7N1 -> M=10 PCE=0; 8E1/8O1 -> M=00 PCE=1. */
static uint32_t cr1_format_bits(mdrv_uart_format_t fmt) {
    uint32_t v = 0U;
    bool pce = (fmt == MDRV_UART_FMT_8E1) || (fmt == MDRV_UART_FMT_8O1) ||
               (fmt == MDRV_UART_FMT_7E1) || (fmt == MDRV_UART_FMT_7O1);
    bool odd = (fmt == MDRV_UART_FMT_8O1) || (fmt == MDRV_UART_FMT_7O1);
    if (pce) {
        v |= USART_CR1_PCE;
    }
    if (odd) {
        v |= USART_CR1_PS;
    }
    if (fmt == MDRV_UART_FMT_7N1) {
        v |= USART_CR1_M1; /* M[1:0]=10: 7 data bits, no parity */
    } else if (fmt == MDRV_UART_FMT_7E1 || fmt == MDRV_UART_FMT_7O1) {
        v |= USART_CR1_M0; /* M[1:0]=01 + PCE: 8-bit word = 7 data + parity */
    } else {
        /* 8N1/8E1/8O1/8N2: M[1:0]=00 (8-bit word; parity takes MSB when PCE) */
    }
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
    (void)rcc_periph_enable(uart_v2_rcc(id));
    uintptr_t base = uart_v2_base(id);
    volatile uint32_t *cr1 = reg_at(base, offsetof(USART_TypeDef, CR1));
    volatile uint32_t *cr2 = reg_at(base, offsetof(USART_TypeDef, CR2));
    volatile uint32_t *cr3 = reg_at(base, offsetof(USART_TypeDef, CR3));
    /* RM0433 §48.8.14: PRESC only writable when UE=0; BRR also written while
     * disabled. FIFOEN=0 (reset default), OVRDIS=0: overrun detection enabled. */
    reg_write32(cr1, 0U);
    reg_write32(cr2, (cfg->format == MDRV_UART_FMT_8N2) ? USART_CR2_STOP_1 : 0U);
    reg_write32(cr3, 0U);
    reg_write32(reg_at(base, offsetof(USART_TypeDef, PRESC)),
                (uint32_t)baud->presc_code & USART_PRESC_PRESCALER_Msk);
    reg_write32(reg_at(base, offsetof(USART_TypeDef, BRR)), (uint32_t)baud->brr);
    /* Clear any stale status flags before enabling (RM0433 §48.8.10). */
    reg_write32(reg_at(base, offsetof(USART_TypeDef, ICR)),
                USART_ICR_PECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_ORECF |
                    USART_ICR_IDLECF | USART_ICR_TCCF);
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
        nvic_disable_irq(uart_v2_irqn(id));
        nvic_clear_pending(uart_v2_irqn(id));
        /* RM0433 §48.8.1: disable UE/TE/RE; wait TEACK/REACK is not required
         * before a reset pulse. */
        reg_write32(reg_at(base, offsetof(USART_TypeDef, CR1)), 0U);
        (void)rcc_periph_reset_pulse(uart_v2_rcc(id));
        (void)rcc_periph_disable(uart_v2_rcc(id));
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
        nvic_enable_irq(uart_v2_irqn(id));
    } else {
        nvic_disable_irq(uart_v2_irqn(id));
        nvic_clear_pending(uart_v2_irqn(id));
    }
}

void mdrv_uart_port_tx_irq_set(mdrv_uart_port_state_t *ps, bool txe_ie, bool tc_ie) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    reg_rmw32(reg_at(base, offsetof(USART_TypeDef, CR1)),
              USART_CR1_TXEIE_TXFNFIE | USART_CR1_TCIE,
              (txe_ie ? USART_CR1_TXEIE_TXFNFIE : 0U) | (tc_ie ? USART_CR1_TCIE : 0U));
}

void mdrv_uart_port_rx_irq_set(mdrv_uart_port_state_t *ps, bool rxne_ie, bool error_ie) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    reg_rmw32(reg_at(base, offsetof(USART_TypeDef, CR1)),
              USART_CR1_RXNEIE_RXFNEIE | USART_CR1_PEIE,
              (rxne_ie ? USART_CR1_RXNEIE_RXFNEIE : 0U) | (error_ie ? USART_CR1_PEIE : 0U));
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
    uint32_t isr = reg_read32(reg_at(base, offsetof(USART_TypeDef, ISR)));
    uint32_t p = 0U;
    p |= ((isr & USART_ISR_RXNE_RXFNE) != 0U) ? MDRV_UART_PSTAT_RXNE : 0U;
    p |= ((isr & USART_ISR_TXE_TXFNF) != 0U) ? MDRV_UART_PSTAT_TXE : 0U;
    p |= ((isr & USART_ISR_TC) != 0U) ? MDRV_UART_PSTAT_TC : 0U;
    p |= ((isr & USART_ISR_PE) != 0U) ? MDRV_UART_PSTAT_PE : 0U;
    p |= ((isr & USART_ISR_FE) != 0U) ? MDRV_UART_PSTAT_FE : 0U;
    p |= ((isr & USART_ISR_NE) != 0U) ? MDRV_UART_PSTAT_NE : 0U;
    p |= ((isr & USART_ISR_ORE) != 0U) ? MDRV_UART_PSTAT_ORE : 0U;
    p |= ((isr & USART_ISR_IDLE) != 0U) ? MDRV_UART_PSTAT_IDLE : 0U;
    return p;
}

uint32_t mdrv_uart_port_rx_get(mdrv_uart_port_state_t *ps) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return 0U;
    }
    /* RM0433 §48.8.11: reading RDR clears RXNE/RXFNE (error flags need ICR). */
    return reg_read32(reg_at(base, offsetof(USART_TypeDef, RDR))) & 0x1FFU;
}

void mdrv_uart_port_tx_put(mdrv_uart_port_state_t *ps, uint32_t data) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    reg_write32(reg_at(base, offsetof(USART_TypeDef, TDR)), data & 0x1FFU);
}

void mdrv_uart_port_clear_flags(mdrv_uart_port_state_t *ps, uint32_t mask) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return;
    }
    uint32_t icr = 0U;
    icr |= ((mask & MDRV_UART_PSTAT_PE) != 0U) ? USART_ICR_PECF : 0U;
    icr |= ((mask & MDRV_UART_PSTAT_FE) != 0U) ? USART_ICR_FECF : 0U;
    icr |= ((mask & MDRV_UART_PSTAT_NE) != 0U) ? USART_ICR_NECF : 0U;
    icr |= ((mask & MDRV_UART_PSTAT_ORE) != 0U) ? USART_ICR_ORECF : 0U;
    icr |= ((mask & MDRV_UART_PSTAT_IDLE) != 0U) ? USART_ICR_IDLECF : 0U;
    icr |= ((mask & MDRV_UART_PSTAT_TC) != 0U) ? USART_ICR_TCCF : 0U;
    if (icr != 0U) {
        /* RM0433 §48.8.10: write 1 to clear the selected flags. */
        reg_write32(reg_at(base, offsetof(USART_TypeDef, ICR)), icr);
    }
}

uint32_t mdrv_uart_port_dma_addr(mdrv_uart_port_state_t *ps, mdrv_dir_t dir) {
    uintptr_t base = 0U;
    mdrv_uart_id_t id = MDRV_UART1;
    if (!ps_decode(ps, &base, &id)) {
        return 0U;
    }
    size_t off = (dir == MDRV_DIR_TX) ? offsetof(USART_TypeDef, TDR)
                                      : offsetof(USART_TypeDef, RDR);
    return (uint32_t)(base + (uintptr_t)off);
}

void mdrv_uart_port_wait_poll(mdrv_uart_port_state_t *ps) {
    (void)ps;
}
