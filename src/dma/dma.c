/* dma.c — portable DMA core (validation, channel claim, state machine,
 * cache maintenance ordering and callback dispatch).
 *
 * Register access lives in src/port/<family>/dma_<family>.c behind dma_port.h.
 * All transfer state lives inside the caller-owned mdrv_dma_t handle; the only
 * shared mutable state is the BSP-owned owner tables in core/irq_bindings.h
 * (boards/common/irq_bindings.c), updated under a short mdrv_crit_lock().
 */
#include "mdrv/dma.h"

#include <stddef.h>
#include <string.h>

#include "core/crit.h"
#include "core/dma_transfer.h"
#include "core/irq_bindings.h"
#include "core/timeout.h"
#include "dma_internal.h"
#include "dma_port.h"
#include "mdrv/board.h"
#include "mdrv/caps.h"

/* Weak no-op default so host fakes that only implement the original port
 * symbol set still link; register backends provide the strong definition that
 * gates the shared controller bus clock when its last owner is released. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak))
#endif
void mdrv_dma_port_clock_release(uint32_t ctrl_index) {
    (void)ctrl_index;
}

/* Validate that a claimed DMA handle matches the family default UART route
 * for (id, dir) and uses the 8-bit item width the byte-oriented UART DMA
 * engine requires. No register access. */
static bool uart_route_match(uint32_t desc, const mdrv_dma_route_t *route) {
    if (desc_width(desc) != (uint32_t)MDRV_DMA_WIDTH_8) {
        return false;
    }
    if ((desc_ctrl(desc) != (uint32_t)route->ctrl) ||
        (desc_ch(desc) != (uint32_t)route->channel)) {
        return false;
    }
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    /* F1 has fixed channel mapping; cfg.request is ignored by the backend. */
    return true;
#else
    return desc_req(desc) == (uint32_t)route->request;
#endif
}

mdrv_status_t mdrv_dma_check_uart_route(mdrv_dma_t *d, mdrv_uart_id_t id, mdrv_dir_t dir) {
    if ((d == NULL) || ((dir != MDRV_DIR_TX) && (dir != MDRV_DIR_RX))) {
        return MDRV_ERR_ARG;
    }
    mdrv_dma_route_t route;
    if (!mdrv_dma_port_map_uart(id, dir, &route)) {
        return MDRV_ERR_ARG;
    }
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    bool init = hdr_is_init(&h);
    uint32_t desc = hdr_desc(&h);
    mdrv_crit_unlock(key);
    if (!init) {
        return MDRV_ERR_STATE;
    }
    return uart_route_match(desc, &route) ? MDRV_OK : MDRV_ERR_ARG;
}

_Static_assert(sizeof(dma_hdr_t) + sizeof(mdrv_dma_port_state_t) + sizeof(uint32_t) <=
                   sizeof(((mdrv_dma_t *)0)->priv),
               "DMA private state exceeds mdrv_dma_t storage");

mdrv_status_t mdrv_dma_buf_check(const void *addr, size_t len) {
    if ((addr == NULL) || (len == 0U)) {
        return MDRV_ERR_ARG;
    }
    uintptr_t start = (uintptr_t)addr;
    if (len > ((uintptr_t)-1) - start) {
        return MDRV_ERR_ARG;
    }
    return board_dma_addr_ok(addr, len) ? MDRV_OK : MDRV_ERR_ARG;
}

void mdrv_dma_cache_clean(const void *addr, size_t len) {
    mdrv_dma_port_cache_clean(addr, len);
}

void mdrv_dma_cache_invalidate(const void *addr, size_t len) {
    mdrv_dma_port_cache_invalidate(addr, len);
}

