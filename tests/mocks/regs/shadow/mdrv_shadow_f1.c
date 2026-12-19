#include "mdrv_shadow_f1.h"

#include <string.h>

#include "mdrv_reg_shim.h"

typedef struct {
    const uint8_t *m2m_src;
    uint8_t *m2m_dst;
    uint8_t *mem_buf;
    size_t mem_len;
    size_t pos;
    uint32_t programmed_ndt;
    uint32_t cndtr_state;
    uint32_t uart_idx;
    bool en_active;
    bool has_mem;
    bool has_m2m;
    bool has_uart;
} f1_dma_binding_t;

typedef struct {
    uint32_t sr_state[MDRV_SHADOW_F1_USART_COUNT];
    uint32_t brr_state[MDRV_SHADOW_F1_USART_COUNT];
    uint32_t rdr_byte[MDRV_SHADOW_F1_USART_COUNT];
    mdrv_shadow_uart_ctl_t uart_ctl[MDRV_SHADOW_F1_USART_COUNT];
    uint32_t dma_isr;
    mdrv_shadow_dma_ctl_t dma_ctl[MDRV_SHADOW_F1_DMA_CH_MAX];
    f1_dma_binding_t dma_bind[MDRV_SHADOW_F1_DMA_CH_MAX];
    uint32_t cgif_while_active[MDRV_SHADOW_F1_DMA_CH_MAX];
    uint32_t prev_apb1rstr;
    uint32_t prev_apb2rstr;
} f1_shadow_meta_t;

mdrv_shadow_f1_bank_t g_mdrv_shadow_f1;
static f1_shadow_meta_t g_f1_meta;

static void reset_uart_hw(uint32_t idx) {
    (void)memset(&g_mdrv_shadow_f1.usart[idx], 0, sizeof(g_mdrv_shadow_f1.usart[idx]));
    g_f1_meta.sr_state[idx] = USART_SR_TXE_Msk | USART_SR_TC_Msk; /* RM0008 §27.6.1 reset 0x00C0 */
    g_f1_meta.brr_state[idx] = 0U;
    g_f1_meta.rdr_byte[idx] = 0U;
    g_mdrv_shadow_f1.usart[idx].SR = g_f1_meta.sr_state[idx];
    g_f1_meta.uart_ctl[idx].sr_read_armed = false;
    g_f1_meta.uart_ctl[idx].tc_cleared = false;
    g_f1_meta.uart_ctl[idx].tx_polls_left = 0U;
}

static bool match_reg_addr(uintptr_t addr, const volatile uint32_t *reg) {
    return addr == (uintptr_t)reg;
}

static bool find_uart_idx(uintptr_t addr, uint32_t *out_idx) {
    for (uint32_t i = 0U; i < MDRV_SHADOW_F1_USART_COUNT; i++) {
        uintptr_t base = (uintptr_t)&g_mdrv_shadow_f1.usart[i];
        if ((addr >= base) && (addr < (base + sizeof(USART_TypeDef)))) {
            *out_idx = i;
            return true;
        }
    }
    return false;
}

static bool find_dma_ch_idx(uintptr_t addr, uint32_t *out_idx) {
    for (uint32_t i = 0U; i < MDRV_SHADOW_F1_DMA_CH_MAX; i++) {
        uintptr_t base = (uintptr_t)&g_mdrv_shadow_f1.dma1_ch[i].regs;
        if ((addr >= base) && (addr < (base + sizeof(DMA_Channel_TypeDef)))) {
            *out_idx = i;
            return true;
        }
    }
    return false;
}

static void refresh_uart_sr(uint32_t idx) {
    mdrv_shadow_uart_ctl_t *ctl = &g_f1_meta.uart_ctl[idx];
    mdrv_shadow_rx_item_t front;
    if (ctl->tx_polls_left > 0U) {
        g_f1_meta.sr_state[idx] &= ~(USART_SR_TXE_Msk | USART_SR_TC_Msk);
    } else {
        g_f1_meta.sr_state[idx] |= USART_SR_TXE_Msk;
        if (ctl->tc_cleared) {
            g_f1_meta.sr_state[idx] &= ~USART_SR_TC_Msk;
        } else {
            g_f1_meta.sr_state[idx] |= USART_SR_TC_Msk;
        }
    }
    if (mdrv_shadow_uart_rx_peek(ctl, &front)) {
        g_f1_meta.sr_state[idx] |= USART_SR_RXNE_Msk | (uint32_t)(front.err_flags & 0x07U);
    } else {
        g_f1_meta.sr_state[idx] &= ~USART_SR_RXNE_Msk;
    }
    g_mdrv_shadow_f1.usart[idx].SR = g_f1_meta.sr_state[idx];
}

