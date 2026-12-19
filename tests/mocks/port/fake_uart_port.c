#include "fake_uart_port.h"

#include <string.h>

#include "mdrv_host_hooks.h"
#include "mdrv_test.h"

#define FAKE_UART_MAGIC      0x46554152U /* "FUAR" */
#define FAKE_UART_WORD_MAGIC 0U
#define FAKE_UART_WORD_ID    1U
#define FAKE_UART_WORD_FLAGS 2U

#define FAKE_UART_ERR_MASK                                                                     \
    (MDRV_UART_PSTAT_PE | MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_NE | MDRV_UART_PSTAT_ORE |      \
     MDRV_UART_PSTAT_IDLE)
#define FAKE_UART_CLEARABLE_MASK (FAKE_UART_ERR_MASK | MDRV_UART_PSTAT_TC)

typedef struct {
    uint8_t data;
    uint32_t err_mask;
} fake_uart_rx_item_t;

typedef struct {
    fake_uart_rx_item_t rx_q[MDRV_FAKE_UART_RX_CAP];
    size_t rx_head;
    size_t rx_tail;

    uint8_t tx_buf[MDRV_FAKE_UART_TX_CAP];

    uint32_t clock_hz;
    bool clock_overridden;

    uint32_t tx_stall_polls;
    uint32_t tx_stall_left;
    bool tc_pending;
    bool tc_cleared;
    bool sr_read_armed;

    bool wait_armed;
    uint32_t wait_polls_left;
    uint32_t wait_tick_step_ms;
    uint32_t wait_pstat_on_fire;

    mdrv_fake_uart_stats_t stats;
} fake_uart_slot_t;

typedef struct {
    fake_uart_slot_t slots[MDRV_FAKE_UART_SLOTS];
    mdrv_fake_status_queue_t init_q;
} fake_uart_state_t;

static fake_uart_state_t g_fake_uart;

static bool slot_for_id(mdrv_uart_id_t id, uint32_t *out_slot) {
    if ((out_slot == NULL) || !mdrv_uart_port_id_valid(id)) {
        return false;
    }
    uint32_t idx = (uint32_t)id - 1U;
    if (idx >= MDRV_FAKE_UART_SLOTS) {
        return false;
    }
    *out_slot = idx;
    return true;
}

static bool resolve_ps(const mdrv_uart_port_state_t *ps, mdrv_uart_id_t *out_id,
                       fake_uart_slot_t **out_slot) {
    uint32_t slot_idx = 0U;
    if ((ps == NULL) || (ps->words[FAKE_UART_WORD_MAGIC] != FAKE_UART_MAGIC)) {
        return false;
    }
    mdrv_uart_id_t id = (mdrv_uart_id_t)ps->words[FAKE_UART_WORD_ID];
    if (!slot_for_id(id, &slot_idx)) {
        return false;
    }
    if (out_id != NULL) {
        *out_id = id;
    }
    if (out_slot != NULL) {
        *out_slot = &g_fake_uart.slots[slot_idx];
    }
    return true;
}

static uint32_t fake_uart_irqn(mdrv_uart_id_t id) {
    return 200U + (uint32_t)id;
}

static uint32_t default_clock_hz(mdrv_uart_id_t id) {
#if defined(MDRV_FAMILY_F1)
    /* boards/bluepill/board_config.h: APB2 72 MHz (USART1), APB1 36 MHz (USART2/3). */
    return (id == MDRV_UART1) ? 72000000U : 36000000U;
#elif defined(MDRV_FAMILY_F4)
    /* boards/blackpill/board_config.h: APB2 100 MHz (USART1/6), APB1 50 MHz (USART2). */
    return (id == MDRV_UART2) ? 50000000U : 100000000U;
#else
    /* boards/h743vit6/board_config.h: APB1/APB2 120 MHz (USART1-3/6, UART4/5/7/8). */
    (void)id;
    return 120000000U;
#endif
}

static void refresh_flags(fake_uart_slot_t *slot) {
    if (slot->tx_stall_left > 0U) {
        slot->stats.status_flags &= ~(MDRV_UART_PSTAT_TXE | MDRV_UART_PSTAT_TC);
    } else {
        slot->stats.status_flags |= MDRV_UART_PSTAT_TXE;
        if (slot->tc_pending) {
            slot->tc_pending = false;
            slot->tc_cleared = false;
            slot->stats.status_flags |= MDRV_UART_PSTAT_TC;
        } else if (slot->tc_cleared) {
            slot->stats.status_flags &= ~MDRV_UART_PSTAT_TC;
        } else {
            slot->stats.status_flags |= MDRV_UART_PSTAT_TC;
        }
    }
    if (slot->stats.rx_count > 0U) {
        slot->stats.status_flags |=
            MDRV_UART_PSTAT_RXNE | (slot->rx_q[slot->rx_head].err_mask & FAKE_UART_ERR_MASK);
    } else {
        slot->stats.status_flags &= ~MDRV_UART_PSTAT_RXNE;
    }
}

