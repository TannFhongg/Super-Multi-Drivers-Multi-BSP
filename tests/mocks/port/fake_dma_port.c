#include "fake_dma_port.h"

#include <string.h>

#include "mdrv_host_hooks.h"
#include "mdrv_test.h"

#define FAKE_DMA_MAGIC      0x46444D41U /* "FDMA" */
#define FAKE_DMA_WORD_MAGIC 0U
#define FAKE_DMA_WORD_CTRL  1U
#define FAKE_DMA_WORD_CH    2U
#define FAKE_DMA_WORD_REQ   3U
#define FAKE_DMA_WORD_WIDTH 4U
#define FAKE_DMA_WORD_PRIO  5U
#define FAKE_DMA_WORD_CIRC  6U
#define FAKE_DMA_WORD_FLAGS 7U

#define FAKE_DMA_FLAG_INIT  (1U << 0)
#define FAKE_DMA_FLAG_ACT   (1U << 1)
#define FAKE_DMA_FLAG_IRQEN (1U << 2)

#define FAKE_DMA_EVQ_CAP 16U

typedef struct {
    mdrv_fake_dma_event_kind_t events[FAKE_DMA_EVQ_CAP];
    size_t head;
    size_t tail;
    size_t count;

    bool en_stuck;
    bool ever_started;
    uint32_t stop_delay_ms;

    bool wait_armed;
    uint32_t wait_polls_left;
    uint32_t wait_tick_step_ms;
    mdrv_fake_dma_event_kind_t wait_event;

    uint8_t rx_fill[MDRV_FAKE_DMA_FILL_CAP];
    size_t rx_fill_len;

    mdrv_fake_dma_stats_t stats;
} fake_dma_slot_t;

typedef struct {
    fake_dma_slot_t slots[MDRV_FAKE_DMA_CTRL_MAX][MDRV_FAKE_DMA_CH_SLOTS];
    mdrv_fake_status_queue_t init_q;
    mdrv_fake_status_queue_t start_q;
    mdrv_fake_status_queue_t stop_q;
    mdrv_fake_dma_stats_t global;
    uint32_t clock_release_by_ctrl[MDRV_FAKE_DMA_CTRL_MAX];
} fake_dma_state_t;

static fake_dma_state_t g_fake_dma;

static bool map_raw_channel(uint32_t ctrl, uint8_t raw_ch, uint32_t *out_slot) {
    if ((out_slot == NULL) || (ctrl >= MDRV_DMA_MAX_CONTROLLERS)) {
        return false;
    }
#if defined(MDRV_FAMILY_F1)
    if ((raw_ch < 1U) || (raw_ch > 7U)) {
        return false;
    }
    *out_slot = (uint32_t)(raw_ch - 1U);
    return true;
#else
    if (raw_ch > 7U) {
        return false;
    }
    *out_slot = (uint32_t)raw_ch;
    return true;
#endif
}

static bool resolve_ps(const mdrv_dma_port_state_t *ps, uint32_t *out_ctrl, uint8_t *out_raw_ch,
                       fake_dma_slot_t **out_slot) {
    uint32_t slot_idx = 0U;
    if ((ps == NULL) || (ps->words[FAKE_DMA_WORD_MAGIC] != FAKE_DMA_MAGIC)) {
        return false;
    }
    uint32_t ctrl = ps->words[FAKE_DMA_WORD_CTRL];
    uint8_t raw_ch = (uint8_t)(ps->words[FAKE_DMA_WORD_CH] & 0xFFU);
    if (!map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        return false;
    }
    if (out_ctrl != NULL) {
        *out_ctrl = ctrl;
    }
    if (out_raw_ch != NULL) {
        *out_raw_ch = raw_ch;
    }
    if (out_slot != NULL) {
        *out_slot = &g_fake_dma.slots[ctrl][slot_idx];
    }
    return true;
}

static uint32_t fake_dma_irqn(uint32_t ctrl, uint8_t raw_ch) {
    return 100U + (ctrl * 16U) + (uint32_t)raw_ch;
}

static bool evq_push(fake_dma_slot_t *slot, mdrv_fake_dma_event_kind_t ev) {
    if (slot->count >= FAKE_DMA_EVQ_CAP) {
        return false;
    }
    slot->events[slot->tail] = ev;
    slot->tail = (slot->tail + 1U) % FAKE_DMA_EVQ_CAP;
    slot->count++;
    slot->stats.has_pending_event = true;
    slot->stats.pending_event = slot->events[slot->head];
    return true;
}

