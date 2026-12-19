#include "mdrv_shadow_h7.h"

#include <string.h>

#include "mdrv_reg_shim.h"

#define H7_STREAM_FEIF  (1U << 0)
#define H7_STREAM_DMEIF (1U << 2)
#define H7_STREAM_TEIF  (1U << 3)
#define H7_STREAM_HTIF  (1U << 4)
#define H7_STREAM_TCIF  (1U << 5)
#define H7_STREAM_ALL   (H7_STREAM_FEIF | H7_STREAM_DMEIF | H7_STREAM_TEIF | H7_STREAM_HTIF | H7_STREAM_TCIF)

static const uint8_t k_h7_stream_shift[4] = {0U, 6U, 16U, 22U};

typedef struct {
    const uint8_t *m2m_src;
    uint8_t *m2m_dst;
    uint8_t *mem_buf;
    size_t mem_len;
    size_t pos;
    uint32_t programmed_ndt;
    uint32_t ndtr_state;
    uint32_t uart_idx;
    bool en_active;
    bool has_mem;
    bool has_m2m;
    bool has_uart;
} h7_dma_binding_t;

typedef struct {
    uint32_t isr_state[MDRV_SHADOW_H7_USART_COUNT];
    uint32_t brr_state[MDRV_SHADOW_H7_USART_COUNT];
    uint32_t presc_state[MDRV_SHADOW_H7_USART_COUNT];
    uint32_t rdr_byte[MDRV_SHADOW_H7_USART_COUNT];
    uint32_t prev_cr1[MDRV_SHADOW_H7_USART_COUNT];
    mdrv_shadow_uart_ctl_t uart_ctl[MDRV_SHADOW_H7_USART_COUNT];
    uint32_t dma_lisr[MDRV_SHADOW_H7_DMA_CTRL_COUNT];
    uint32_t dma_hisr[MDRV_SHADOW_H7_DMA_CTRL_COUNT];
    uint32_t dmamux_csr;
    mdrv_shadow_dma_ctl_t dma_ctl[MDRV_SHADOW_H7_DMA_CTRL_COUNT][MDRV_SHADOW_H7_DMA_STREAM_MAX];
    h7_dma_binding_t dma_bind[MDRV_SHADOW_H7_DMA_CTRL_COUNT][MDRV_SHADOW_H7_DMA_STREAM_MAX];
    uint32_t prev_ahb1rstr;
    uint32_t prev_apb1lrstr;
    uint32_t prev_apb2rstr;
} h7_shadow_meta_t;

mdrv_shadow_h7_bank_t g_mdrv_shadow_h7;
static h7_shadow_meta_t g_h7_meta;

static bool match_reg_addr(uintptr_t addr, const volatile uint32_t *reg) {
    return addr == (uintptr_t)reg;
}

static void reset_uart_hw(uint32_t idx) {
    (void)memset(&g_mdrv_shadow_h7.usart[idx], 0, sizeof(g_mdrv_shadow_h7.usart[idx]));
    g_h7_meta.isr_state[idx] = USART_ISR_TXE_TXFNF_Msk | USART_ISR_TC_Msk; /* RM0433 §48.8.8 */
    g_h7_meta.brr_state[idx] = 0U;
    g_h7_meta.presc_state[idx] = 0U;
    g_h7_meta.rdr_byte[idx] = 0U;
    g_h7_meta.prev_cr1[idx] = 0U;
    g_mdrv_shadow_h7.usart[idx].ISR = g_h7_meta.isr_state[idx];
    g_h7_meta.uart_ctl[idx].tc_cleared = false;
    g_h7_meta.uart_ctl[idx].tx_polls_left = 0U;
    g_h7_meta.uart_ctl[idx].teack_polls_left = 0U;
    g_h7_meta.uart_ctl[idx].reack_polls_left = 0U;
}

static void reset_dma_hw(uint32_t ctrl) {
    (void)memset(&g_mdrv_shadow_h7.dma_block[ctrl].ctrl, 0, sizeof(g_mdrv_shadow_h7.dma_block[ctrl].ctrl));
    g_h7_meta.dma_lisr[ctrl] = 0U;
    g_h7_meta.dma_hisr[ctrl] = 0U;
    for (uint32_t s = 0U; s < MDRV_SHADOW_H7_DMA_STREAM_MAX; s++) {
        (void)memset(&g_mdrv_shadow_h7.dma_block[ctrl].stream[s], 0,
                     sizeof(g_mdrv_shadow_h7.dma_block[ctrl].stream[s]));
        g_mdrv_shadow_h7.dma_block[ctrl].stream[s].FCR = 0x00000021U; /* RM0433 §15.5.10 reset value */
        g_h7_meta.dma_ctl[ctrl][s].en_clear_pending = false;
        g_h7_meta.dma_ctl[ctrl][s].en_clear_polls_left = 0U;
        g_h7_meta.dma_bind[ctrl][s].programmed_ndt = 0U;
        g_h7_meta.dma_bind[ctrl][s].ndtr_state = 0U;
        g_h7_meta.dma_bind[ctrl][s].pos = 0U;
        g_h7_meta.dma_bind[ctrl][s].en_active = false;
    }
}

