#include "mdrv_shadow_f4.h"

#include <string.h>

#include "mdrv_reg_shim.h"

#define F4_STREAM_FEIF  (1U << 0)
#define F4_STREAM_DMEIF (1U << 2)
#define F4_STREAM_TEIF  (1U << 3)
#define F4_STREAM_HTIF  (1U << 4)
#define F4_STREAM_TCIF  (1U << 5)
#define F4_STREAM_ALL   (F4_STREAM_FEIF | F4_STREAM_DMEIF | F4_STREAM_TEIF | F4_STREAM_HTIF | F4_STREAM_TCIF)

static const uint8_t k_stream_shift[4] = {0U, 6U, 16U, 22U};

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
} f4_dma_binding_t;

typedef struct {
    uint32_t sr_state[MDRV_SHADOW_F4_USART_COUNT];
    uint32_t brr_state[MDRV_SHADOW_F4_USART_COUNT];
    uint32_t rdr_byte[MDRV_SHADOW_F4_USART_COUNT];
    mdrv_shadow_uart_ctl_t uart_ctl[MDRV_SHADOW_F4_USART_COUNT];
    uint32_t dma_lisr[MDRV_SHADOW_F4_DMA_CTRL_COUNT];
    uint32_t dma_hisr[MDRV_SHADOW_F4_DMA_CTRL_COUNT];
    mdrv_shadow_dma_ctl_t dma_ctl[MDRV_SHADOW_F4_DMA_CTRL_COUNT][MDRV_SHADOW_F4_DMA_STREAM_MAX];
    f4_dma_binding_t dma_bind[MDRV_SHADOW_F4_DMA_CTRL_COUNT][MDRV_SHADOW_F4_DMA_STREAM_MAX];
    uint32_t prev_ahb1rstr;
    uint32_t prev_apb1rstr;
    uint32_t prev_apb2rstr;
} f4_shadow_meta_t;

mdrv_shadow_f4_bank_t g_mdrv_shadow_f4;
static f4_shadow_meta_t g_f4_meta;

static bool match_reg_addr(uintptr_t addr, const volatile uint32_t *reg) {
    return addr == (uintptr_t)reg;
}

static void reset_uart_hw(uint32_t idx) {
    (void)memset(&g_mdrv_shadow_f4.usart[idx], 0, sizeof(g_mdrv_shadow_f4.usart[idx]));
    g_f4_meta.sr_state[idx] = USART_SR_TXE_Msk | USART_SR_TC_Msk; /* RM0383 §19.6.1 reset 0x00C0 */
    g_f4_meta.brr_state[idx] = 0U;
    g_f4_meta.rdr_byte[idx] = 0U;
    g_mdrv_shadow_f4.usart[idx].SR = g_f4_meta.sr_state[idx];
    g_f4_meta.uart_ctl[idx].sr_read_armed = false;
    g_f4_meta.uart_ctl[idx].tc_cleared = false;
    g_f4_meta.uart_ctl[idx].tx_polls_left = 0U;
}

static void reset_dma_hw(uint32_t ctrl) {
    (void)memset(&g_mdrv_shadow_f4.dma_block[ctrl].ctrl, 0, sizeof(g_mdrv_shadow_f4.dma_block[ctrl].ctrl));
    g_f4_meta.dma_lisr[ctrl] = 0U;
    g_f4_meta.dma_hisr[ctrl] = 0U;
    for (uint32_t s = 0U; s < MDRV_SHADOW_F4_DMA_STREAM_MAX; s++) {
        (void)memset(&g_mdrv_shadow_f4.dma_block[ctrl].stream[s], 0,
                     sizeof(g_mdrv_shadow_f4.dma_block[ctrl].stream[s]));
        g_mdrv_shadow_f4.dma_block[ctrl].stream[s].FCR = 0x00000021U; /* RM0383 §9.5.10 reset value */
        g_f4_meta.dma_ctl[ctrl][s].en_clear_pending = false;
        g_f4_meta.dma_ctl[ctrl][s].en_clear_polls_left = 0U;
        g_f4_meta.dma_bind[ctrl][s].programmed_ndt = 0U;
        g_f4_meta.dma_bind[ctrl][s].ndtr_state = 0U;
        g_f4_meta.dma_bind[ctrl][s].pos = 0U;
        g_f4_meta.dma_bind[ctrl][s].en_active = false;
    }
}