static uint32_t handle_uart_read(uint32_t idx, uintptr_t addr, uint32_t raw_val) {
    USART_TypeDef *u = &g_mdrv_shadow_f1.usart[idx];
    mdrv_shadow_uart_ctl_t *ctl = &g_f1_meta.uart_ctl[idx];

    if (!mdrv_shadow_f1_uart_clock_enabled(idx)) {
        ctl->unclocked_access_count++;
    }
    if (match_reg_addr(addr, &u->SR)) {
        if (ctl->tx_polls_left > 0U) {
            ctl->tx_polls_left--;
        }
        refresh_uart_sr(idx);
        ctl->sr_read_armed = true;
        return g_f1_meta.sr_state[idx];
    }
    if (match_reg_addr(addr, &u->DR)) {
        mdrv_shadow_rx_item_t item;
        if (mdrv_shadow_uart_rx_pop(ctl, &item)) {
            g_f1_meta.rdr_byte[idx] = item.data;
        }
        if (ctl->sr_read_armed) {
            g_f1_meta.sr_state[idx] &= ~(USART_SR_PE_Msk | USART_SR_FE_Msk | USART_SR_NE_Msk |
                                         USART_SR_ORE_Msk | USART_SR_IDLE_Msk);
            ctl->sr_read_armed = false;
        }
        refresh_uart_sr(idx);
        u->DR = g_f1_meta.rdr_byte[idx];
        return g_f1_meta.rdr_byte[idx];
    }
    return raw_val;
}

static void handle_uart_write(uint32_t idx, uintptr_t addr, uint32_t new_val) {
    USART_TypeDef *u = &g_mdrv_shadow_f1.usart[idx];
    mdrv_shadow_uart_ctl_t *ctl = &g_f1_meta.uart_ctl[idx];

    if (!mdrv_shadow_f1_uart_clock_enabled(idx)) {
        ctl->unclocked_access_count++;
    }
    if (match_reg_addr(addr, &u->SR)) {
        /* RM0008 §27.6.1: TC is rc_w0; other error/data flags are not cleared by writing SR. */
        if ((new_val & USART_SR_TC_Msk) == 0U) {
            ctl->tc_cleared = true;
            g_f1_meta.sr_state[idx] &= ~USART_SR_TC_Msk;
        }
        u->SR = g_f1_meta.sr_state[idx];
        return;
    }
    if (match_reg_addr(addr, &u->BRR)) {
        if ((u->CR1 & USART_CR1_UE_Msk) != 0U) {
            ctl->brr_write_while_enabled_count++;
            u->BRR = g_f1_meta.brr_state[idx];
        } else {
            g_f1_meta.brr_state[idx] = new_val & 0xFFFFU;
            u->BRR = g_f1_meta.brr_state[idx];
        }
        return;
    }
    if (match_reg_addr(addr, &u->DR)) {
        uint8_t byte = (uint8_t)(new_val & 0xFFU);
        if ((u->CR1 & (USART_CR1_UE_Msk | USART_CR1_TE_Msk)) == (USART_CR1_UE_Msk | USART_CR1_TE_Msk)) {
            (void)mdrv_shadow_uart_tx_push(ctl, byte);
            if (ctl->loopback) {
                (void)mdrv_shadow_uart_rx_push(ctl, byte, MDRV_SHADOW_ERR_NONE);
            }
            ctl->tc_cleared = false;
            ctl->tx_polls_left = ctl->tx_stall_polls;
        }
        refresh_uart_sr(idx);
    }
}