mdrv_status_t mdrv_dma_init(mdrv_dma_t *d, const mdrv_dma_config_t *cfg) {
    if ((d == NULL) || (cfg == NULL)) {
        return MDRV_ERR_ARG;
    }
    mdrv_status_t st = mdrv_dma_port_validate(cfg);
    if (st != MDRV_OK) {
        return st;
    }
    uint32_t ci = 0U;
    uint32_t si = 0U;
    if (!dma_owner_slot(cfg->ctrl, cfg->channel, &ci, &si)) {
        return MDRV_ERR_ARG;
    }

    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    if (hdr_is_init(&h)) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_STATE;
    }
    if (mdrv_dma_owners[ci][si] != NULL) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_BUSY;
    }
    (void)memset(h.words, 0, sizeof(h.words));
    mdrv_dma_owners[ci][si] = d;
    mdrv_crit_unlock(key);

    mdrv_dma_port_state_t ps;
    (void)memset(&ps, 0, sizeof(ps));
    st = mdrv_dma_port_init(&ps, cfg);
    if (st != MDRV_OK) {
        /* Failed init (including stuck-EN timeout) rolls back only the slot
         * this call took; gate the shared clock if it was the last owner. */
        dma_release_claim_if_last(d, ci, si);
        return st;
    }
    key = mdrv_crit_lock();
    ps_store(d, &ps);
    mdrv_crit_unlock(key);

    h.words[DMA_W_MAGIC] = DMA_MAGIC;
    h.words[DMA_W_FLAGS] = (DMA_ST_READY << DMA_STATE_SHIFT) |
                           (cfg->circular ? DMA_CIRC_BIT : 0UL);
    h.words[DMA_W_DESC] = ((uint32_t)cfg->ctrl << DMA_DESC_CTRL_POS) |
                          ((uint32_t)cfg->channel << DMA_DESC_CH_POS) |
                          ((uint32_t)cfg->request << DMA_DESC_REQ_POS) |
                          ((uint32_t)cfg->width << DMA_DESC_WIDTH_POS) |
                          ((uint32_t)cfg->priority << DMA_DESC_PRIO_POS);
    ptr_store(&h.words[DMA_W_CB], (uintptr_t)cfg->cb);
    mem_store(&h.words[DMA_W_CBCTX], cfg->cb_ctx);
    key = mdrv_crit_lock();
    hdr_store(d, &h);
    mdrv_crit_unlock(key);
    return MDRV_OK;
}

/* One bounded stop / abort attempt for an initialised handle.
 *
 * Lifecycle (ADR-0015 + REQ-ARCH-DRV-003 / dma.h):
 *  - A successful abort stops the hardware and emits ABORTED once for an
 *    active async transfer, but keeps the handle initialised, claimed and the
 *    shared controller clock enabled (reusable).
 *  - If EN does not clear within the bounded wait, the handle becomes/remains
 *    STUCK: no callback is emitted, the claim, clock and borrowed buffer stay
 *    owned, is_busy() stays true, and a later abort/deinit retries.
 *  - A terminal hardware completion that arrived before the abort (state
 *    READY) is reported through COMPLETE/ERROR instead of ABORTED.
 * Returns MDRV_OK / MDRV_ERR_TIMEOUT / MDRV_ERR_STATE (not initialised). */
/* Apply the outcome of one bounded port stop attempt to the handle state.
 * Returns MDRV_OK when EN was observed cleared (and sets *emit when ABORTED
 * must be delivered once), or MDRV_ERR_TIMEOUT while the channel stays
 * claimed/stuck with no callback. */
static mdrv_status_t dma_stop_settle(mdrv_dma_t *d, mdrv_status_t stop, bool *emit) {
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    uint32_t now = hdr_state(&h);
    bool stopped = (stop == MDRV_OK);
    if (stopped) {
        if ((now == DMA_ST_ACTIVE) || (now == DMA_ST_STUCK)) {
            *emit = true;
            hdr_set_state(&h, DMA_ST_READY);
            hdr_set_last(&h, (uint32_t)MDRV_ERR_ABORTED);
        }
    } else if (now == DMA_ST_ACTIVE) {
        hdr_set_state(&h, DMA_ST_STUCK);
        hdr_set_last(&h, (uint32_t)MDRV_ERR_TIMEOUT);
    } else if (now == DMA_ST_STUCK) {
        hdr_set_last(&h, (uint32_t)MDRV_ERR_TIMEOUT);
    }
    hdr_store(d, &h);
    mdrv_crit_unlock(key);
    return stopped ? MDRV_OK : MDRV_ERR_TIMEOUT;
}