static void set_dma_flag(uint32_t ctrl, uint32_t stream, uint32_t flag_bits) {
    uint32_t shift = k_h7_stream_shift[stream & 3U];
    uint32_t masked = (flag_bits & H7_STREAM_ALL) << shift;
    if (stream < 4U) {
        g_h7_meta.dma_lisr[ctrl] |= masked;
        g_mdrv_shadow_h7.dma_block[ctrl].ctrl.LISR = g_h7_meta.dma_lisr[ctrl];
    } else {
        g_h7_meta.dma_hisr[ctrl] |= masked;
        g_mdrv_shadow_h7.dma_block[ctrl].ctrl.HISR = g_h7_meta.dma_hisr[ctrl];
    }
}

static bool find_uart_idx(uintptr_t addr, uint32_t *out_idx) {
    for (uint32_t i = 0U; i < MDRV_SHADOW_H7_USART_COUNT; i++) {
        uintptr_t base = (uintptr_t)&g_mdrv_shadow_h7.usart[i];
        if ((addr >= base) && (addr < (base + sizeof(USART_TypeDef)))) {
            *out_idx = i;
            return true;
        }
    }
    return false;
}

static bool find_dma_stream(uintptr_t addr, uint32_t *out_ctrl, uint32_t *out_stream) {
    for (uint32_t c = 0U; c < MDRV_SHADOW_H7_DMA_CTRL_COUNT; c++) {
        for (uint32_t s = 0U; s < MDRV_SHADOW_H7_DMA_STREAM_MAX; s++) {
            uintptr_t base = (uintptr_t)&g_mdrv_shadow_h7.dma_block[c].stream[s];
            if ((addr >= base) && (addr < (base + sizeof(DMA_Stream_TypeDef)))) {
                *out_ctrl = c;
                *out_stream = s;
                return true;
            }
        }
    }
    return false;
}

static void refresh_uart_isr(uint32_t idx) {
    USART_TypeDef *u = &g_mdrv_shadow_h7.usart[idx];
    mdrv_shadow_uart_ctl_t *ctl = &g_h7_meta.uart_ctl[idx];
    mdrv_shadow_rx_item_t front;

    if (ctl->tx_polls_left > 0U) {
        g_h7_meta.isr_state[idx] &= ~(USART_ISR_TXE_TXFNF_Msk | USART_ISR_TC_Msk);
    } else {
        g_h7_meta.isr_state[idx] |= USART_ISR_TXE_TXFNF_Msk;
        if (ctl->tc_cleared) {
            g_h7_meta.isr_state[idx] &= ~USART_ISR_TC_Msk;
        } else {
            g_h7_meta.isr_state[idx] |= USART_ISR_TC_Msk;
        }
    }
    if (mdrv_shadow_uart_rx_peek(ctl, &front)) {
        g_h7_meta.isr_state[idx] |= USART_ISR_RXNE_RXFNE_Msk | (uint32_t)(front.err_flags & 0x07U);
    } else {
        g_h7_meta.isr_state[idx] &= ~USART_ISR_RXNE_RXFNE_Msk;
    }

    uint32_t cr1 = u->CR1;
    bool te_on = ((cr1 & (USART_CR1_UE_Msk | USART_CR1_TE_Msk)) == (USART_CR1_UE_Msk | USART_CR1_TE_Msk));
    bool re_on = ((cr1 & (USART_CR1_UE_Msk | USART_CR1_RE_Msk)) == (USART_CR1_UE_Msk | USART_CR1_RE_Msk));
    if (te_on && (ctl->teack_polls_left == 0U)) {
        g_h7_meta.isr_state[idx] |= USART_ISR_TEACK_Msk;
    } else {
        g_h7_meta.isr_state[idx] &= ~USART_ISR_TEACK_Msk;
    }
    if (re_on && (ctl->reack_polls_left == 0U)) {
        g_h7_meta.isr_state[idx] |= USART_ISR_REACK_Msk;
    } else {
        g_h7_meta.isr_state[idx] &= ~USART_ISR_REACK_Msk;
    }
    u->ISR = g_h7_meta.isr_state[idx];
}