static mdrv_fake_dma_event_kind_t evq_pop(fake_dma_slot_t *slot) {
    if (slot->count == 0U) {
        slot->stats.has_pending_event = false;
        slot->stats.pending_event = MDRV_FAKE_DMA_EV_NONE;
        return MDRV_FAKE_DMA_EV_NONE;
    }
    mdrv_fake_dma_event_kind_t ev = slot->events[slot->head];
    slot->head = (slot->head + 1U) % FAKE_DMA_EVQ_CAP;
    slot->count--;
    if (slot->count > 0U) {
        slot->stats.has_pending_event = true;
        slot->stats.pending_event = slot->events[slot->head];
    } else {
        slot->stats.has_pending_event = false;
        slot->stats.pending_event = MDRV_FAKE_DMA_EV_NONE;
    }
    return ev;
}

static void evq_clear(fake_dma_slot_t *slot) {
    slot->head = 0U;
    slot->tail = 0U;
    slot->count = 0U;
    slot->stats.has_pending_event = false;
    slot->stats.pending_event = MDRV_FAKE_DMA_EV_NONE;
}

static size_t width_bytes(mdrv_dma_width_t w) {
    if (w == MDRV_DMA_WIDTH_16) {
        return 2U;
    }
    if (w == MDRV_DMA_WIDTH_32) {
        return 4U;
    }
    return 1U;
}

void mdrv_fake_dma_reset(void) {
    (void)memset(&g_fake_dma, 0, sizeof(g_fake_dma));
    mdrv_fake_queue_reset(&g_fake_dma.init_q, (int32_t)MDRV_OK);
    mdrv_fake_queue_reset(&g_fake_dma.start_q, (int32_t)MDRV_OK);
    mdrv_fake_queue_reset(&g_fake_dma.stop_q, (int32_t)MDRV_OK);
}

void mdrv_fake_dma_clear_clock_release_log(void) {
    g_fake_dma.global.clock_release_calls = 0U;
    g_fake_dma.global.clock_release_invalid_index_calls = 0U;
    g_fake_dma.global.clock_release_while_owned_calls = 0U;
    g_fake_dma.global.has_clock_release = false;
    g_fake_dma.global.last_clock_release_index = 0U;
    for (uint32_t c = 0U; c < MDRV_FAKE_DMA_CTRL_MAX; c++) {
        g_fake_dma.clock_release_by_ctrl[c] = 0U;
    }
}

/* A controller index is valid only when the compiled family actually has that
 * controller (F1: only DMA1 index 0; F4/H7: DMA1 index 0 and DMA2 index 1).
 * The storage array keeps MDRV_FAKE_DMA_CTRL_MAX entries for host layout. */
static bool fake_dma_ctrl_index_valid(uint32_t ctrl_index) {
    return ctrl_index < (uint32_t)MDRV_DMA_MAX_CONTROLLERS;
}

uint32_t mdrv_fake_dma_get_clock_release_count(uint32_t ctrl_index) {
    if (!fake_dma_ctrl_index_valid(ctrl_index) || (ctrl_index >= MDRV_FAKE_DMA_CTRL_MAX)) {
        return 0U;
    }
    return g_fake_dma.clock_release_by_ctrl[ctrl_index];
}

bool mdrv_fake_dma_get_last_clock_release(uint32_t *out_ctrl_index) {
    if ((out_ctrl_index == NULL) || !g_fake_dma.global.has_clock_release) {
        return false;
    }
    *out_ctrl_index = g_fake_dma.global.last_clock_release_index;
    return true;
}

void mdrv_fake_dma_get_stats(mdrv_fake_dma_stats_t *out) {
    if (out != NULL) {
        *out = g_fake_dma.global;
    }
}

bool mdrv_fake_dma_get_slot_stats(uint32_t ctrl, uint8_t raw_ch, mdrv_fake_dma_stats_t *out) {
    uint32_t slot_idx = 0U;
    if ((out == NULL) || !map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        return false;
    }
    *out = g_fake_dma.slots[ctrl][slot_idx].stats;
    return true;
}

bool mdrv_fake_dma_push_init_status(mdrv_status_t st) {
    return mdrv_fake_queue_push(&g_fake_dma.init_q, (int32_t)st);
}