static mdrv_status_t dma_stop_flow(mdrv_dma_t *d, bool *was_init) {
    dma_hdr_t h;
    mdrv_dma_cb_t cb = NULL;
    void *ctx = NULL;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    *was_init = hdr_is_init(&h);
    if (!*was_init) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_STATE;
    }
    uint32_t state = hdr_state(&h);
    if ((state == DMA_ST_READY) || (state == DMA_ST_UNINIT)) {
        mdrv_crit_unlock(key);
        return MDRV_OK;
    }
    mdrv_dma_port_state_t ps;
    ps_load(d, &ps);
    mdrv_dma_port_irq_disable(&ps);
    ps_store(d, &ps);
    if ((state == DMA_ST_ACTIVE) || (state == DMA_ST_STUCK)) {
        cb = (mdrv_dma_cb_t)ptr_load(&h.words[DMA_W_XCB]);
        ctx = mem_load(&h.words[DMA_W_XCTX]);
    }
    mdrv_crit_unlock(key);

    mdrv_status_t stop = mdrv_dma_port_stop(&ps, DMA_STOP_TIMEOUT_MS);
    bool emit = false;
    mdrv_status_t result = dma_stop_settle(d, stop, &emit);
    if (emit && (cb != NULL)) {
        cb(d, MDRV_EVENT_ABORTED, MDRV_ERR_ABORTED, ctx);
    }
    return result;
}

mdrv_status_t mdrv_dma_abort(mdrv_dma_t *d) {
    if (d == NULL) {
        return MDRV_ERR_ARG;
    }
    bool was_init = false;
    return dma_stop_flow(d, &was_init);
}

mdrv_status_t mdrv_dma_deinit(mdrv_dma_t *d) {
    if (d == NULL) {
        return MDRV_ERR_ARG;
    }
    dma_hdr_t h;
    bool was_init = false;
    mdrv_status_t st = dma_stop_flow(d, &was_init);
    if (!was_init) {
        return MDRV_OK; /* idempotent on uninitialised storage */
    }
    if (st != MDRV_OK) {
        return st; /* channel still enabled/stuck: keep owner, clock, buffer */
    }

    uint32_t desc = 0U;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    desc = hdr_desc(&h);
    mdrv_crit_unlock(key);
    uint32_t ci = 0U;
    uint32_t si = 0U;
    if (!dma_slot_from_desc(desc, &ci, &si)) {
        return MDRV_ERR_STATE;
    }
    /* ADR-0015 release ordering: mask/clear stale IRQ state and disable the
     * channel before the owner slot is cleared. */
    /* ADR-0015 release ordering: mask/clear stale IRQ state and disable the
     * channel before the owner slot is cleared. The port teardown may wait
     * (bounded EN=0 in register backends), so it must run with the critical
     * lock released; the owner slot still resolves to this handle throughout,
     * so any stale IRQ observes valid state until teardown completes. */
    mdrv_dma_port_state_t ps;
    key = mdrv_crit_lock();
    ps_load(d, &ps);
    mdrv_crit_unlock(key);
    mdrv_dma_port_deinit(&ps);

    dma_release_claim_if_last(d, ci, si);
    key = mdrv_crit_lock();
    (void)memset(d->priv, 0, sizeof(d->priv));
    mdrv_crit_unlock(key);
    return MDRV_OK;
}

typedef struct {
    mdrv_dma_dir_t dir;
    const void *mem;
    uint32_t periph_addr;
    uint32_t count;
    bool override_cb;
    mdrv_dma_cb_t cb;
    void *ctx;
} dma_start_req_t;

/* MEM2MEM support is a handle-config property checked before any cache
 * maintenance or handle mutation: circular MEM2MEM is unsupported everywhere
 * and on F4 only DMA2 supports memory-to-memory (RM0383 §9.3.6). */
static bool dma_mem2mem_supported(uint32_t flags, uint32_t desc) {
    if ((flags & DMA_CIRC_BIT) != 0UL) {
        return false;
    }
#if defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    return desc_ctrl(desc) != (uint32_t)MDRV_DMA1;
#else
    (void)desc;
    return true;
#endif
}