static uint32_t handle_uart_read(uint32_t idx, uintptr_t addr, uint32_t raw_val) {
    USART_TypeDef *u = &g_mdrv_shadow_h7.usart[idx];
    mdrv_shadow_uart_ctl_t *ctl = &g_h7_meta.uart_ctl[idx];
    if (!mdrv_shadow_h7_uart_clock_enabled(idx)) {
        ctl->unclocked_access_count++;
    }
    if (match_reg_addr(addr, &u->ICR) || match_reg_addr(addr, &u->RQR)) {
        return 0U;
    }
    if (match_reg_addr(addr, &u->ISR)) {
        if (ctl->tx_polls_left > 0U) {
            ctl->tx_polls_left--;
        }
        if (ctl->teack_polls_left > 0U) {
            ctl->teack_polls_left--;
        }
        if (ctl->reack_polls_left > 0U) {
            ctl->reack_polls_left--;
        }
        refresh_uart_isr(idx);
        return g_h7_meta.isr_state[idx];
    }
    if (match_reg_addr(addr, &u->RDR)) {
        mdrv_shadow_rx_item_t item;
        if (mdrv_shadow_uart_rx_pop(ctl, &item)) {
            g_h7_meta.rdr_byte[idx] = item.data;
        }
        /* USART v2: reading RDR clears RXNE, NOT PE/FE/NE/ORE/IDLE (cleared via ICR). */
        refresh_uart_isr(idx);
        u->RDR = g_h7_meta.rdr_byte[idx];
        return g_h7_meta.rdr_byte[idx];
    }
    return raw_val;
}

static void handle_uart_icr_write(uint32_t idx, uint32_t new_val) {
    uint32_t clear_mask = 0U;
    if ((new_val & USART_ICR_PECF_Msk) != 0U) {
        clear_mask |= USART_ISR_PE_Msk;
    }
    if ((new_val & USART_ICR_FECF_Msk) != 0U) {
        clear_mask |= USART_ISR_FE_Msk;
    }
    if ((new_val & USART_ICR_NECF_Msk) != 0U) {
        clear_mask |= USART_ISR_NE_Msk;
    }
    if ((new_val & USART_ICR_ORECF_Msk) != 0U) {
        clear_mask |= USART_ISR_ORE_Msk;
    }
    if ((new_val & USART_ICR_IDLECF_Msk) != 0U) {
        clear_mask |= USART_ISR_IDLE_Msk;
    }
    if ((new_val & USART_ICR_TCCF_Msk) != 0U) {
        g_h7_meta.uart_ctl[idx].tc_cleared = true;
        clear_mask |= USART_ISR_TC_Msk;
    }
    g_h7_meta.isr_state[idx] &= ~clear_mask;
    g_mdrv_shadow_h7.usart[idx].ISR = g_h7_meta.isr_state[idx];
    g_mdrv_shadow_h7.usart[idx].ICR = 0U;
}

static void handle_uart_cr1_write(uint32_t idx, uint32_t new_val) {
    mdrv_shadow_uart_ctl_t *ctl = &g_h7_meta.uart_ctl[idx];
    uint32_t prev = g_h7_meta.prev_cr1[idx];
    uint32_t te_mask = USART_CR1_UE_Msk | USART_CR1_TE_Msk;
    uint32_t re_mask = USART_CR1_UE_Msk | USART_CR1_RE_Msk;
    if (((prev & te_mask) != te_mask) && ((new_val & te_mask) == te_mask)) {
        ctl->teack_polls_left = ctl->ack_delay_polls;
    }
    if (((prev & re_mask) != re_mask) && ((new_val & re_mask) == re_mask)) {
        ctl->reack_polls_left = ctl->ack_delay_polls;
    }
    g_h7_meta.prev_cr1[idx] = new_val;
    refresh_uart_isr(idx);
}