bool mdrv_fake_dma_push_start_status(mdrv_status_t st) {
    return mdrv_fake_queue_push(&g_fake_dma.start_q, (int32_t)st);
}

bool mdrv_fake_dma_push_stop_status(mdrv_status_t st) {
    return mdrv_fake_queue_push(&g_fake_dma.stop_q, (int32_t)st);
}

void mdrv_fake_dma_set_en_stuck(uint32_t ctrl, uint8_t raw_ch, bool stuck) {
    uint32_t slot_idx = 0U;
    if (map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        g_fake_dma.slots[ctrl][slot_idx].en_stuck = stuck;
        g_fake_dma.slots[ctrl][slot_idx].stats.en_stuck = stuck;
    }
}

void mdrv_fake_dma_set_stop_delay_ms(uint32_t ctrl, uint8_t raw_ch, uint32_t delay_ms) {
    uint32_t slot_idx = 0U;
    if (map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        g_fake_dma.slots[ctrl][slot_idx].stop_delay_ms = delay_ms;
    }
}

bool mdrv_fake_dma_set_rx_fill(uint32_t ctrl, uint8_t raw_ch, const uint8_t *data, size_t len) {
    uint32_t slot_idx = 0U;
    if ((data == NULL) || (len > MDRV_FAKE_DMA_FILL_CAP) ||
        !map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        return false;
    }
    fake_dma_slot_t *slot = &g_fake_dma.slots[ctrl][slot_idx];
    if (len > 0U) {
        (void)memcpy(slot->rx_fill, data, len);
    }
    slot->rx_fill_len = len;
    return true;
}

bool mdrv_fake_dma_queue_event(uint32_t ctrl, uint8_t raw_ch, mdrv_fake_dma_event_kind_t ev) {
    uint32_t slot_idx = 0U;
    if (!map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        return false;
    }
    return evq_push(&g_fake_dma.slots[ctrl][slot_idx], ev);
}

bool mdrv_fake_dma_script_wait_event(uint32_t ctrl, uint8_t raw_ch, uint32_t poll_delay,
                                     mdrv_fake_dma_event_kind_t ev, uint32_t tick_step_ms) {
    uint32_t slot_idx = 0U;
    if (!map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        return false;
    }
    fake_dma_slot_t *slot = &g_fake_dma.slots[ctrl][slot_idx];
    slot->wait_armed = true;
    slot->wait_polls_left = poll_delay;
    slot->wait_tick_step_ms = tick_step_ms;
    slot->wait_event = ev;
    return true;
}

bool mdrv_fake_dma_trigger_irq(uint32_t ctrl, uint8_t raw_ch, mdrv_fake_dma_event_kind_t ev) {
    uint32_t slot_idx = 0U;
    if (!map_raw_channel(ctrl, raw_ch, &slot_idx)) {
        return false;
    }
    fake_dma_slot_t *slot = &g_fake_dma.slots[ctrl][slot_idx];
    if (ev != MDRV_FAKE_DMA_EV_NONE) {
        if (!evq_push(slot, ev)) {
            return false;
        }
    }
    slot->stats.irq_raise_count++;
    slot->stats.last_irq_ctrl = ctrl;
    slot->stats.last_irq_channel = raw_ch;
    g_fake_dma.global.irq_raise_count++;
    g_fake_dma.global.last_irq_ctrl = ctrl;
    g_fake_dma.global.last_irq_channel = raw_ch;

    mdrv_test_isr_enter();
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)ctrl, raw_ch);
    mdrv_test_isr_exit();
    return true;
}

/* ------------------------------------------------------------------------- */
/* Link-time mdrv_dma_port_* implementation                                  */
/* ------------------------------------------------------------------------- */

mdrv_status_t mdrv_dma_port_validate(const mdrv_dma_config_t *cfg) {
    uint32_t slot_idx = 0U;
    g_fake_dma.global.validate_calls++;
    if (cfg == NULL) {
        return MDRV_ERR_ARG;
    }
    if (!map_raw_channel((uint32_t)cfg->ctrl, cfg->channel, &slot_idx)) {
        return MDRV_ERR_ARG;
    }
#if defined(MDRV_FAMILY_F4)
    if (cfg->request > 7U) {
        return MDRV_ERR_ARG;
    }
#elif defined(MDRV_FAMILY_H7)
    if (cfg->request > 115U) {
        return MDRV_ERR_ARG;
    }
#endif
    if ((cfg->width > MDRV_DMA_WIDTH_32) || (cfg->priority > MDRV_DMA_PRIO_VERY_HIGH)) {
        return MDRV_ERR_ARG;
    }
    return MDRV_OK;
}