static mdrv_status_t dma_start_check(mdrv_dma_t *d, const dma_start_req_t *rq,
                                     uint32_t *out_desc) {
    if ((d == NULL) || (rq->mem == NULL) || (rq->count == 0U) || (rq->count > 0xFFFFU) ||
        ((uint32_t)rq->dir > (uint32_t)MDRV_DMA_MEM2MEM)) {
        return MDRV_ERR_ARG;
    }
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    bool init = hdr_is_init(&h);
    uint32_t state = hdr_state(&h);
    uint32_t flags = h.words[DMA_W_FLAGS];
    mdrv_crit_unlock(key);
    if (!init) {
        return MDRV_ERR_STATE;
    }
    if (state != DMA_ST_READY) {
        return MDRV_ERR_BUSY; /* rejection never disturbs the active transfer */
    }
    if ((rq->dir == MDRV_DMA_MEM2MEM) && !dma_mem2mem_supported(flags, hdr_desc(&h))) {
        return MDRV_ERR_UNSUPPORTED;
    }
    *out_desc = hdr_desc(&h);
    return MDRV_OK;
}

static mdrv_status_t dma_start_prep(const dma_start_req_t *rq, uint32_t desc) {
    uint32_t wb = width_bytes(desc_width(desc));
    size_t bytes = (size_t)rq->count * (size_t)wb;
    mdrv_status_t st = mdrv_dma_buf_check(rq->mem, bytes);
    if (st != MDRV_OK) {
        return st;
    }
    if ((((uintptr_t)rq->mem % (uintptr_t)wb) != 0U) ||
        ((rq->periph_addr % wb) != 0U)) {
        return MDRV_ERR_ARG;
    }
    if (rq->dir == MDRV_DMA_MEM2MEM) {
        /* MEM2MEM source lives in periph_addr; validate/cache-clean it too. */
        const void *src = (const void *)(uintptr_t)rq->periph_addr;
        st = mdrv_dma_buf_check(src, bytes);
        if (st != MDRV_OK) {
            return st;
        }
        mdrv_dma_port_cache_clean(src, bytes);
    } else if (rq->dir == MDRV_DMA_MEM2PERIPH) {
        mdrv_dma_port_cache_clean(rq->mem, bytes);
    }
    return MDRV_OK;
}

static void dma_start_commit_init(dma_hdr_t *h, const dma_start_req_t *rq) {
    hdr_set_state(h, DMA_ST_ACTIVE);
    h->words[DMA_W_FLAGS] = (h->words[DMA_W_FLAGS] & ~(uint32_t)(3U << DMA_DIR_SHIFT)) |
                            ((((uint32_t)rq->dir) & 3U) << DMA_DIR_SHIFT);
    h->words[DMA_W_COUNT] = rq->count;
    h->words[DMA_W_PERIPH] = rq->periph_addr;
    mem_store(&h->words[DMA_W_MEM], rq->mem);
    if (rq->override_cb) {
        ptr_store(&h->words[DMA_W_XCB], (uintptr_t)rq->cb);
        mem_store(&h->words[DMA_W_XCTX], rq->ctx);
    } else {
        ptr_store(&h->words[DMA_W_XCB], ptr_load(&h->words[DMA_W_CB]));
        mem_store(&h->words[DMA_W_XCTX], mem_load(&h->words[DMA_W_CBCTX]));
    }
}