static void handle_dma_ifcr_write(uint32_t new_val) {
    for (uint32_t ch = 0U; ch < MDRV_SHADOW_F1_DMA_CH_MAX; ch++) {
        uint32_t shift = ch * 4U;
        uint32_t cgif = (DMA_IFCR_CGIF1_Msk << shift);
        uint32_t ch_events = (DMA_IFCR_CTCIF1_Msk | DMA_IFCR_CHTIF1_Msk | DMA_IFCR_CTEIF1_Msk)
                             << shift;
        if ((new_val & cgif) != 0U) {
            if ((g_mdrv_shadow_f1.dma1_ch[ch].regs.CCR & DMA_CCR_EN_Msk) != 0U) {
                g_f1_meta.cgif_while_active[ch]++; /* ES096 §2.4.1 tracking */
            }
            g_f1_meta.dma_isr &= ~(0xFUL << shift);
        } else {
            g_f1_meta.dma_isr &= ~(new_val & ch_events);
            if ((g_f1_meta.dma_isr & ch_events) == 0U) {
                g_f1_meta.dma_isr &= ~cgif;
            }
        }
    }
    g_mdrv_shadow_f1.dma1.ISR = g_f1_meta.dma_isr;
    g_mdrv_shadow_f1.dma1.IFCR = 0U;
}

static void handle_rcc_reset_edges(uint32_t new_val, bool is_apb2) {
    uint32_t prev = is_apb2 ? g_f1_meta.prev_apb2rstr : g_f1_meta.prev_apb1rstr;
    uint32_t rising = new_val & ~prev;
    if (is_apb2) {
        if ((rising & (1U << RCC_APB2RSTR_USART1RST_Pos)) != 0U) {
            reset_uart_hw(0U);
        }
        g_f1_meta.prev_apb2rstr = new_val;
    } else {
        if ((rising & (1U << RCC_APB1RSTR_USART2RST_Pos)) != 0U) {
            reset_uart_hw(1U);
        }
        if ((rising & (1U << RCC_APB1RSTR_USART3RST_Pos)) != 0U) {
            reset_uart_hw(2U);
        }
        g_f1_meta.prev_apb1rstr = new_val;
    }
}

static uint32_t f1_read_hook(const volatile uint32_t *addr, uint32_t raw_val, void *ctx) {
    uintptr_t a = (uintptr_t)addr;
    uint32_t idx = 0U;
    (void)ctx;

    if (match_reg_addr(a, &g_mdrv_shadow_f1.dma1.IFCR)) {
        return 0U;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_f1.dma1.ISR)) {
        if (!mdrv_shadow_f1_dma1_clock_enabled()) {
            g_f1_meta.dma_ctl[0].unclocked_access_count++;
        }
        return g_f1_meta.dma_isr;
    }
    if (find_dma_ch_idx(a, &idx)) {
        if (!mdrv_shadow_f1_dma1_clock_enabled()) {
            g_f1_meta.dma_ctl[idx].unclocked_access_count++;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_f1.dma1_ch[idx].regs.CCR)) {
            mdrv_shadow_dma_ctl_t *ctl = &g_f1_meta.dma_ctl[idx];
            if (ctl->en_clear_pending) {
                if (ctl->en_clear_polls_left > 0U) {
                    ctl->en_clear_polls_left--;
                    return raw_val | DMA_CCR_EN_Msk;
                }
                ctl->en_clear_pending = false;
                g_mdrv_shadow_f1.dma1_ch[idx].regs.CCR = raw_val & ~DMA_CCR_EN_Msk;
                g_f1_meta.dma_bind[idx].en_active = false;
                return g_mdrv_shadow_f1.dma1_ch[idx].regs.CCR;
            }
        }
        return raw_val;
    }
    if (find_uart_idx(a, &idx)) {
        return handle_uart_read(idx, a, raw_val);
    }
    return raw_val;
}