mdrv_status_t mdrv_dma_port_init(mdrv_dma_port_state_t *ps, const mdrv_dma_config_t *cfg) {
    g_fake_dma.global.init_calls++;
    if (ps == NULL) {
        return MDRV_ERR_ARG;
    }
    mdrv_status_t st = mdrv_dma_port_validate(cfg);
    if (st != MDRV_OK) {
        return st;
    }
    mdrv_status_t injected = (mdrv_status_t)mdrv_fake_queue_pop(&g_fake_dma.init_q);
    if (injected != MDRV_OK) {
        return injected;
    }
    uint32_t slot_idx = 0U;
    (void)map_raw_channel((uint32_t)cfg->ctrl, cfg->channel, &slot_idx);
    fake_dma_slot_t *slot = &g_fake_dma.slots[(uint32_t)cfg->ctrl][slot_idx];

    ps->words[FAKE_DMA_WORD_MAGIC] = FAKE_DMA_MAGIC;
    ps->words[FAKE_DMA_WORD_CTRL] = (uint32_t)cfg->ctrl;
    ps->words[FAKE_DMA_WORD_CH] = (uint32_t)cfg->channel;
    ps->words[FAKE_DMA_WORD_REQ] = (uint32_t)cfg->request;
    ps->words[FAKE_DMA_WORD_WIDTH] = (uint32_t)cfg->width;
    ps->words[FAKE_DMA_WORD_PRIO] = (uint32_t)cfg->priority;
    ps->words[FAKE_DMA_WORD_CIRC] = cfg->circular ? 1U : 0U;
    ps->words[FAKE_DMA_WORD_FLAGS] = FAKE_DMA_FLAG_INIT;

    evq_clear(slot);
    slot->wait_armed = false;
    slot->stats.init_calls++;
    slot->stats.initialized = true;
    slot->stats.active = false;
    slot->stats.irq_enabled = false;
    slot->stats.circular = cfg->circular;
    slot->stats.ctrl = (uint32_t)cfg->ctrl;
    slot->stats.channel = cfg->channel;
    slot->stats.request = cfg->request;
    slot->stats.width = cfg->width;
    slot->stats.priority = cfg->priority;
    return MDRV_OK;
}

void mdrv_dma_port_deinit(mdrv_dma_port_state_t *ps) {
    uint32_t ctrl = 0U;
    uint8_t raw_ch = 0U;
    fake_dma_slot_t *slot = NULL;
    if (!resolve_ps(ps, &ctrl, &raw_ch, &slot)) {
        return;
    }
    mdrv_host_nvic_disable_irq(fake_dma_irqn(ctrl, raw_ch));
    mdrv_host_nvic_clear_pending(fake_dma_irqn(ctrl, raw_ch));
    evq_clear(slot);
    slot->wait_armed = false;
    slot->stats.deinit_calls++;
    slot->stats.initialized = false;
    slot->stats.active = false;
    slot->stats.irq_enabled = false;
    g_fake_dma.global.deinit_calls++;
    (void)memset(ps, 0, sizeof(*ps));
}