static mdrv_status_t dma_start_run(mdrv_dma_t *d, const dma_start_req_t *rq) {
    uint32_t desc = 0U;
    mdrv_status_t st = dma_start_check(d, rq, &desc);
    if (st != MDRV_OK) {
        return st;
    }
    st = dma_start_prep(rq, desc);
    if (st != MDRV_OK) {
        return st;
    }
    /* Re-check and commit the READY -> ACTIVE transition atomically under the
     * lock so two tasks cannot both start on the same handle. */
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    if (!hdr_is_init(&h) || (hdr_state(&h) != DMA_ST_READY)) {
        mdrv_crit_unlock(key);
        return hdr_is_init(&h) ? MDRV_ERR_BUSY : MDRV_ERR_STATE;
    }
    dma_hdr_t before = h;
    mdrv_dma_port_state_t ps;
    dma_start_commit_init(&h, rq);
    hdr_store(d, &h);
    ps_load(d, &ps);
    mdrv_crit_unlock(key);
    st = mdrv_dma_port_start(&ps, rq->dir, rq->mem, rq->periph_addr, rq->count);
    key = mdrv_crit_lock();
    hdr_load(d, &h);
    if (st != MDRV_OK) {
        if (st == MDRV_ERR_TIMEOUT) {
            /* EN did not clear: the channel was not restarted. Keep the handle
             * claimed and busy/STUCK so the borrowed buffer stays owned until
             * a later abort/deinit observes EN=0 and delivers ABORTED. */
            if (hdr_state(&h) == DMA_ST_ACTIVE) {
                hdr_set_state(&h, DMA_ST_STUCK);
            }
            hdr_set_last(&h, (uint32_t)MDRV_ERR_TIMEOUT);
            hdr_store(d, &h);
        } else if (hdr_state(&h) == DMA_ST_ACTIVE) {
            /* Rejected port start: no transfer was accepted and no terminal
             * IRQ can have completed one while hardware was never enabled;
             * restore the pre-start handle byte-for-byte. If an IRQ already
             * moved the handle out of ACTIVE, keep that newer state. */
            hdr_store(d, &before);
        }
    }
    mdrv_crit_unlock(key);
    return st;
}

mdrv_status_t mdrv_dma_start(mdrv_dma_t *d, mdrv_dma_dir_t dir, const void *mem,
                             uint32_t periph_addr, size_t count) {
    if ((count == 0U) || (count > 0xFFFFU)) {
        return MDRV_ERR_ARG;
    }
    dma_start_req_t rq;
    rq.dir = dir;
    rq.mem = mem;
    rq.periph_addr = periph_addr;
    rq.count = (uint32_t)count;
    rq.override_cb = false;
    rq.cb = NULL;
    rq.ctx = NULL;
    return dma_start_run(d, &rq);
}

mdrv_status_t mdrv_dma_start_with_cb(mdrv_dma_t *d, const mdrv_dma_transfer_t *transfer) {
    /* Copy descriptor fields before any call so the descriptor need not
     * outlive this function (the data buffer still follows the borrowed-buffer
     * rule until the terminal callback). */
    if ((d == NULL) || (transfer == NULL)) {
        return MDRV_ERR_ARG;
    }
    mdrv_dma_dir_t dir = transfer->dir;
    const void *mem = transfer->mem;
    uint32_t periph_addr = transfer->periph_addr;
    size_t count = transfer->count;
    mdrv_dma_cb_t cb = transfer->cb;
    void *ctx = transfer->ctx;
    if ((count == 0U) || (count > 0xFFFFU)) {
        return MDRV_ERR_ARG;
    }
    dma_start_req_t rq;
    rq.dir = dir;
    rq.mem = mem;
    rq.periph_addr = periph_addr;
    rq.count = (uint32_t)count;
    rq.override_cb = true;
    rq.cb = cb;
    rq.ctx = ctx;
    return dma_start_run(d, &rq);
}