static void handle_uart_write(uint32_t idx, uintptr_t addr, uint32_t new_val) {
    USART_TypeDef *u = &g_mdrv_shadow_h7.usart[idx];
    mdrv_shadow_uart_ctl_t *ctl = &g_h7_meta.uart_ctl[idx];
    if (!mdrv_shadow_h7_uart_clock_enabled(idx)) {
        ctl->unclocked_access_count++;
    }
    if (match_reg_addr(addr, &u->CR1)) {
        handle_uart_cr1_write(idx, new_val);
        return;
    }
    if (match_reg_addr(addr, &u->ICR)) {
        handle_uart_icr_write(idx, new_val);
        return;
    }
    if (match_reg_addr(addr, &u->RQR)) {
        if ((new_val & USART_RQR_RXFRQ_Msk) != 0U) {
            mdrv_shadow_uart_rx_flush(ctl);
        }
        u->RQR = 0U;
        refresh_uart_isr(idx);
        return;
    }
    if (match_reg_addr(addr, &u->RDR)) {
        u->RDR = g_h7_meta.rdr_byte[idx]; /* RDR is read-only */
        return;
    }
    if (match_reg_addr(addr, &u->BRR)) {
        if ((u->CR1 & USART_CR1_UE_Msk) != 0U) {
            ctl->brr_write_while_enabled_count++;
            u->BRR = g_h7_meta.brr_state[idx];
        } else {
            g_h7_meta.brr_state[idx] = new_val & 0xFFFFU;
            u->BRR = g_h7_meta.brr_state[idx];
        }
        return;
    }
    if (match_reg_addr(addr, &u->PRESC)) {
        if ((u->CR1 & USART_CR1_UE_Msk) != 0U) {
            /* RM0433 §48.8.14: PRESC can only be written when UE=0. */
            ctl->presc_write_while_enabled_count++;
            u->PRESC = g_h7_meta.presc_state[idx];
        } else {
            g_h7_meta.presc_state[idx] = new_val & USART_PRESC_PRESCALER_Msk;
            u->PRESC = g_h7_meta.presc_state[idx];
        }
        return;
    }
    if (match_reg_addr(addr, &u->TDR)) {
        uint8_t byte = (uint8_t)(new_val & 0xFFU);
        if ((u->CR1 & (USART_CR1_UE_Msk | USART_CR1_TE_Msk)) == (USART_CR1_UE_Msk | USART_CR1_TE_Msk)) {
            (void)mdrv_shadow_uart_tx_push(ctl, byte);
            if (ctl->loopback) {
                (void)mdrv_shadow_uart_rx_push(ctl, byte, MDRV_SHADOW_ERR_NONE);
            }
            ctl->tc_cleared = false;
            ctl->tx_polls_left = ctl->tx_stall_polls;
        }
        refresh_uart_isr(idx);
    }
}

static void handle_rcc_reset_edges(uint32_t new_val, uint32_t bus) {
    uint32_t rising = 0U;
    if (bus == 0U) {
        rising = new_val & ~g_h7_meta.prev_ahb1rstr;
        if ((rising & (1U << RCC_AHB1RSTR_DMA1RST_Pos)) != 0U) {
            reset_dma_hw(0U);
        }
        if ((rising & (1U << RCC_AHB1RSTR_DMA2RST_Pos)) != 0U) {
            reset_dma_hw(1U);
        }
        g_h7_meta.prev_ahb1rstr = new_val;
    } else if (bus == 1U) {
        static const uint8_t k_apb1l_bits[6] = {
            RCC_APB1LRSTR_USART2RST_Pos, RCC_APB1LRSTR_USART3RST_Pos,
            RCC_APB1LRSTR_UART4RST_Pos,  RCC_APB1LRSTR_UART5RST_Pos,
            RCC_APB1LRSTR_UART7RST_Pos,  RCC_APB1LRSTR_UART8RST_Pos,
        };
        static const uint8_t k_apb1l_idxs[6] = {1U, 2U, 3U, 4U, 6U, 7U};
        rising = new_val & ~g_h7_meta.prev_apb1lrstr;
        for (size_t i = 0U; i < 6U; i++) {
            if ((rising & (1U << k_apb1l_bits[i])) != 0U) {
                reset_uart_hw(k_apb1l_idxs[i]);
            }
        }
        g_h7_meta.prev_apb1lrstr = new_val;
    } else {
        rising = new_val & ~g_h7_meta.prev_apb2rstr;
        if ((rising & (1U << RCC_APB2RSTR_USART1RST_Pos)) != 0U) {
            reset_uart_hw(0U);
        }
        if ((rising & (1U << RCC_APB2RSTR_USART6RST_Pos)) != 0U) {
            reset_uart_hw(5U);
        }
        g_h7_meta.prev_apb2rstr = new_val;
    }
}