static void f1_write_hook(volatile uint32_t *addr, uint32_t new_val, void *ctx) {
    uintptr_t a = (uintptr_t)addr;
    uint32_t idx = 0U;
    (void)ctx;

    if (match_reg_addr(a, &g_mdrv_shadow_f1.rcc.APB2RSTR)) {
        handle_rcc_reset_edges(new_val, true);
        return;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_f1.rcc.APB1RSTR)) {
        handle_rcc_reset_edges(new_val, false);
        return;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_f1.dma1.IFCR)) {
        handle_dma_ifcr_write(new_val);
        return;
    }
    if (find_dma_ch_idx(a, &idx)) {
        if (!mdrv_shadow_f1_dma1_clock_enabled()) {
            g_f1_meta.dma_ctl[idx].unclocked_access_count++;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_f1.dma1_ch[idx].regs.CNDTR)) {
            mdrv_shadow_dma_ctl_t *ctl = &g_f1_meta.dma_ctl[idx];
            f1_dma_binding_t *b = &g_f1_meta.dma_bind[idx];
            DMA_Channel_TypeDef *ch = &g_mdrv_shadow_f1.dma1_ch[idx].regs;
            if (b->en_active || ctl->en_clear_pending) {
                /* RM0008 §13.4.4: DMA_CNDTRx is read-only while EN=1. */
                ch->CNDTR = b->cndtr_state;
            } else {
                uint32_t masked = new_val & 0xFFFFU;
                ch->CNDTR = masked;
                b->cndtr_state = masked;
                b->programmed_ndt = masked;
                b->pos = 0U;
            }
            return;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_f1.dma1_ch[idx].regs.CCR)) {
            mdrv_shadow_dma_ctl_t *ctl = &g_f1_meta.dma_ctl[idx];
            f1_dma_binding_t *b = &g_f1_meta.dma_bind[idx];
            DMA_Channel_TypeDef *ch = &g_mdrv_shadow_f1.dma1_ch[idx].regs;
            if ((new_val & DMA_CCR_EN_Msk) != 0U) {
                if (!b->en_active && (b->programmed_ndt == 0U)) {
                    uint32_t ndt = ch->CNDTR & 0xFFFFU;
                    b->programmed_ndt = ndt;
                    b->cndtr_state = ndt;
                    b->pos = 0U;
                }
                ctl->en_clear_pending = false;
                ctl->en_clear_polls_left = 0U;
                b->en_active = true;
            } else if (ctl->en_clear_pending) {
                /* Disable already pending: keep EN=1 and do not restart countdown. */
                ch->CCR = new_val | DMA_CCR_EN_Msk;
            } else if (b->en_active && (ctl->en_clear_delay_polls > 0U)) {
                /* Only an active -> disabled transition starts delayed EN clear. */
                ctl->en_clear_pending = true;
                ctl->en_clear_polls_left = ctl->en_clear_delay_polls;
                ch->CCR = new_val | DMA_CCR_EN_Msk;
                b->en_active = true;
            } else {
                ctl->en_clear_pending = false;
                ctl->en_clear_polls_left = 0U;
                b->en_active = false;
            }
        }
        return;
    }
    if (find_uart_idx(a, &idx)) {
        handle_uart_write(idx, a, new_val);
    }
}

void mdrv_shadow_f1_reset(void) {
    (void)memset(&g_mdrv_shadow_f1, 0, sizeof(g_mdrv_shadow_f1));
    (void)memset(&g_f1_meta, 0, sizeof(g_f1_meta));
    for (uint32_t i = 0U; i < MDRV_SHADOW_F1_USART_COUNT; i++) {
        reset_uart_hw(i);
    }
}

void mdrv_shadow_f1_attach(void) {
    mdrv_reg_shim_set_bounds(&g_mdrv_shadow_f1, sizeof(g_mdrv_shadow_f1));
    mdrv_reg_shim_set_hooks(f1_read_hook, f1_write_hook, NULL);
}

bool mdrv_shadow_f1_uart_clock_enabled(uint32_t uart_idx) {
    if (uart_idx == 0U) {
        return (g_mdrv_shadow_f1.rcc.APB2ENR & (1U << RCC_APB2ENR_USART1EN_Pos)) != 0U;
    }
    if (uart_idx == 1U) {
        return (g_mdrv_shadow_f1.rcc.APB1ENR & (1U << RCC_APB1ENR_USART2EN_Pos)) != 0U;
    }
    if (uart_idx == 2U) {
        return (g_mdrv_shadow_f1.rcc.APB1ENR & (1U << RCC_APB1ENR_USART3EN_Pos)) != 0U;
    }
    return false;
}

bool mdrv_shadow_f1_dma1_clock_enabled(void) {
    return (g_mdrv_shadow_f1.rcc.AHBENR & (1U << RCC_AHBENR_DMA1EN_Pos)) != 0U;
}

bool mdrv_shadow_f1_uart_inject_rx(uint32_t uart_idx, uint8_t byte, uint8_t err_flags) {
    if (uart_idx >= MDRV_SHADOW_F1_USART_COUNT) {
        return false;
    }
    bool ok = mdrv_shadow_uart_rx_push(&g_f1_meta.uart_ctl[uart_idx], byte, err_flags);
    refresh_uart_sr(uart_idx);
    return ok;
}