static void set_dma_flag(uint32_t ctrl, uint32_t stream, uint32_t flag_bits) {
    uint32_t shift = k_stream_shift[stream & 3U];
    uint32_t masked = (flag_bits & F4_STREAM_ALL) << shift;
    if (stream < 4U) {
        g_f4_meta.dma_lisr[ctrl] |= masked;
        g_mdrv_shadow_f4.dma_block[ctrl].ctrl.LISR = g_f4_meta.dma_lisr[ctrl];
    } else {
        g_f4_meta.dma_hisr[ctrl] |= masked;
        g_mdrv_shadow_f4.dma_block[ctrl].ctrl.HISR = g_f4_meta.dma_hisr[ctrl];
    }
}

static bool find_uart_idx(uintptr_t addr, uint32_t *out_idx) {
    for (uint32_t i = 0U; i < MDRV_SHADOW_F4_USART_COUNT; i++) {
        uintptr_t base = (uintptr_t)&g_mdrv_shadow_f4.usart[i];
        if ((addr >= base) && (addr < (base + sizeof(USART_TypeDef)))) {
            *out_idx = i;
            return true;
        }
    }
    return false;
}

static bool find_dma_stream(uintptr_t addr, uint32_t *out_ctrl, uint32_t *out_stream) {
    for (uint32_t c = 0U; c < MDRV_SHADOW_F4_DMA_CTRL_COUNT; c++) {
        for (uint32_t s = 0U; s < MDRV_SHADOW_F4_DMA_STREAM_MAX; s++) {
            uintptr_t base = (uintptr_t)&g_mdrv_shadow_f4.dma_block[c].stream[s];
            if ((addr >= base) && (addr < (base + sizeof(DMA_Stream_TypeDef)))) {
                *out_ctrl = c;
                *out_stream = s;
                return true;
            }
        }
    }
    return false;
}

static void refresh_uart_sr(uint32_t idx) {
    mdrv_shadow_uart_ctl_t *ctl = &g_f4_meta.uart_ctl[idx];
    mdrv_shadow_rx_item_t front;
    if (ctl->tx_polls_left > 0U) {
        g_f4_meta.sr_state[idx] &= ~(USART_SR_TXE_Msk | USART_SR_TC_Msk);
    } else {
        g_f4_meta.sr_state[idx] |= USART_SR_TXE_Msk;
        if (ctl->tc_cleared) {
            g_f4_meta.sr_state[idx] &= ~USART_SR_TC_Msk;
        } else {
            g_f4_meta.sr_state[idx] |= USART_SR_TC_Msk;
        }
    }
    if (mdrv_shadow_uart_rx_peek(ctl, &front)) {
        g_f4_meta.sr_state[idx] |= USART_SR_RXNE_Msk | (uint32_t)(front.err_flags & 0x07U);
    } else {
        g_f4_meta.sr_state[idx] &= ~USART_SR_RXNE_Msk;
    }
    g_mdrv_shadow_f4.usart[idx].SR = g_f4_meta.sr_state[idx];
}