static uint32_t h7_read_hook(const volatile uint32_t *addr, uint32_t raw_val, void *ctx) {
    uintptr_t a = (uintptr_t)addr;
    uint32_t c = 0U;
    uint32_t s = 0U;
    (void)ctx;

    if (match_reg_addr(a, &g_mdrv_shadow_h7.dmamux1_status.CFR)) {
        return 0U;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_h7.dmamux1_status.CSR)) {
        return g_h7_meta.dmamux_csr;
    }
    for (c = 0U; c < MDRV_SHADOW_H7_DMA_CTRL_COUNT; c++) {
        if (match_reg_addr(a, &g_mdrv_shadow_h7.dma_block[c].ctrl.LIFCR) ||
            match_reg_addr(a, &g_mdrv_shadow_h7.dma_block[c].ctrl.HIFCR)) {
            return 0U;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_h7.dma_block[c].ctrl.LISR)) {
            return g_h7_meta.dma_lisr[c];
        }
        if (match_reg_addr(a, &g_mdrv_shadow_h7.dma_block[c].ctrl.HISR)) {
            return g_h7_meta.dma_hisr[c];
        }
    }
    if (find_dma_stream(a, &c, &s)) {
        mdrv_shadow_dma_ctl_t *ctl = &g_h7_meta.dma_ctl[c][s];
        if (!mdrv_shadow_h7_dma_clock_enabled(c)) {
            ctl->unclocked_access_count++;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_h7.dma_block[c].stream[s].CR) && ctl->en_clear_pending) {
            if (ctl->en_clear_polls_left > 0U) {
                ctl->en_clear_polls_left--;
                return raw_val | DMA_SxCR_EN_Msk;
            }
            ctl->en_clear_pending = false;
            g_mdrv_shadow_h7.dma_block[c].stream[s].CR = raw_val & ~DMA_SxCR_EN_Msk;
            g_h7_meta.dma_bind[c][s].en_active = false;
            return g_mdrv_shadow_h7.dma_block[c].stream[s].CR;
        }
        return raw_val;
    }
    if (find_uart_idx(a, &s)) {
        return handle_uart_read(s, a, raw_val);
    }
    return raw_val;
}

static void h7_write_hook(volatile uint32_t *addr, uint32_t new_val, void *ctx) {
    uintptr_t a = (uintptr_t)addr;
    uint32_t c = 0U;
    uint32_t s = 0U;
    (void)ctx;

    if (match_reg_addr(a, &g_mdrv_shadow_h7.rcc.AHB1RSTR)) {
        handle_rcc_reset_edges(new_val, 0U);
        return;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_h7.rcc.APB1LRSTR)) {
        handle_rcc_reset_edges(new_val, 1U);
        return;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_h7.rcc.APB2RSTR)) {
        handle_rcc_reset_edges(new_val, 2U);
        return;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_h7.dmamux1_status.CFR)) {
        g_h7_meta.dmamux_csr &= ~new_val;
        g_mdrv_shadow_h7.dmamux1_status.CSR = g_h7_meta.dmamux_csr;
        g_mdrv_shadow_h7.dmamux1_status.CFR = 0U;
        return;
    }
    for (c = 0U; c < MDRV_SHADOW_H7_DMA_CTRL_COUNT; c++) {
        if (match_reg_addr(a, &g_mdrv_shadow_h7.dma_block[c].ctrl.LIFCR)) {
            g_h7_meta.dma_lisr[c] &= ~new_val;
            g_mdrv_shadow_h7.dma_block[c].ctrl.LISR = g_h7_meta.dma_lisr[c];
            g_mdrv_shadow_h7.dma_block[c].ctrl.LIFCR = 0U;
            return;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_h7.dma_block[c].ctrl.HIFCR)) {
            g_h7_meta.dma_hisr[c] &= ~new_val;
            g_mdrv_shadow_h7.dma_block[c].ctrl.HISR = g_h7_meta.dma_hisr[c];
            g_mdrv_shadow_h7.dma_block[c].ctrl.HIFCR = 0U;
            return;
        }
    }
    if (find_dma_stream(a, &c, &s)) {
        mdrv_shadow_dma_ctl_t *ctl = &g_h7_meta.dma_ctl[c][s];
        h7_dma_binding_t *b = &g_h7_meta.dma_bind[c][s];
        DMA_Stream_TypeDef *st = &g_mdrv_shadow_h7.dma_block[c].stream[s];
        if (!mdrv_shadow_h7_dma_clock_enabled(c)) {
            ctl->unclocked_access_count++;
        }
        if (match_reg_addr(a, &st->NDTR)) {
            if (b->en_active || ctl->en_clear_pending) {
                /* RM0433 §15.5.6: DMA_SxNDTR is read-only while EN=1. */
                st->NDTR = b->ndtr_state;
            } else {
                uint32_t masked = new_val & 0xFFFFU;
                st->NDTR = masked;
                b->ndtr_state = masked;
                b->programmed_ndt = masked;
                b->pos = 0U;
            }
            return;
        }
        if (match_reg_addr(a, &st->CR)) {
            if ((new_val & DMA_SxCR_EN_Msk) != 0U) {
                if (!b->en_active && (b->programmed_ndt == 0U)) {
                    uint32_t ndt = st->NDTR & 0xFFFFU;
                    b->programmed_ndt = ndt;
                    b->ndtr_state = ndt;
                    b->pos = 0U;
                }
                ctl->en_clear_pending = false;
                ctl->en_clear_polls_left = 0U;
                b->en_active = true;
            } else if (ctl->en_clear_pending) {
                /* Disable already pending: keep EN=1 and do not restart countdown. */
                st->CR = new_val | DMA_SxCR_EN_Msk;
            } else if (b->en_active && (ctl->en_clear_delay_polls > 0U)) {
                /* Only an active -> disabled transition starts delayed EN clear. */
                ctl->en_clear_pending = true;
                ctl->en_clear_polls_left = ctl->en_clear_delay_polls;
                st->CR = new_val | DMA_SxCR_EN_Msk;
                b->en_active = true;
            } else {
                ctl->en_clear_pending = false;
                ctl->en_clear_polls_left = 0U;
                b->en_active = false;
            }
        }
        return;
    }
    if (find_uart_idx(a, &s)) {
        handle_uart_write(s, a, new_val);
    }
}