static bool has_enabled_irq_source(const fake_uart_slot_t *slot) {
    uint32_t flags = slot->stats.status_flags;
    if (!slot->stats.irq_enabled) {
        return false;
    }
    if (slot->stats.txe_ie && ((flags & MDRV_UART_PSTAT_TXE) != 0U)) {
        return true;
    }
    if (slot->stats.tc_ie && ((flags & MDRV_UART_PSTAT_TC) != 0U)) {
        return true;
    }
    if (slot->stats.rxne_ie && ((flags & MDRV_UART_PSTAT_RXNE) != 0U)) {
        return true;
    }
    if (slot->stats.error_ie && ((flags & (MDRV_UART_PSTAT_PE | MDRV_UART_PSTAT_FE |
                                           MDRV_UART_PSTAT_NE | MDRV_UART_PSTAT_ORE)) != 0U)) {
        return true;
    }
    return false;
}

static bool rx_push(fake_uart_slot_t *slot, uint8_t byte, uint32_t err_mask) {
    if (slot->stats.rx_count >= MDRV_FAKE_UART_RX_CAP) {
        slot->stats.rx_overflow = true;
        slot->stats.status_flags |= MDRV_UART_PSTAT_ORE;
        return false;
    }
    slot->rx_q[slot->rx_tail].data = byte;
    slot->rx_q[slot->rx_tail].err_mask = err_mask & FAKE_UART_ERR_MASK;
    slot->rx_tail = (slot->rx_tail + 1U) % MDRV_FAKE_UART_RX_CAP;
    slot->stats.rx_count++;
    refresh_flags(slot);
    return true;
}

void mdrv_fake_uart_reset(void) {
    (void)memset(&g_fake_uart, 0, sizeof(g_fake_uart));
    mdrv_fake_queue_reset(&g_fake_uart.init_q, (int32_t)MDRV_OK);
}

bool mdrv_fake_uart_set_clock_hz(mdrv_uart_id_t id, uint32_t hz) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return false;
    }
    g_fake_uart.slots[idx].clock_hz = hz;
    g_fake_uart.slots[idx].clock_overridden = true;
    return true;
}

bool mdrv_fake_uart_push_init_status(mdrv_status_t st) {
    return mdrv_fake_queue_push(&g_fake_uart.init_q, (int32_t)st);
}

bool mdrv_fake_uart_inject_rx(mdrv_uart_id_t id, uint8_t byte, uint32_t err_pstat_mask) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return false;
    }
    return rx_push(&g_fake_uart.slots[idx], byte, err_pstat_mask);
}

bool mdrv_fake_uart_inject_flags(mdrv_uart_id_t id, uint32_t pstat_mask) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return false;
    }
    g_fake_uart.slots[idx].stats.status_flags |= pstat_mask;
    return true;
}

bool mdrv_fake_uart_set_loopback(mdrv_uart_id_t id, bool enable) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return false;
    }
    g_fake_uart.slots[idx].stats.loopback = enable;
    return true;
}

bool mdrv_fake_uart_set_tx_stall_polls(mdrv_uart_id_t id, uint32_t polls) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return false;
    }
    g_fake_uart.slots[idx].tx_stall_polls = polls;
    return true;
}

bool mdrv_fake_uart_script_wait_irq(mdrv_uart_id_t id, uint32_t poll_delay, uint32_t tick_step_ms,
                                    uint32_t pstat_on_fire) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return false;
    }
    fake_uart_slot_t *slot = &g_fake_uart.slots[idx];
    slot->wait_armed = true;
    slot->wait_polls_left = poll_delay;
    slot->wait_tick_step_ms = tick_step_ms;
    slot->wait_pstat_on_fire = pstat_on_fire;
    return true;
}