mdrv_status_t mdrv_dma_port_start(mdrv_dma_port_state_t *ps, mdrv_dma_dir_t dir,
                                  const void *mem, uint32_t periph_addr, uint32_t count) {
    uint32_t ctrl = 0U;
    uint8_t raw_ch = 0U;
    fake_dma_slot_t *slot = NULL;
    g_fake_dma.global.start_calls++;
    if (!resolve_ps(ps, &ctrl, &raw_ch, &slot)) {
        return MDRV_ERR_STATE;
    }
    slot->stats.start_calls++;
    if ((mem == NULL) || (count == 0U) || (count > 0xFFFFU) || (dir > MDRV_DMA_MEM2MEM)) {
        return MDRV_ERR_ARG;
    }
    if (slot->stats.active) {
        return MDRV_ERR_BUSY;
    }
    bool circular = (ps->words[FAKE_DMA_WORD_CIRC] != 0U);
    if ((dir == MDRV_DMA_MEM2MEM) && circular) {
        return MDRV_ERR_UNSUPPORTED;
    }
#if defined(MDRV_FAMILY_F4)
    /* RM0383 §9.3.6: DMA1 does not support memory-to-memory transfers on F4. */
    if ((dir == MDRV_DMA_MEM2MEM) && (ctrl == 0U)) {
        return MDRV_ERR_UNSUPPORTED;
    }
#endif
    mdrv_status_t injected = (mdrv_status_t)mdrv_fake_queue_pop(&g_fake_dma.start_q);
    if (injected != MDRV_OK) {
        return injected;
    }
    if (slot->ever_started) {
        slot->stats.rearm_count++;
        g_fake_dma.global.rearm_count++;
    }
    slot->ever_started = true;
    evq_clear(slot);
    ps->words[FAKE_DMA_WORD_FLAGS] |= (FAKE_DMA_FLAG_ACT | FAKE_DMA_FLAG_IRQEN);
    slot->stats.active = true;
    slot->stats.irq_enabled = true;
    slot->stats.last_dir = dir;
    slot->stats.last_mem = mem;
    slot->stats.last_periph_addr = periph_addr;
    slot->stats.last_count = count;
    g_fake_dma.global.last_dir = dir;
    g_fake_dma.global.last_mem = mem;
    g_fake_dma.global.last_periph_addr = periph_addr;
    g_fake_dma.global.last_count = count;
    mdrv_host_nvic_enable_irq(fake_dma_irqn(ctrl, raw_ch));
    return MDRV_OK;
}

void mdrv_dma_port_irq_disable(mdrv_dma_port_state_t *ps) {
    uint32_t ctrl = 0U;
    uint8_t raw_ch = 0U;
    fake_dma_slot_t *slot = NULL;
    if (!resolve_ps(ps, &ctrl, &raw_ch, &slot)) {
        return;
    }
    slot->stats.irq_disable_calls++;
    slot->stats.irq_enabled = false;
    ps->words[FAKE_DMA_WORD_FLAGS] &= ~FAKE_DMA_FLAG_IRQEN;
    g_fake_dma.global.irq_disable_calls++;
    mdrv_host_nvic_disable_irq(fake_dma_irqn(ctrl, raw_ch));
    mdrv_host_nvic_clear_pending(fake_dma_irqn(ctrl, raw_ch));
}

mdrv_status_t mdrv_dma_port_stop(mdrv_dma_port_state_t *ps, uint32_t timeout_ms) {
    uint32_t ctrl = 0U;
    uint8_t raw_ch = 0U;
    fake_dma_slot_t *slot = NULL;
    g_fake_dma.global.stop_calls++;
    g_fake_dma.global.last_stop_timeout_ms = timeout_ms;
    if (ps == NULL) {
        return MDRV_ERR_ARG;
    }
    if (!resolve_ps(ps, &ctrl, &raw_ch, &slot)) {
        return MDRV_OK;
    }
    slot->stats.stop_calls++;
    slot->stats.last_stop_timeout_ms = timeout_ms;
    mdrv_host_nvic_disable_irq(fake_dma_irqn(ctrl, raw_ch));
    mdrv_host_nvic_clear_pending(fake_dma_irqn(ctrl, raw_ch));
    slot->stats.irq_enabled = false;
    ps->words[FAKE_DMA_WORD_FLAGS] &= ~FAKE_DMA_FLAG_IRQEN;

    mdrv_status_t injected = (mdrv_status_t)mdrv_fake_queue_pop(&g_fake_dma.stop_q);
    if (injected != MDRV_OK) {
        return injected;
    }
    if (!slot->stats.active) {
        evq_clear(slot);
        slot->wait_armed = false;
        return MDRV_OK;
    }
    if (slot->en_stuck) {
        if ((timeout_ms > 0U) && (timeout_ms != MDRV_TIMEOUT_FOREVER)) {
            mdrv_test_tick_advance_ms(timeout_ms);
        }
        /* Keep channel marked active so caller cannot reuse a stuck stream/channel. */
        return MDRV_ERR_TIMEOUT;
    }
    if ((timeout_ms != MDRV_TIMEOUT_FOREVER) && (slot->stop_delay_ms > timeout_ms)) {
        if (timeout_ms > 0U) {
            mdrv_test_tick_advance_ms(timeout_ms);
        }
        return MDRV_ERR_TIMEOUT;
    }
    if (slot->stop_delay_ms > 0U) {
        mdrv_test_tick_advance_ms(slot->stop_delay_ms);
    }
    evq_clear(slot);
    slot->wait_armed = false;
    slot->stats.active = false;
    ps->words[FAKE_DMA_WORD_FLAGS] &= ~FAKE_DMA_FLAG_ACT;
    return MDRV_OK;
}