static uint32_t handle_uart_read(uint32_t idx, uintptr_t addr, uint32_t raw_val) {
    USART_TypeDef *u = &g_mdrv_shadow_f4.usart[idx];
    mdrv_shadow_uart_ctl_t *ctl = &g_f4_meta.uart_ctl[idx];
    if (!mdrv_shadow_f4_uart_clock_enabled(idx)) {
        ctl->unclocked_access_count++;
    }
    if (match_reg_addr(addr, &u->SR)) {
        if (ctl->tx_polls_left > 0U) {
            ctl->tx_polls_left--;
        }
        refresh_uart_sr(idx);
        ctl->sr_read_armed = true;
        return g_f4_meta.sr_state[idx];
    }
    if (match_reg_addr(addr, &u->DR)) {
        mdrv_shadow_rx_item_t item;
        if (mdrv_shadow_uart_rx_pop(ctl, &item)) {
            g_f4_meta.rdr_byte[idx] = item.data;
        }
        if (ctl->sr_read_armed) {
            g_f4_meta.sr_state[idx] &= ~(USART_SR_PE_Msk | USART_SR_FE_Msk | USART_SR_NE_Msk |
                                         USART_SR_ORE_Msk | USART_SR_IDLE_Msk);
            ctl->sr_read_armed = false;
        }
        refresh_uart_sr(idx);
        u->DR = g_f4_meta.rdr_byte[idx];
        return g_f4_meta.rdr_byte[idx];
    }
    return raw_val;
}