void mdrv_shadow_h7_reset(void) {
    (void)memset(&g_mdrv_shadow_h7, 0, sizeof(g_mdrv_shadow_h7));
    (void)memset(&g_h7_meta, 0, sizeof(g_h7_meta));
    for (uint32_t i = 0U; i < MDRV_SHADOW_H7_USART_COUNT; i++) {
        reset_uart_hw(i);
    }
    for (uint32_t c = 0U; c < MDRV_SHADOW_H7_DMA_CTRL_COUNT; c++) {
        reset_dma_hw(c);
    }
}

void mdrv_shadow_h7_attach(void) {
    mdrv_reg_shim_set_bounds(&g_mdrv_shadow_h7, sizeof(g_mdrv_shadow_h7));
    mdrv_reg_shim_set_hooks(h7_read_hook, h7_write_hook, NULL);
}

bool mdrv_shadow_h7_uart_clock_enabled(uint32_t uart_idx) {
    static const uint8_t k_en_pos[MDRV_SHADOW_H7_USART_COUNT] = {
        RCC_APB2ENR_USART1EN_Pos,  RCC_APB1LENR_USART2EN_Pos,
        RCC_APB1LENR_USART3EN_Pos, RCC_APB1LENR_UART4EN_Pos,
        RCC_APB1LENR_UART5EN_Pos,  RCC_APB2ENR_USART6EN_Pos,
        RCC_APB1LENR_UART7EN_Pos,  RCC_APB1LENR_UART8EN_Pos,
    };
    if (uart_idx >= MDRV_SHADOW_H7_USART_COUNT) {
        return false;
    }
    if ((uart_idx == 0U) || (uart_idx == 5U)) {
        return (g_mdrv_shadow_h7.rcc.APB2ENR & (1U << k_en_pos[uart_idx])) != 0U;
    }
    return (g_mdrv_shadow_h7.rcc.APB1LENR & (1U << k_en_pos[uart_idx])) != 0U;
}

bool mdrv_shadow_h7_dma_clock_enabled(uint32_t ctrl_idx) {
    if (ctrl_idx == 0U) {
        return (g_mdrv_shadow_h7.rcc.AHB1ENR & (1U << RCC_AHB1ENR_DMA1EN_Pos)) != 0U;
    }
    if (ctrl_idx == 1U) {
        return (g_mdrv_shadow_h7.rcc.AHB1ENR & (1U << RCC_AHB1ENR_DMA2EN_Pos)) != 0U;
    }
    return false;
}

bool mdrv_shadow_h7_uart_inject_rx(uint32_t uart_idx, uint8_t byte, uint8_t err_flags) {
    if (uart_idx >= MDRV_SHADOW_H7_USART_COUNT) {
        return false;
    }
    bool ok = mdrv_shadow_uart_rx_push(&g_h7_meta.uart_ctl[uart_idx], byte, err_flags);
    refresh_uart_isr(uart_idx);
    return ok;
}

bool mdrv_shadow_h7_uart_inject_ore(uint32_t uart_idx) {
    if (uart_idx >= MDRV_SHADOW_H7_USART_COUNT) {
        return false;
    }
    if ((g_mdrv_shadow_h7.usart[uart_idx].CR3 & USART_CR3_OVRDIS_Msk) != 0U) {
        return false; /* Overrun detection disabled per RM0433 §48.8.3 */
    }
    g_h7_meta.isr_state[uart_idx] |= USART_ISR_ORE_Msk;
    g_mdrv_shadow_h7.usart[uart_idx].ISR = g_h7_meta.isr_state[uart_idx];
    return true;
}