bool mdrv_fake_uart_trigger_irq(mdrv_uart_id_t id) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return false;
    }
    fake_uart_slot_t *slot = &g_fake_uart.slots[idx];
    if (!has_enabled_irq_source(slot)) {
        slot->stats.spurious_irq_count++;
    }
    slot->stats.irq_raise_count++;
    mdrv_test_isr_enter();
    mdrv_uart_irq_handler(id);
    mdrv_test_isr_exit();
    return true;
}

bool mdrv_fake_uart_get_stats(mdrv_uart_id_t id, mdrv_fake_uart_stats_t *out) {
    uint32_t idx = 0U;
    if ((out == NULL) || !slot_for_id(id, &idx)) {
        return false;
    }
    *out = g_fake_uart.slots[idx].stats;
    return true;
}

size_t mdrv_fake_uart_tx_copy(mdrv_uart_id_t id, uint8_t *out, size_t max_len) {
    uint32_t idx = 0U;
    if ((out == NULL) || !slot_for_id(id, &idx)) {
        return 0U;
    }
    fake_uart_slot_t *slot = &g_fake_uart.slots[idx];
    size_t n = (slot->stats.tx_count < max_len) ? slot->stats.tx_count : max_len;
    if (n > 0U) {
        (void)memcpy(out, slot->tx_buf, n);
    }
    return n;
}

void mdrv_fake_uart_tx_clear(mdrv_uart_id_t id) {
    uint32_t idx = 0U;
    if (slot_for_id(id, &idx)) {
        g_fake_uart.slots[idx].stats.tx_count = 0U;
        g_fake_uart.slots[idx].stats.tx_overflow = false;
    }
}

/* ------------------------------------------------------------------------- */
/* Link-time mdrv_uart_port_* implementation                                 */
/* ------------------------------------------------------------------------- */

bool mdrv_uart_port_id_valid(mdrv_uart_id_t id) {
#if defined(MDRV_FAMILY_F1)
    return (id == MDRV_UART1) || (id == MDRV_UART2) || (id == MDRV_UART3);
#elif defined(MDRV_FAMILY_F4)
    return (id == MDRV_UART1) || (id == MDRV_UART2) || (id == MDRV_UART6);
#elif defined(MDRV_FAMILY_H7)
    return (id >= MDRV_UART1) && (id <= MDRV_UART8);
#else
#error "fake_uart_port.c requires MDRV_FAMILY_F1, MDRV_FAMILY_F4, or MDRV_FAMILY_H7"
#endif
}

bool mdrv_uart_port_format_supported(mdrv_uart_format_t fmt) {
    switch (fmt) {
        case MDRV_UART_FMT_8N1:
        case MDRV_UART_FMT_8E1:
        case MDRV_UART_FMT_8O1:
        case MDRV_UART_FMT_8N2:
        case MDRV_UART_FMT_7E1:
        case MDRV_UART_FMT_7O1:
            return true;
        case MDRV_UART_FMT_7N1:
#if defined(MDRV_FAMILY_H7)
            return true;
#else
            return false;
#endif
        case MDRV_UART_FMT_9N1:
        case MDRV_UART_FMT_9E1:
        case MDRV_UART_FMT_9O1:
            /* Public v0.1 API is byte-only (uint8_t); avoid silent 9-bit truncation. */
            return false;
        default:
            return false;
    }
}

uint32_t mdrv_uart_port_clock_hz(mdrv_uart_id_t id) {
    uint32_t idx = 0U;
    if (!slot_for_id(id, &idx)) {
        return 0U;
    }
    const fake_uart_slot_t *slot = &g_fake_uart.slots[idx];
    return slot->clock_overridden ? slot->clock_hz : default_clock_hz(id);
}