bool mdrv_shadow_f1_uart_inject_ore(uint32_t uart_idx) {
    if (uart_idx >= MDRV_SHADOW_F1_USART_COUNT) {
        return false;
    }
    g_f1_meta.sr_state[uart_idx] |= USART_SR_ORE_Msk;
    g_mdrv_shadow_f1.usart[uart_idx].SR = g_f1_meta.sr_state[uart_idx];
    return true;
}

bool mdrv_shadow_f1_uart_inject_idle(uint32_t uart_idx) {
    if (uart_idx >= MDRV_SHADOW_F1_USART_COUNT) {
        return false;
    }
    g_f1_meta.sr_state[uart_idx] |= USART_SR_IDLE_Msk;
    g_mdrv_shadow_f1.usart[uart_idx].SR = g_f1_meta.sr_state[uart_idx];
    return true;
}

void mdrv_shadow_f1_uart_set_loopback(uint32_t uart_idx, bool enable) {
    if (uart_idx < MDRV_SHADOW_F1_USART_COUNT) {
        g_f1_meta.uart_ctl[uart_idx].loopback = enable;
    }
}

void mdrv_shadow_f1_uart_set_tx_stall(uint32_t uart_idx, uint32_t polls) {
    if (uart_idx < MDRV_SHADOW_F1_USART_COUNT) {
        g_f1_meta.uart_ctl[uart_idx].tx_stall_polls = polls;
    }
}

const mdrv_shadow_uart_ctl_t *mdrv_shadow_f1_uart_ctl(uint32_t uart_idx) {
    return (uart_idx < MDRV_SHADOW_F1_USART_COUNT) ? &g_f1_meta.uart_ctl[uart_idx] : NULL;
}

const mdrv_shadow_dma_ctl_t *mdrv_shadow_f1_dma_ctl(uint32_t ch_idx) {
    return (ch_idx < MDRV_SHADOW_F1_DMA_CH_MAX) ? &g_f1_meta.dma_ctl[ch_idx] : NULL;
}

uint32_t mdrv_shadow_f1_cgif_while_active_count(uint32_t ch_idx) {
    return (ch_idx < MDRV_SHADOW_F1_DMA_CH_MAX) ? g_f1_meta.cgif_while_active[ch_idx] : 0U;
}

void mdrv_shadow_f1_dma_set_en_clear_delay(uint32_t ch_idx, uint32_t polls) {
    if (ch_idx < MDRV_SHADOW_F1_DMA_CH_MAX) {
        g_f1_meta.dma_ctl[ch_idx].en_clear_delay_polls = polls;
    }
}

bool mdrv_shadow_f1_dma_inject_error(uint32_t ch_idx) {
    if (ch_idx >= MDRV_SHADOW_F1_DMA_CH_MAX) {
        return false;
    }
    uint32_t shift = ch_idx * 4U;
    g_f1_meta.dma_isr |= (DMA_ISR_GIF1_Msk | DMA_ISR_TEIF1_Msk) << shift;
    g_mdrv_shadow_f1.dma1.ISR = g_f1_meta.dma_isr;
    return true;
}

bool mdrv_shadow_f1_dma_bind_mem(uint32_t ch_idx, uint8_t *buf, size_t len) {
    if ((ch_idx >= MDRV_SHADOW_F1_DMA_CH_MAX) || (buf == NULL)) {
        return false;
    }
    g_f1_meta.dma_bind[ch_idx].mem_buf = buf;
    g_f1_meta.dma_bind[ch_idx].mem_len = len;
    g_f1_meta.dma_bind[ch_idx].pos = 0U;
    g_f1_meta.dma_bind[ch_idx].has_mem = true;
    g_f1_meta.dma_bind[ch_idx].has_m2m = false;
    return true;
}

bool mdrv_shadow_f1_dma_bind_mem2mem(uint32_t ch_idx, const uint8_t *src, uint8_t *dst,
                                     size_t len) {
    if ((ch_idx >= MDRV_SHADOW_F1_DMA_CH_MAX) || (src == NULL) || (dst == NULL)) {
        return false;
    }
    g_f1_meta.dma_bind[ch_idx].m2m_src = src;
    g_f1_meta.dma_bind[ch_idx].m2m_dst = dst;
    g_f1_meta.dma_bind[ch_idx].mem_len = len;
    g_f1_meta.dma_bind[ch_idx].pos = 0U;
    g_f1_meta.dma_bind[ch_idx].has_m2m = true;
    g_f1_meta.dma_bind[ch_idx].has_mem = false;
    g_f1_meta.dma_bind[ch_idx].has_uart = false;
    return true;
}