mdrv_status_t mdrv_dma_wait(mdrv_dma_t *d, uint32_t timeout_ms) {
    if (d == NULL) {
        return MDRV_ERR_ARG;
    }
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    bool init = hdr_is_init(&h);
    uint32_t state = hdr_state(&h);
    uint32_t last = (h.words[DMA_W_FLAGS] >> DMA_LAST_SHIFT) & DMA_LAST_MASK;
    mdrv_crit_unlock(key);
    if (!init) {
        return MDRV_ERR_STATE;
    }
    if (state != DMA_ST_ACTIVE) {
        return (mdrv_status_t)last;
    }
    /* timeout_ms == 0: single non-blocking check, no wait. The caller (and
     * the blocking UART path) decides whether to abort the still-active
     * transfer; the handle stays BUSY so the channel is never reused early. */
    if (timeout_ms == 0U) {
        return MDRV_ERR_TIMEOUT;
    }
    mdrv_timeout_t deadline = mdrv_timeout_start(mdrv_tick_now_ms(), timeout_ms);
    for (;;) {
        mdrv_dma_port_state_t ps;
        key = mdrv_crit_lock();
        ps_load(d, &ps);
        mdrv_crit_unlock(key);
        mdrv_dma_port_wait_poll(&ps);
        key = mdrv_crit_lock();
        hdr_load(d, &h);
        uint32_t st_now = hdr_state(&h);
        uint32_t last_now = (h.words[DMA_W_FLAGS] >> DMA_LAST_SHIFT) & DMA_LAST_MASK;
        mdrv_crit_unlock(key);
        if (st_now != DMA_ST_ACTIVE) {
            return (mdrv_status_t)last_now;
        }
        if ((timeout_ms != MDRV_TIMEOUT_FOREVER) &&
            mdrv_timeout_expired(mdrv_tick_now_ms(), deadline)) {
            return MDRV_ERR_TIMEOUT;
        }
    }
}

bool mdrv_dma_is_busy(const mdrv_dma_t *d) {
    if (d == NULL) {
        return false;
    }
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    bool init = hdr_is_init(&h);
    uint32_t state = hdr_state(&h);
    mdrv_crit_unlock(key);
    return init && ((state == DMA_ST_ACTIVE) || (state == DMA_ST_STUCK));
}

typedef struct {
    const void *mem;
    void *ctx;
    size_t bytes;
    bool invalidate;
    mdrv_dma_cb_t cb;
} mdrv_irq_ctx_t;

/* Commit the terminal transition for handle d if it is active and initialized.
 * Returns true when the callback should be invoked; copies callback details. */
static bool dma_irq_commit(mdrv_dma_t *d, mdrv_status_t st, mdrv_irq_ctx_t *out) {
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    bool ok = hdr_is_init(&h) && (hdr_state(&h) == DMA_ST_ACTIVE);
    if (ok) {
        uint32_t dir = (h.words[DMA_W_FLAGS] >> DMA_DIR_SHIFT) & 0x3UL;
        out->mem = mem_load(&h.words[DMA_W_MEM]);
        uint32_t width = desc_width(hdr_desc(&h));
        out->bytes = (size_t)h.words[DMA_W_COUNT] * (size_t)width_bytes(width);
        out->cb = (mdrv_dma_cb_t)ptr_load(&h.words[DMA_W_XCB]);
        out->ctx = mem_load(&h.words[DMA_W_XCTX]);
        out->invalidate = (dir == (uint32_t)MDRV_DMA_PERIPH2MEM) ||
                          (dir == (uint32_t)MDRV_DMA_MEM2MEM);
        hdr_set_state(&h, DMA_ST_READY);
        hdr_set_last(&h, (uint32_t)st);
        hdr_store(d, &h);
    }
    mdrv_crit_unlock(key);
    return ok;
}

void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel) {
    uint32_t ci = 0U;
    uint32_t si = 0U;
    if (!dma_owner_slot(ctrl, channel, &ci, &si)) {
        return;
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    mdrv_dma_t *d = mdrv_dma_owners[ci][si];
    mdrv_crit_unlock(key);
    if (d == NULL) {
        return;
    }
    mdrv_status_t st = MDRV_OK;
    mdrv_dma_port_state_t ps;
    key = mdrv_crit_lock();
    ps_load(d, &ps);
    bool terminal = mdrv_dma_port_irq_ack(&ps, &st);
    ps_store(d, &ps);
    mdrv_crit_unlock(key);
    if (!terminal) {
        return; /* spurious IRQ or circular wrap: keep running */
    }
    mdrv_irq_ctx_t out = {NULL, NULL, 0U, false, NULL};
    if (!dma_irq_commit(d, st, &out)) {
        return;
    }
    if (out.invalidate) {
        mdrv_dma_port_cache_invalidate(out.mem, out.bytes);
    }
    if (out.cb != NULL) {
        mdrv_xfer_event_t ev = (st == MDRV_OK) ? MDRV_EVENT_COMPLETE : MDRV_EVENT_ERROR;
        out.cb(d, ev, st, out.ctx);
    }
}