bool mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status) {
    uint32_t ctrl = 0U;
    uint8_t raw_ch = 0U;
    fake_dma_slot_t *slot = NULL;
    g_fake_dma.global.irq_ack_calls++;
    if ((out_status == NULL) || !resolve_ps(ps, &ctrl, &raw_ch, &slot)) {
        return false;
    }
    slot->stats.irq_ack_calls++;
    mdrv_fake_dma_event_kind_t ev = evq_pop(slot);
    if (ev == MDRV_FAKE_DMA_EV_NONE) {
        slot->stats.spurious_irq_count++;
        g_fake_dma.global.spurious_irq_count++;
        return false;
    }
    if (ev == MDRV_FAKE_DMA_EV_ERROR) {
        slot->stats.active = false;
        slot->stats.irq_enabled = false;
        slot->wait_armed = false;
        ps->words[FAKE_DMA_WORD_FLAGS] &= ~(FAKE_DMA_FLAG_ACT | FAKE_DMA_FLAG_IRQEN);
        mdrv_host_nvic_disable_irq(fake_dma_irqn(ctrl, raw_ch));
        *out_status = MDRV_ERR_DMA;
        return true;
    }
    if ((slot->rx_fill_len > 0U) && (slot->stats.last_mem != NULL) &&
        ((slot->stats.last_dir == MDRV_DMA_PERIPH2MEM) ||
         (slot->stats.last_dir == MDRV_DMA_MEM2MEM))) {
        size_t req_bytes = (size_t)slot->stats.last_count * width_bytes(slot->stats.width);
        size_t copy_len = (slot->rx_fill_len < req_bytes) ? slot->rx_fill_len : req_bytes;
        /* Host fake populates caller's writable RX/MEM2MEM destination buffer. */
        uintptr_t dst_addr = (uintptr_t)slot->stats.last_mem;
        (void)memcpy((uint8_t *)dst_addr, slot->rx_fill, copy_len);
    }
    if (ps->words[FAKE_DMA_WORD_CIRC] != 0U) {
        /* Per dma.h / review contract: circular normal TC wraps non-terminally. */
        slot->stats.wrap_count++;
        g_fake_dma.global.wrap_count++;
        *out_status = MDRV_OK;
        return false;
    }
    slot->stats.active = false;
    slot->wait_armed = false;
    ps->words[FAKE_DMA_WORD_FLAGS] &= ~FAKE_DMA_FLAG_ACT;
    *out_status = MDRV_OK;
    return true;
}