bool mdrv_shadow_f1_dma_bind_uart(uint32_t ch_idx, uint32_t uart_idx) {
    if ((ch_idx >= MDRV_SHADOW_F1_DMA_CH_MAX) || (uart_idx >= MDRV_SHADOW_F1_USART_COUNT)) {
        return false;
    }
    g_f1_meta.dma_bind[ch_idx].uart_idx = uart_idx;
    g_f1_meta.dma_bind[ch_idx].has_uart = true;
    return true;
}

static bool dma_step_one_byte(DMA_Channel_TypeDef *ch, f1_dma_binding_t *b) {
    uint32_t ccr = ch->CCR;
    if (((ccr & DMA_CCR_MEM2MEM_Msk) != 0U) && b->has_m2m && (b->pos < b->mem_len)) {
        b->m2m_dst[b->pos] = b->m2m_src[b->pos];
        b->pos++;
        return true;
    }
    if (b->has_mem && b->has_uart && (b->pos < b->mem_len)) {
        mdrv_shadow_uart_ctl_t *uctl = &g_f1_meta.uart_ctl[b->uart_idx];
        if ((ccr & DMA_CCR_DIR_Msk) != 0U) {
            uint8_t byte = b->mem_buf[b->pos];
            (void)mdrv_shadow_uart_tx_push(uctl, byte);
            if (uctl->loopback) {
                (void)mdrv_shadow_uart_rx_push(uctl, byte, MDRV_SHADOW_ERR_NONE);
            }
            refresh_uart_sr(b->uart_idx);
            b->pos++;
            return true;
        }
        mdrv_shadow_rx_item_t item;
        if (!mdrv_shadow_uart_rx_pop(uctl, &item)) {
            return false;
        }
        b->mem_buf[b->pos] = item.data;
        refresh_uart_sr(b->uart_idx);
        b->pos++;
        return true;
    }
    return false;
}

bool mdrv_shadow_f1_dma_step(uint32_t ch_idx, size_t max_bytes) {
    if (ch_idx >= MDRV_SHADOW_F1_DMA_CH_MAX) {
        return false;
    }
    DMA_Channel_TypeDef *ch = &g_mdrv_shadow_f1.dma1_ch[ch_idx].regs;
    f1_dma_binding_t *b = &g_f1_meta.dma_bind[ch_idx];
    if (((ch->CCR & DMA_CCR_EN_Msk) == 0U) || (ch->CNDTR == 0U) || (max_bytes == 0U)) {
        return false;
    }
    if (b->programmed_ndt == 0U) {
        b->programmed_ndt = ch->CNDTR & 0xFFFFU;
        b->cndtr_state = b->programmed_ndt;
    }
    /* RM0008 §13.3.3 / §13.4.4: use programmed CNDTR for HT and circular reload;
     * binding mem_len only bounds host RAM accesses. */
    uint32_t initial = b->programmed_ndt;
    uint32_t half_point = initial / 2U;
    uint32_t shift = ch_idx * 4U;
    size_t moved = 0U;

    while ((moved < max_bytes) && (ch->CNDTR > 0U)) {
        if (!dma_step_one_byte(ch, b)) {
            break;
        }
        ch->CNDTR--;
        b->cndtr_state = ch->CNDTR;
        moved++;
        if ((half_point > 0U) && (ch->CNDTR == half_point)) {
            g_f1_meta.dma_isr |= (DMA_ISR_GIF1_Msk | DMA_ISR_HTIF1_Msk) << shift;
        }
        if (ch->CNDTR == 0U) {
            g_f1_meta.dma_isr |= (DMA_ISR_GIF1_Msk | DMA_ISR_TCIF1_Msk) << shift;
            if ((ch->CCR & DMA_CCR_CIRC_Msk) != 0U) {
                ch->CNDTR = initial;
                b->cndtr_state = initial;
                b->pos = 0U;
            }
            /* RM0008 §13.4.3: on F1, CCR.EN is software-cleared and stays 1 at TC. */
        }
    }
    g_mdrv_shadow_f1.dma1.ISR = g_f1_meta.dma_isr;
    return moved > 0U;
}