bool mdrv_shadow_h7_uart_inject_idle(uint32_t uart_idx) {
    if (uart_idx >= MDRV_SHADOW_H7_USART_COUNT) {
        return false;
    }
    g_h7_meta.isr_state[uart_idx] |= USART_ISR_IDLE_Msk;
    g_mdrv_shadow_h7.usart[uart_idx].ISR = g_h7_meta.isr_state[uart_idx];
    return true;
}

void mdrv_shadow_h7_uart_set_loopback(uint32_t uart_idx, bool enable) {
    if (uart_idx < MDRV_SHADOW_H7_USART_COUNT) {
        g_h7_meta.uart_ctl[uart_idx].loopback = enable;
    }
}

void mdrv_shadow_h7_uart_set_tx_stall(uint32_t uart_idx, uint32_t polls) {
    if (uart_idx < MDRV_SHADOW_H7_USART_COUNT) {
        g_h7_meta.uart_ctl[uart_idx].tx_stall_polls = polls;
    }
}

void mdrv_shadow_h7_uart_set_ack_delay(uint32_t uart_idx, uint32_t polls) {
    if (uart_idx < MDRV_SHADOW_H7_USART_COUNT) {
        g_h7_meta.uart_ctl[uart_idx].ack_delay_polls = polls;
    }
}

void mdrv_shadow_h7_uart_set_busy(uint32_t uart_idx, bool busy) {
    if (uart_idx >= MDRV_SHADOW_H7_USART_COUNT) {
        return;
    }
    if (busy) {
        g_h7_meta.isr_state[uart_idx] |= USART_ISR_BUSY_Msk;
    } else {
        g_h7_meta.isr_state[uart_idx] &= ~USART_ISR_BUSY_Msk;
    }
    g_mdrv_shadow_h7.usart[uart_idx].ISR = g_h7_meta.isr_state[uart_idx];
}

const mdrv_shadow_uart_ctl_t *mdrv_shadow_h7_uart_ctl(uint32_t uart_idx) {
    return (uart_idx < MDRV_SHADOW_H7_USART_COUNT) ? &g_h7_meta.uart_ctl[uart_idx] : NULL;
}

const mdrv_shadow_dma_ctl_t *mdrv_shadow_h7_dma_ctl(uint32_t ctrl_idx, uint32_t stream_idx) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX)) {
        return NULL;
    }
    return &g_h7_meta.dma_ctl[ctrl_idx][stream_idx];
}

uint32_t mdrv_shadow_h7_dmamux_req_id(uint32_t ctrl_idx, uint32_t stream_idx) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX)) {
        return 0U;
    }
    uint32_t ch = (ctrl_idx * 8U) + stream_idx;
    return g_mdrv_shadow_h7.dmamux1_ch[ch].CCR & DMAMUX_CxCR_DMAREQ_ID_Msk;
}

bool mdrv_shadow_h7_dma_trbuff_set(uint32_t ctrl_idx, uint32_t stream_idx) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX)) {
        return false;
    }
    return (g_mdrv_shadow_h7.dma_block[ctrl_idx].stream[stream_idx].CR & DMA_SxCR_TRBUFF_Msk) != 0U;
}

void mdrv_shadow_h7_dmamux_inject_overrun(uint32_t mux_ch) {
    if (mux_ch < MDRV_SHADOW_H7_DMAMUX_CH_MAX) {
        g_h7_meta.dmamux_csr |= (1U << mux_ch);
        g_mdrv_shadow_h7.dmamux1_status.CSR = g_h7_meta.dmamux_csr;
    }
}

void mdrv_shadow_h7_dma_set_en_clear_delay(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t polls) {
    if ((ctrl_idx < MDRV_SHADOW_H7_DMA_CTRL_COUNT) &&
        (stream_idx < MDRV_SHADOW_H7_DMA_STREAM_MAX)) {
        g_h7_meta.dma_ctl[ctrl_idx][stream_idx].en_clear_delay_polls = polls;
    }
}

bool mdrv_shadow_h7_dma_inject_error(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t flag_mask) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX)) {
        return false;
    }
    set_dma_flag(ctrl_idx, stream_idx, flag_mask);
    return true;
}

bool mdrv_shadow_h7_dma_bind_mem(uint32_t ctrl_idx, uint32_t stream_idx, uint8_t *buf, size_t len) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX) || (buf == NULL)) {
        return false;
    }
    h7_dma_binding_t *b = &g_h7_meta.dma_bind[ctrl_idx][stream_idx];
    b->mem_buf = buf;
    b->mem_len = len;
    b->pos = 0U;
    b->has_mem = true;
    b->has_m2m = false;
    return true;
}