mdrv_status_t mdrv_uart_port_init(mdrv_uart_port_state_t *ps, mdrv_uart_id_t id,
                                  const mdrv_uart_config_t *cfg, const mdrv_uart_baud_t *baud) {
    uint32_t idx = 0U;
    if ((ps == NULL) || (cfg == NULL) || (baud == NULL) || !slot_for_id(id, &idx)) {
        return MDRV_ERR_ARG;
    }
    if (!mdrv_uart_port_format_supported(cfg->format)) {
        return MDRV_ERR_UNSUPPORTED;
    }
    mdrv_status_t injected = (mdrv_status_t)mdrv_fake_queue_pop(&g_fake_uart.init_q);
    if (injected != MDRV_OK) {
        return injected;
    }
    fake_uart_slot_t *slot = &g_fake_uart.slots[idx];
    ps->words[FAKE_UART_WORD_MAGIC] = FAKE_UART_MAGIC;
    ps->words[FAKE_UART_WORD_ID] = (uint32_t)id;
    ps->words[FAKE_UART_WORD_FLAGS] = 1U;

    slot->rx_head = 0U;
    slot->rx_tail = 0U;
    slot->tx_stall_left = 0U;
    slot->tc_pending = false;
    slot->tc_cleared = false;
    slot->sr_read_armed = false;
    slot->wait_armed = false;
    slot->stats.init_calls++;
    slot->stats.initialized = true;
    slot->stats.irq_enabled = true;
    slot->stats.txe_ie = false;
    slot->stats.tc_ie = false;
    slot->stats.rxne_ie = false;
    slot->stats.error_ie = false;
    slot->stats.tx_dma = false;
    slot->stats.rx_dma = false;
    slot->stats.rx_count = 0U;
    slot->stats.rx_overflow = false;
    slot->stats.status_flags = MDRV_UART_PSTAT_TXE | MDRV_UART_PSTAT_TC;
    slot->stats.last_baud = baud->actual_baud;
    slot->stats.last_brr = baud->brr;
    slot->stats.last_presc_code = baud->presc_code;
    slot->stats.last_format = cfg->format;
    mdrv_host_nvic_enable_irq(fake_uart_irqn(id));
    return MDRV_OK;
}

void mdrv_uart_port_deinit(mdrv_uart_port_state_t *ps) {
    mdrv_uart_id_t id = MDRV_UART1;
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, &id, &slot)) {
        return;
    }
    mdrv_host_nvic_disable_irq(fake_uart_irqn(id));
    mdrv_host_nvic_clear_pending(fake_uart_irqn(id));
    slot->wait_armed = false;
    slot->stats.deinit_calls++;
    slot->stats.initialized = false;
    slot->stats.irq_enabled = false;
    slot->stats.txe_ie = false;
    slot->stats.tc_ie = false;
    slot->stats.rxne_ie = false;
    slot->stats.error_ie = false;
    slot->stats.tx_dma = false;
    slot->stats.rx_dma = false;
    (void)memset(ps, 0, sizeof(*ps));
}

void mdrv_uart_port_irq_enable(mdrv_uart_port_state_t *ps, bool enable) {
    mdrv_uart_id_t id = MDRV_UART1;
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, &id, &slot)) {
        return;
    }
    slot->stats.irq_enable_calls++;
    slot->stats.irq_enabled = enable;
    if (enable) {
        mdrv_host_nvic_enable_irq(fake_uart_irqn(id));
    } else {
        mdrv_host_nvic_disable_irq(fake_uart_irqn(id));
        mdrv_host_nvic_clear_pending(fake_uart_irqn(id));
    }
}

void mdrv_uart_port_tx_irq_set(mdrv_uart_port_state_t *ps, bool txe_ie, bool tc_ie) {
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, NULL, &slot)) {
        return;
    }
    slot->stats.tx_irq_set_calls++;
    slot->stats.txe_ie = txe_ie;
    slot->stats.tc_ie = tc_ie;
}

void mdrv_uart_port_rx_irq_set(mdrv_uart_port_state_t *ps, bool rxne_ie, bool error_ie) {
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, NULL, &slot)) {
        return;
    }
    slot->stats.rx_irq_set_calls++;
    slot->stats.rxne_ie = rxne_ie;
    slot->stats.error_ie = error_ie;
}

void mdrv_uart_port_dma_set(mdrv_uart_port_state_t *ps, bool tx_dma, bool rx_dma) {
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, NULL, &slot)) {
        return;
    }
    slot->stats.dma_set_calls++;
    slot->stats.tx_dma = tx_dma;
    slot->stats.rx_dma = rx_dma;
}

uint32_t mdrv_uart_port_status(mdrv_uart_port_state_t *ps) {
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, NULL, &slot)) {
        return 0U;
    }
    slot->stats.status_calls++;
    if (slot->tx_stall_left > 0U) {
        slot->tx_stall_left--;
    }
    refresh_flags(slot);
    slot->sr_read_armed = true;
    return slot->stats.status_flags;
}