static void handle_uart_write(uint32_t idx, uintptr_t addr, uint32_t new_val) {
    USART_TypeDef *u = &g_mdrv_shadow_f4.usart[idx];
    mdrv_shadow_uart_ctl_t *ctl = &g_f4_meta.uart_ctl[idx];
    if (!mdrv_shadow_f4_uart_clock_enabled(idx)) {
        ctl->unclocked_access_count++;
    }
    if (match_reg_addr(addr, &u->SR)) {
        if ((new_val & USART_SR_TC_Msk) == 0U) {
            ctl->tc_cleared = true;
            g_f4_meta.sr_state[idx] &= ~USART_SR_TC_Msk;
        }
        u->SR = g_f4_meta.sr_state[idx];
        return;
    }
    if (match_reg_addr(addr, &u->BRR)) {
        if ((u->CR1 & USART_CR1_UE_Msk) != 0U) {
            ctl->brr_write_while_enabled_count++;
            u->BRR = g_f4_meta.brr_state[idx];
        } else {
            g_f4_meta.brr_state[idx] = new_val & 0xFFFFU;
            u->BRR = g_f4_meta.brr_state[idx];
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

static void handle_rcc_reset_edges(uint32_t new_val, uint32_t bus) {
    uint32_t rising = 0U;
    if (bus == 0U) {
        rising = new_val & ~g_f4_meta.prev_ahb1rstr;
        if ((rising & (1U << RCC_AHB1RSTR_DMA1RST_Pos)) != 0U) {
            reset_dma_hw(0U);
        }
        if ((rising & (1U << RCC_AHB1RSTR_DMA2RST_Pos)) != 0U) {
            reset_dma_hw(1U);
        }
        g_f4_meta.prev_ahb1rstr = new_val;
    } else if (bus == 1U) {
        rising = new_val & ~g_f4_meta.prev_apb1rstr;
        if ((rising & (1U << RCC_APB1RSTR_USART2RST_Pos)) != 0U) {
            reset_uart_hw(1U);
        }
        g_f4_meta.prev_apb1rstr = new_val;
    } else {
        rising = new_val & ~g_f4_meta.prev_apb2rstr;
        if ((rising & (1U << RCC_APB2RSTR_USART1RST_Pos)) != 0U) {
            reset_uart_hw(0U);
        }
        if ((rising & (1U << RCC_APB2RSTR_USART6RST_Pos)) != 0U) {
            reset_uart_hw(2U);
        }
        g_f4_meta.prev_apb2rstr = new_val;
    }
}

static uint32_t f4_read_hook(const volatile uint32_t *addr, uint32_t raw_val, void *ctx) {
    uintptr_t a = (uintptr_t)addr;
    uint32_t c = 0U;
    uint32_t s = 0U;
    (void)ctx;

    for (c = 0U; c < MDRV_SHADOW_F4_DMA_CTRL_COUNT; c++) {
        if (match_reg_addr(a, &g_mdrv_shadow_f4.dma_block[c].ctrl.LIFCR) ||
            match_reg_addr(a, &g_mdrv_shadow_f4.dma_block[c].ctrl.HIFCR)) {
            return 0U;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_f4.dma_block[c].ctrl.LISR)) {
            return g_f4_meta.dma_lisr[c];
        }
        if (match_reg_addr(a, &g_mdrv_shadow_f4.dma_block[c].ctrl.HISR)) {
            return g_f4_meta.dma_hisr[c];
        }
    }
    if (find_dma_stream(a, &c, &s)) {
        mdrv_shadow_dma_ctl_t *ctl = &g_f4_meta.dma_ctl[c][s];
        if (!mdrv_shadow_f4_dma_clock_enabled(c)) {
            ctl->unclocked_access_count++;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_f4.dma_block[c].stream[s].CR) && ctl->en_clear_pending) {
            if (ctl->en_clear_polls_left > 0U) {
                ctl->en_clear_polls_left--;
                return raw_val | DMA_SxCR_EN_Msk;
            }
            ctl->en_clear_pending = false;
            g_mdrv_shadow_f4.dma_block[c].stream[s].CR = raw_val & ~DMA_SxCR_EN_Msk;
            g_f4_meta.dma_bind[c][s].en_active = false;
            return g_mdrv_shadow_f4.dma_block[c].stream[s].CR;
        }
        return raw_val;
    }
    if (find_uart_idx(a, &s)) {
        return handle_uart_read(s, a, raw_val);
    }
    return raw_val;
}

static void handle_dma_stream_write(uint32_t c, uint32_t s, uintptr_t a, uint32_t new_val) {
    mdrv_shadow_dma_ctl_t *ctl = &g_f4_meta.dma_ctl[c][s];
    f4_dma_binding_t *b = &g_f4_meta.dma_bind[c][s];
    DMA_Stream_TypeDef *st = &g_mdrv_shadow_f4.dma_block[c].stream[s];
    if (!mdrv_shadow_f4_dma_clock_enabled(c)) {
        ctl->unclocked_access_count++;
    }
    if (match_reg_addr(a, &st->NDTR)) {
        if (b->en_active || ctl->en_clear_pending) {
            /* RM0383 §9.5.6: DMA_SxNDTR is read-only while EN=1. */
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
    if (!match_reg_addr(a, &st->CR)) {
        return;
    }
    uint32_t dir = (new_val & DMA_SxCR_DIR_Msk) >> DMA_SxCR_DIR_Pos;
    if ((c == 0U) && (dir == 2U) && ((new_val & DMA_SxCR_EN_Msk) != 0U)) {
        /* RM0383 §9.3.6: only DMA2 supports memory-to-memory transfers. */
        ctl->mem2mem_invalid_ctrl_count++;
        st->CR = new_val & ~DMA_SxCR_EN_Msk;
        ctl->en_clear_pending = false;
        ctl->en_clear_polls_left = 0U;
        b->en_active = false;
        set_dma_flag(c, s, F4_STREAM_TEIF);
        return;
    }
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

static void f4_write_hook(volatile uint32_t *addr, uint32_t new_val, void *ctx) {
    uintptr_t a = (uintptr_t)addr;
    uint32_t c = 0U;
    uint32_t s = 0U;
    (void)ctx;

    if (match_reg_addr(a, &g_mdrv_shadow_f4.rcc.AHB1RSTR)) {
        handle_rcc_reset_edges(new_val, 0U);
        return;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_f4.rcc.APB1RSTR)) {
        handle_rcc_reset_edges(new_val, 1U);
        return;
    }
    if (match_reg_addr(a, &g_mdrv_shadow_f4.rcc.APB2RSTR)) {
        handle_rcc_reset_edges(new_val, 2U);
        return;
    }
    for (c = 0U; c < MDRV_SHADOW_F4_DMA_CTRL_COUNT; c++) {
        if (match_reg_addr(a, &g_mdrv_shadow_f4.dma_block[c].ctrl.LIFCR)) {
            g_f4_meta.dma_lisr[c] &= ~new_val;
            g_mdrv_shadow_f4.dma_block[c].ctrl.LISR = g_f4_meta.dma_lisr[c];
            g_mdrv_shadow_f4.dma_block[c].ctrl.LIFCR = 0U;
            return;
        }
        if (match_reg_addr(a, &g_mdrv_shadow_f4.dma_block[c].ctrl.HIFCR)) {
            g_f4_meta.dma_hisr[c] &= ~new_val;
            g_mdrv_shadow_f4.dma_block[c].ctrl.HISR = g_f4_meta.dma_hisr[c];
            g_mdrv_shadow_f4.dma_block[c].ctrl.HIFCR = 0U;
            return;
        }
    }
    if (find_dma_stream(a, &c, &s)) {
        handle_dma_stream_write(c, s, a, new_val);
        return;
    }
    if (find_uart_idx(a, &s)) {
        handle_uart_write(s, a, new_val);
    }
}

void mdrv_shadow_f4_reset(void) {
    (void)memset(&g_mdrv_shadow_f4, 0, sizeof(g_mdrv_shadow_f4));
    (void)memset(&g_f4_meta, 0, sizeof(g_f4_meta));
    for (uint32_t i = 0U; i < MDRV_SHADOW_F4_USART_COUNT; i++) {
        reset_uart_hw(i);
    }
    for (uint32_t c = 0U; c < MDRV_SHADOW_F4_DMA_CTRL_COUNT; c++) {
        reset_dma_hw(c);
    }
}

void mdrv_shadow_f4_attach(void) {
    mdrv_reg_shim_set_bounds(&g_mdrv_shadow_f4, sizeof(g_mdrv_shadow_f4));
    mdrv_reg_shim_set_hooks(f4_read_hook, f4_write_hook, NULL);
}

bool mdrv_shadow_f4_uart_clock_enabled(uint32_t uart_idx) {
    if (uart_idx == 0U) {
        return (g_mdrv_shadow_f4.rcc.APB2ENR & (1U << RCC_APB2ENR_USART1EN_Pos)) != 0U;
    }
    if (uart_idx == 1U) {
        return (g_mdrv_shadow_f4.rcc.APB1ENR & (1U << RCC_APB1ENR_USART2EN_Pos)) != 0U;
    }
    if (uart_idx == 2U) {
        return (g_mdrv_shadow_f4.rcc.APB2ENR & (1U << RCC_APB2ENR_USART6EN_Pos)) != 0U;
    }
    return false;
}

bool mdrv_shadow_f4_dma_clock_enabled(uint32_t ctrl_idx) {
    if (ctrl_idx == 0U) {
        return (g_mdrv_shadow_f4.rcc.AHB1ENR & (1U << RCC_AHB1ENR_DMA1EN_Pos)) != 0U;
    }
    if (ctrl_idx == 1U) {
        return (g_mdrv_shadow_f4.rcc.AHB1ENR & (1U << RCC_AHB1ENR_DMA2EN_Pos)) != 0U;
    }
    return false;
}

bool mdrv_shadow_f4_uart_inject_rx(uint32_t uart_idx, uint8_t byte, uint8_t err_flags) {
    if (uart_idx >= MDRV_SHADOW_F4_USART_COUNT) {
        return false;
    }
    bool ok = mdrv_shadow_uart_rx_push(&g_f4_meta.uart_ctl[uart_idx], byte, err_flags);
    refresh_uart_sr(uart_idx);
    return ok;
}

bool mdrv_shadow_f4_uart_inject_ore(uint32_t uart_idx) {
    if (uart_idx >= MDRV_SHADOW_F4_USART_COUNT) {
        return false;
    }
    g_f4_meta.sr_state[uart_idx] |= USART_SR_ORE_Msk;
    g_mdrv_shadow_f4.usart[uart_idx].SR = g_f4_meta.sr_state[uart_idx];
    return true;
}

bool mdrv_shadow_f4_uart_inject_idle(uint32_t uart_idx) {
    if (uart_idx >= MDRV_SHADOW_F4_USART_COUNT) {
        return false;
    }
    g_f4_meta.sr_state[uart_idx] |= USART_SR_IDLE_Msk;
    g_mdrv_shadow_f4.usart[uart_idx].SR = g_f4_meta.sr_state[uart_idx];
    return true;
}

void mdrv_shadow_f4_uart_set_loopback(uint32_t uart_idx, bool enable) {
    if (uart_idx < MDRV_SHADOW_F4_USART_COUNT) {
        g_f4_meta.uart_ctl[uart_idx].loopback = enable;
    }
}

void mdrv_shadow_f4_uart_set_tx_stall(uint32_t uart_idx, uint32_t polls) {
    if (uart_idx < MDRV_SHADOW_F4_USART_COUNT) {
        g_f4_meta.uart_ctl[uart_idx].tx_stall_polls = polls;
    }
}

const mdrv_shadow_uart_ctl_t *mdrv_shadow_f4_uart_ctl(uint32_t uart_idx) {
    return (uart_idx < MDRV_SHADOW_F4_USART_COUNT) ? &g_f4_meta.uart_ctl[uart_idx] : NULL;
}

const mdrv_shadow_dma_ctl_t *mdrv_shadow_f4_dma_ctl(uint32_t ctrl_idx, uint32_t stream_idx) {
    if ((ctrl_idx >= MDRV_SHADOW_F4_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_F4_DMA_STREAM_MAX)) {
        return NULL;
    }
    return &g_f4_meta.dma_ctl[ctrl_idx][stream_idx];
}

void mdrv_shadow_f4_dma_set_en_clear_delay(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t polls) {
    if ((ctrl_idx < MDRV_SHADOW_F4_DMA_CTRL_COUNT) &&
        (stream_idx < MDRV_SHADOW_F4_DMA_STREAM_MAX)) {
        g_f4_meta.dma_ctl[ctrl_idx][stream_idx].en_clear_delay_polls = polls;
    }
}

bool mdrv_shadow_f4_dma_inject_error(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t flag_mask) {
    if ((ctrl_idx >= MDRV_SHADOW_F4_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_F4_DMA_STREAM_MAX)) {
        return false;
    }
    set_dma_flag(ctrl_idx, stream_idx, flag_mask);
    return true;
}

bool mdrv_shadow_f4_dma_bind_mem(uint32_t ctrl_idx, uint32_t stream_idx, uint8_t *buf, size_t len) {
    if ((ctrl_idx >= MDRV_SHADOW_F4_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_F4_DMA_STREAM_MAX) || (buf == NULL)) {
        return false;
    }
    f4_dma_binding_t *b = &g_f4_meta.dma_bind[ctrl_idx][stream_idx];
    b->mem_buf = buf;
    b->mem_len = len;
    b->pos = 0U;
    b->has_mem = true;
    b->has_m2m = false;
    return true;
}

bool mdrv_shadow_f4_dma_bind_mem2mem(uint32_t ctrl_idx, uint32_t stream_idx, const uint8_t *src,
                                     uint8_t *dst, size_t len) {
    if ((ctrl_idx >= MDRV_SHADOW_F4_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_F4_DMA_STREAM_MAX) || (src == NULL) || (dst == NULL)) {
        return false;
    }
    f4_dma_binding_t *b = &g_f4_meta.dma_bind[ctrl_idx][stream_idx];
    b->m2m_src = src;
    b->m2m_dst = dst;
    b->mem_len = len;
    b->pos = 0U;
    b->has_m2m = true;
    b->has_mem = false;
    b->has_uart = false;
    return true;
}

bool mdrv_shadow_f4_dma_bind_uart(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t uart_idx) {
    if ((ctrl_idx >= MDRV_SHADOW_F4_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_F4_DMA_STREAM_MAX) ||
        (uart_idx >= MDRV_SHADOW_F4_USART_COUNT)) {
        return false;
    }
    g_f4_meta.dma_bind[ctrl_idx][stream_idx].uart_idx = uart_idx;
    g_f4_meta.dma_bind[ctrl_idx][stream_idx].has_uart = true;
    return true;
}

static bool dma_step_one_byte(uint32_t ctrl_idx, DMA_Stream_TypeDef *st, f4_dma_binding_t *b) {
    uint32_t dir = (st->CR & DMA_SxCR_DIR_Msk) >> DMA_SxCR_DIR_Pos;
    if ((dir == 2U) && (ctrl_idx == 1U) && b->has_m2m && (b->pos < b->mem_len)) {
        b->m2m_dst[b->pos] = b->m2m_src[b->pos];
        b->pos++;
        return true;
    }
    if (b->has_mem && b->has_uart && (b->pos < b->mem_len)) {
        mdrv_shadow_uart_ctl_t *uctl = &g_f4_meta.uart_ctl[b->uart_idx];
        if (dir == 1U) {
            uint8_t byte = b->mem_buf[b->pos];
            (void)mdrv_shadow_uart_tx_push(uctl, byte);
            if (uctl->loopback) {
                (void)mdrv_shadow_uart_rx_push(uctl, byte, MDRV_SHADOW_ERR_NONE);
            }
            refresh_uart_sr(b->uart_idx);
            b->pos++;
            return true;
        }
        if (dir == 0U) {
            mdrv_shadow_rx_item_t item;
            if (!mdrv_shadow_uart_rx_pop(uctl, &item)) {
                return false;
            }
            b->mem_buf[b->pos] = item.data;
            refresh_uart_sr(b->uart_idx);
            b->pos++;
            return true;
        }
    }
    return false;
}

bool mdrv_shadow_f4_dma_step(uint32_t ctrl_idx, uint32_t stream_idx, size_t max_bytes) {
    if ((ctrl_idx >= MDRV_SHADOW_F4_DMA_CTRL_COUNT) ||
        (stream_idx >= MDRV_SHADOW_F4_DMA_STREAM_MAX)) {
        return false;
    }
    DMA_Stream_TypeDef *st = &g_mdrv_shadow_f4.dma_block[ctrl_idx].stream[stream_idx];
    mdrv_shadow_dma_ctl_t *ctl = &g_f4_meta.dma_ctl[ctrl_idx][stream_idx];
    f4_dma_binding_t *b = &g_f4_meta.dma_bind[ctrl_idx][stream_idx];
    if (((st->CR & DMA_SxCR_EN_Msk) == 0U) || (st->NDTR == 0U) || (max_bytes == 0U)) {
        return false;
    }
    if (b->programmed_ndt == 0U) {
        b->programmed_ndt = st->NDTR & 0xFFFFU;
        b->ndtr_state = b->programmed_ndt;
    }
    /* RM0383 §9.3.9 / §9.5.6: use programmed NDTR for HT and circular reload;
     * binding mem_len only bounds host RAM accesses. */
    uint32_t initial = b->programmed_ndt;
    uint32_t half_point = initial / 2U;
    size_t moved = 0U;

    while ((moved < max_bytes) && (st->NDTR > 0U)) {
        if (!dma_step_one_byte(ctrl_idx, st, b)) {
            break;
        }
        st->NDTR--;
        b->ndtr_state = st->NDTR;
        moved++;
        if ((half_point > 0U) && (st->NDTR == half_point)) {
            set_dma_flag(ctrl_idx, stream_idx, F4_STREAM_HTIF);
        }
        if (st->NDTR == 0U) {
            set_dma_flag(ctrl_idx, stream_idx, F4_STREAM_TCIF);
            if ((st->CR & DMA_SxCR_CIRC_Msk) != 0U) {
                st->NDTR = initial;
                b->ndtr_state = initial;
                b->pos = 0U;
            } else {
                /* RM0383 §9.3.14: non-circular normal completion clears EN by hardware. */
                st->CR &= ~DMA_SxCR_EN_Msk;
                ctl->en_clear_pending = false;
                ctl->en_clear_polls_left = 0U;
                b->en_active = false;
            }
        }
    }
    return moved > 0U;
}