void mdrv_dma_port_wait_poll(mdrv_dma_port_state_t *ps) {
    uint32_t ctrl = 0U;
    uint8_t raw_ch = 0U;
    fake_dma_slot_t *slot = NULL;
    g_fake_dma.global.wait_poll_calls++;
    if (!resolve_ps(ps, &ctrl, &raw_ch, &slot)) {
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
    (void)mdrv_fake_dma_trigger_irq(ctrl, raw_ch, slot->wait_event);
}

void mdrv_dma_port_cache_clean(const void *addr, size_t len) {
    g_fake_dma.global.cache_clean_calls++;
    g_fake_dma.global.last_cache_addr = addr;
    g_fake_dma.global.last_cache_len = len;
    mdrv_host_cache_clean(addr, len);
}

void mdrv_dma_port_cache_invalidate(const void *addr, size_t len) {
    g_fake_dma.global.cache_invalidate_calls++;
    g_fake_dma.global.last_cache_addr = addr;
    g_fake_dma.global.last_cache_len = len;
    mdrv_host_cache_invalidate(addr, len);
}

/* New A2 port hook (dma_port.h snapshot): called by the portable DMA core only
 * when the last owner of controller `ctrl_index` is released by a successful
 * deinit or a failed-init rollback of its own claim. Fake counterpart records
 * the call and the raw controller index for host-test assertions. */
void mdrv_dma_port_clock_release(uint32_t ctrl_index) {
    g_fake_dma.global.clock_release_calls++;
    g_fake_dma.global.has_clock_release = true;
    g_fake_dma.global.last_clock_release_index = ctrl_index;
    if (!fake_dma_ctrl_index_valid(ctrl_index) || (ctrl_index >= MDRV_FAKE_DMA_CTRL_MAX)) {
        g_fake_dma.global.clock_release_invalid_index_calls++;
        return;
    }
    g_fake_dma.clock_release_by_ctrl[ctrl_index]++;
    for (uint32_t s = 0U; s < MDRV_FAKE_DMA_CH_SLOTS; s++) {
        if (g_fake_dma.slots[ctrl_index][s].stats.initialized) {
            g_fake_dma.global.clock_release_while_owned_calls++;
            break;
        }
    }
}

bool mdrv_dma_port_map_uart(mdrv_uart_id_t id, mdrv_dir_t dir, mdrv_dma_route_t *out) {
    if ((out == NULL) || ((dir != MDRV_DIR_TX) && (dir != MDRV_DIR_RX))) {
        return false;
    }
    bool is_tx = (dir == MDRV_DIR_TX);
#if defined(MDRV_FAMILY_F1)
    /* docs/hw/dma-map.md §1 (RM0008 Table 78) */
    switch (id) {
        case MDRV_UART1:
            out->ctrl = MDRV_DMA1;
            out->channel = is_tx ? 4U : 5U;
            out->request = 0U;
            return true;
        case MDRV_UART2:
            out->ctrl = MDRV_DMA1;
            out->channel = is_tx ? 7U : 6U;
            out->request = 0U;
            return true;
        case MDRV_UART3:
            out->ctrl = MDRV_DMA1;
            out->channel = is_tx ? 2U : 3U;
            out->request = 0U;
            return true;
        default:
            return false;
    }
#elif defined(MDRV_FAMILY_F4)
    /* docs/hw/dma-map.md §2 (RM0383 Tables 27, 28) */
    switch (id) {
        case MDRV_UART1:
            out->ctrl = MDRV_DMA2;
            out->channel = is_tx ? 7U : 2U;
            out->request = 4U;
            return true;
        case MDRV_UART2:
            out->ctrl = MDRV_DMA1;
            out->channel = is_tx ? 6U : 5U;
            out->request = 4U;
            return true;
        case MDRV_UART6:
            out->ctrl = MDRV_DMA2;
            out->channel = is_tx ? 6U : 1U;
            out->request = 5U;
            return true;
        default:
            return false;
    }
#elif defined(MDRV_FAMILY_H7)
    /* docs/hw/dma-map.md §3 (RM0433 Table 124) */
    switch (id) {
        case MDRV_UART1:
            out->ctrl = MDRV_DMA1;
            out->channel = (uint8_t)(is_tx ? 0U : 1U);
            out->request = is_tx ? 42U : 41U;
            return true;
        case MDRV_UART2:
            out->ctrl = MDRV_DMA1;
            out->channel = is_tx ? 2U : 3U;
            out->request = is_tx ? 44U : 43U;
            return true;
        case MDRV_UART3:
            out->ctrl = MDRV_DMA1;
            out->channel = is_tx ? 4U : 5U;
            out->request = is_tx ? 46U : 45U;
            return true;
        case MDRV_UART4:
            out->ctrl = MDRV_DMA1;
            out->channel = is_tx ? 6U : 7U;
            out->request = is_tx ? 64U : 63U;
            return true;
        case MDRV_UART5:
            out->ctrl = MDRV_DMA2;
            out->channel = (uint8_t)(is_tx ? 0U : 1U);
            out->request = is_tx ? 66U : 65U;
            return true;
        case MDRV_UART6:
            out->ctrl = MDRV_DMA2;
            out->channel = is_tx ? 2U : 3U;
            out->request = is_tx ? 72U : 71U;
            return true;
        case MDRV_UART7:
            out->ctrl = MDRV_DMA2;
            out->channel = is_tx ? 4U : 5U;
            out->request = is_tx ? 80U : 79U;
            return true;
        case MDRV_UART8:
            out->ctrl = MDRV_DMA2;
            out->channel = is_tx ? 6U : 7U;
            out->request = is_tx ? 82U : 81U;
            return true;
        default:
            return false;
    }
#else
#error "fake_dma_port.c requires MDRV_FAMILY_F1, MDRV_FAMILY_F4, or MDRV_FAMILY_H7"
#endif
}