bool mdrv_shadow_h7_dma_bind_mem2mem(uint32_t ctrl_idx, uint32_t stream_idx, const uint8_t *src,
                                     uint8_t *dst, size_t len) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX) || (src == NULL) || (dst == NULL)) {
        return false;
    }
    h7_dma_binding_t *b = &g_h7_meta.dma_bind[ctrl_idx][stream_idx];
    b->m2m_src = src;
    b->m2m_dst = dst;
    b->mem_len = len;
    b->pos = 0U;
    b->has_m2m = true;
    b->has_mem = false;
    b->has_uart = false;
    return true;
}

bool mdrv_shadow_h7_dma_bind_uart(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t uart_idx) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX) ||
        (uart_idx >= MDRV_SHADOW_H7_USART_COUNT)) {
        return false;
    }
    g_h7_meta.dma_bind[ctrl_idx][stream_idx].uart_idx = uart_idx;
    g_h7_meta.dma_bind[ctrl_idx][stream_idx].has_uart = true;
    return true;
}

static bool dma_step_one_byte(DMA_Stream_TypeDef *st, h7_dma_binding_t *b) {
    uint32_t dir = (st->CR & DMA_SxCR_DIR_Msk) >> DMA_SxCR_DIR_Pos;
    if ((dir == 2U) && b->has_m2m && (b->pos < b->mem_len)) {
        b->m2m_dst[b->pos] = b->m2m_src[b->pos];
        b->pos++;
        return true;
    }
    if (b->has_mem && b->has_uart && (b->pos < b->mem_len)) {
        mdrv_shadow_uart_ctl_t *uctl = &g_h7_meta.uart_ctl[b->uart_idx];
        if (dir == 1U) {
            uint8_t byte = b->mem_buf[b->pos];
            (void)mdrv_shadow_uart_tx_push(uctl, byte);
            if (uctl->loopback) {
                (void)mdrv_shadow_uart_rx_push(uctl, byte, MDRV_SHADOW_ERR_NONE);
            }
            refresh_uart_isr(b->uart_idx);
            b->pos++;
            return true;
        }
        if (dir == 0U) {
            mdrv_shadow_rx_item_t item;
            if (!mdrv_shadow_uart_rx_pop(uctl, &item)) {
                return false;
            }
            b->mem_buf[b->pos] = item.data;
            refresh_uart_isr(b->uart_idx);
            b->pos++;
            return true;
        }
    }
    return false;
}

bool mdrv_shadow_h7_dma_step(uint32_t ctrl_idx, uint32_t stream_idx, size_t max_bytes) {
    if ((ctrl_idx >= MDRV_SHADOW_H7_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_H7_DMA_STREAM_MAX)) {
        return false;
    }
    DMA_Stream_TypeDef *st = &g_mdrv_shadow_h7.dma_block[ctrl_idx].stream[stream_idx];
    mdrv_shadow_dma_ctl_t *ctl = &g_h7_meta.dma_ctl[ctrl_idx][stream_idx];
    h7_dma_binding_t *b = &g_h7_meta.dma_bind[ctrl_idx][stream_idx];
    if (((st->CR & DMA_SxCR_EN_Msk) == 0U) || (st->NDTR == 0U) || (max_bytes == 0U)) {
        return false;
    }
    if (b->programmed_ndt == 0U) {
        b->programmed_ndt = st->NDTR & 0xFFFFU;
        b->ndtr_state = b->programmed_ndt;
    }
    /* RM0433 §15.3.10 / §15.5.6: use programmed NDTR for HT and circular reload;
     * binding mem_len only bounds host RAM accesses. */
    uint32_t initial = b->programmed_ndt;
    uint32_t half_point = initial / 2U;
    size_t moved = 0U;

    while ((moved < max_bytes) && (st->NDTR > 0U)) {
        if (!dma_step_one_byte(st, b)) {
            break;
        }
        st->NDTR--;
        b->ndtr_state = st->NDTR;
        moved++;
        if ((half_point > 0U) && (st->NDTR == half_point)) {
            set_dma_flag(ctrl_idx, stream_idx, H7_STREAM_HTIF);
        }
        if (st->NDTR == 0U) {
            set_dma_flag(ctrl_idx, stream_idx, H7_STREAM_TCIF);
            if ((st->CR & DMA_SxCR_CIRC_Msk) != 0U) {
                st->NDTR = initial;
                b->ndtr_state = initial;
                b->pos = 0U;
            } else {
                /* RM0433 §15.3.15 / §15.5.6: non-circular normal completion clears EN by HW. */
                st->CR &= ~DMA_SxCR_EN_Msk;
                ctl->en_clear_pending = false;
                ctl->en_clear_polls_left = 0U;
                b->en_active = false;
            }
        }
    }
    return moved > 0U;
}