uint32_t mdrv_uart_port_rx_get(mdrv_uart_port_state_t *ps) {
    fake_uart_slot_t *slot = NULL;
    uint32_t data = 0U;
    if (!resolve_ps(ps, NULL, &slot)) {
        return 0U;
    }
    slot->stats.rx_get_calls++;
    if (slot->stats.rx_count > 0U) {
        data = (uint32_t)slot->rx_q[slot->rx_head].data;
        slot->rx_head = (slot->rx_head + 1U) % MDRV_FAKE_UART_RX_CAP;
        slot->stats.rx_count--;
    }
#if !defined(MDRV_FAMILY_H7)
    /* USART v1 (RM0008 §27.6.1 / RM0383 §19.6.1): SR read followed by DR read clears errors. */
    if (slot->sr_read_armed) {
        slot->stats.status_flags &= ~FAKE_UART_ERR_MASK;
        slot->sr_read_armed = false;
    }
#endif
    refresh_flags(slot);
    return data & 0xFFU;
}

void mdrv_uart_port_tx_put(mdrv_uart_port_state_t *ps, uint32_t data) {
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, NULL, &slot)) {
        return;
    }
    uint8_t byte = (uint8_t)(data & 0xFFU);
    slot->stats.tx_put_calls++;
    if (slot->stats.tx_count < MDRV_FAKE_UART_TX_CAP) {
        slot->tx_buf[slot->stats.tx_count] = byte;
        slot->stats.tx_count++;
    } else {
        slot->stats.tx_overflow = true;
    }
    if (slot->stats.loopback) {
        (void)rx_push(slot, byte, 0U);
    }
    slot->tc_cleared = false;
    if (slot->tx_stall_polls > 0U) {
        slot->tx_stall_left = slot->tx_stall_polls;
        slot->tc_pending = true;
        slot->stats.status_flags &= ~(MDRV_UART_PSTAT_TXE | MDRV_UART_PSTAT_TC);
    } else {
        slot->tx_stall_left = 0U;
        slot->tc_pending = false;
        slot->stats.status_flags |= MDRV_UART_PSTAT_TXE | MDRV_UART_PSTAT_TC;
    }
    refresh_flags(slot);
}

void mdrv_uart_port_clear_flags(mdrv_uart_port_state_t *ps, uint32_t mask) {
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, NULL, &slot)) {
        return;
    }
    uint32_t clr = mask & FAKE_UART_CLEARABLE_MASK;
    slot->stats.clear_flags_calls++;
    slot->stats.last_cleared_mask = clr;
#if defined(MDRV_FAMILY_H7)
    /* USART v2 (RM0433 §48.8.11): ICR clears only the requested bits. */
    slot->stats.status_flags &= ~clr;
    if ((clr & MDRV_UART_PSTAT_TC) != 0U) {
        slot->tc_cleared = true;
    }
#else
    /* USART v1 (RM0008 §27.6.1): SR->DR clears all error/idle flags together; TC is rc_w0. */
    if ((clr & FAKE_UART_ERR_MASK) != 0U) {
        slot->stats.status_flags &= ~FAKE_UART_ERR_MASK;
    }
    if ((clr & MDRV_UART_PSTAT_TC) != 0U) {
        slot->tc_cleared = true;
        slot->stats.status_flags &= ~MDRV_UART_PSTAT_TC;
    }
#endif
}

uint32_t mdrv_uart_port_dma_addr(mdrv_uart_port_state_t *ps, mdrv_dir_t dir) {
    mdrv_uart_id_t id = MDRV_UART1;
    if (!resolve_ps(ps, &id, NULL)) {
        return 0U;
    }
    uint32_t base = 0x40010000U + ((uint32_t)id * 0x0400U);
#if defined(MDRV_FAMILY_H7)
    /* Distinct RDR (0x24) vs TDR (0x28) addresses on USART v2. */
    return base + ((dir == MDRV_DIR_TX) ? 0x28U : 0x24U);
#else
    (void)dir;
    /* Shared DR (0x04) register on USART v1. */
    return base + 0x04U;
#endif
}

void mdrv_uart_port_wait_poll(mdrv_uart_port_state_t *ps) {
    mdrv_uart_id_t id = MDRV_UART1;
    fake_uart_slot_t *slot = NULL;
    if (!resolve_ps(ps, &id, &slot)) {
        return;
    }
    slot->stats.wait_poll_calls++;
    if (!slot->wait_armed) {
        return;
    }
    if (slot->wait_tick_step_ms > 0U) {
        mdrv_test_tick_advance_ms(slot->wait_tick_step_ms);
    }
    if (slot->wait_polls_left > 0U) {
        slot->wait_polls_left--;
        return;
    }
    slot->wait_armed = false;
    slot->stats.status_flags |= slot->wait_pstat_on_fire;
    (void)mdrv_fake_uart_trigger_irq(id);
}
