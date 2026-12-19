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
#include "dma_port.h"
#include "mdrv/board.h"
#include "mdrv/caps.h"

/* Handle word map (24 x uint32_t, ADR-0001). */
#define DMA_W_MAGIC  0U
#define DMA_W_FLAGS  1U
#define DMA_W_DESC   2U
#define DMA_W_COUNT  3U
#define DMA_W_PERIPH 4U
#define DMA_W_CB     5U  /* 2: configured callback */
#define DMA_W_CBCTX  7U  /* 2: configured ctx */
#define DMA_W_XCB    9U  /* 2: effective callback for active transfer */
#define DMA_W_XCTX   11U /* 2: effective ctx for active transfer */
#define DMA_W_MEM    13U /* 2: memory buffer pointer */
#define DMA_W_PS     15U /* 8: backend port state */
#define DMA_W_HEADER_WORDS 15U

#define DMA_MAGIC 0x444D4131UL /* "DMA1" */

#define DMA_STATE_MASK   0x3UL
#define DMA_STATE_SHIFT  0U
#define DMA_DIR_SHIFT    2U
#define DMA_CIRC_BIT     (1UL << 4U)
#define DMA_LAST_SHIFT   8U
#define DMA_LAST_MASK    0xFFUL

#define DMA_DESC_CTRL_POS   0U
#define DMA_DESC_CH_POS     8U
#define DMA_DESC_REQ_POS    16U
#define DMA_DESC_WIDTH_POS  24U
#define DMA_DESC_PRIO_POS   26U
#define DMA_DESC_BYTE_MASK  0xFFUL

#define DMA_STOP_TIMEOUT_MS 10U

enum { DMA_ST_UNINIT = 0, DMA_ST_READY = 1, DMA_ST_ACTIVE = 2, DMA_ST_STUCK = 3 };

typedef struct {
    uint32_t words[DMA_W_HEADER_WORDS];
} dma_hdr_t;

_Static_assert(sizeof(dma_hdr_t) + sizeof(mdrv_dma_port_state_t) + sizeof(uint32_t) <=
                   sizeof(((mdrv_dma_t *)0)->priv),
               "DMA private state exceeds mdrv_dma_t storage");

static void ptr_store(uint32_t *slot, uintptr_t value) {
    slot[0] = (uint32_t)(value & 0xFFFFFFFFUL);
    slot[1] = (uint32_t)((uint64_t)value >> 32);
}

static uintptr_t ptr_load(const uint32_t *slot) {
    uint64_t v = ((uint64_t)slot[1] << 32) | (uint64_t)slot[0];
    return (uintptr_t)v;
}

static void mem_store(uint32_t *slot, const void *p) { ptr_store(slot, (uintptr_t)p); }
static void *mem_load(const uint32_t *slot) { return (void *)ptr_load(slot); }


/* Strict-aliasing-safe copy of the backend state inside the handle. */
static void ps_load(const mdrv_dma_t *d, mdrv_dma_port_state_t *ps) {
    (void)memcpy(ps, &d->priv[DMA_W_PS], sizeof(*ps));
}
static void ps_store(mdrv_dma_t *d, const mdrv_dma_port_state_t *ps) {
    (void)memcpy(&d->priv[DMA_W_PS], ps, sizeof(*ps));
}

static void hdr_load(const mdrv_dma_t *d, dma_hdr_t *out) { (void)memcpy(out, d->priv, sizeof(*out)); }
static void hdr_store(mdrv_dma_t *d, const dma_hdr_t *h) { (void)memcpy(d->priv, h, sizeof(*h)); }
static uint32_t hdr_state(const dma_hdr_t *h) {
    return (h->words[DMA_W_FLAGS] >> DMA_STATE_SHIFT) & DMA_STATE_MASK;
}

static void hdr_set_state(dma_hdr_t *h, uint32_t state) {
    h->words[DMA_W_FLAGS] = (h->words[DMA_W_FLAGS] & ~(uint32_t)DMA_STATE_MASK) | (state & DMA_STATE_MASK);
}

static void hdr_set_last(dma_hdr_t *h, uint32_t status) {
    h->words[DMA_W_FLAGS] = (h->words[DMA_W_FLAGS] & ~(((uint32_t)DMA_LAST_MASK) << DMA_LAST_SHIFT)) |
                            ((status & DMA_LAST_MASK) << DMA_LAST_SHIFT);
}

static bool hdr_is_init(const dma_hdr_t *h) { return h->words[DMA_W_MAGIC] == DMA_MAGIC; }

static uint32_t width_bytes(uint32_t width) {
    if (width == (uint32_t)MDRV_DMA_WIDTH_16) {
        return 2U;
    }
    if (width == (uint32_t)MDRV_DMA_WIDTH_32) {
        return 4U;
    }
    return 1U;
}

static uint32_t hdr_desc(const dma_hdr_t *h) {
    return h->words[DMA_W_DESC];
}

static uint32_t desc_get(uint32_t desc, uint32_t shift) {
    return (desc >> shift) & DMA_DESC_BYTE_MASK;
}

/* Map a validated (ctrl, channel) to owner-table indices. F1 uses fixed
 * channel 1..7 with slot 0 unused; F4/H7 use stream 0..7. */
static bool owner_slot(mdrv_dma_ctrl_t ctrl, uint8_t channel, uint32_t *out_ci,
                       uint32_t *out_si) {
    uint32_t ci = (uint32_t)ctrl;
    if (ci >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) {
        return false;
    }
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    if ((channel < 1U) || (channel > 7U)) {
        return false;
    }
    *out_si = (uint32_t)channel;
#else
    if (channel > 7U) {
        return false;
    }
    *out_si = (uint32_t)channel;
#endif
    *out_ci = ci;
    return true;
}

static bool slot_from_desc(uint32_t desc, uint32_t *out_ci, uint32_t *out_si) {
    uint32_t ctrl = desc_get(desc, DMA_DESC_CTRL_POS);
    uint32_t ch = desc_get(desc, DMA_DESC_CH_POS);
    return owner_slot((mdrv_dma_ctrl_t)ctrl, (uint8_t)ch, out_ci, out_si);
}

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
    if (!owner_slot(cfg->ctrl, cfg->channel, &ci, &si)) {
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
    ps_store(d, &ps);
    if (st != MDRV_OK) {
        key = mdrv_crit_lock();
        if (mdrv_dma_owners[ci][si] == d) {
            mdrv_dma_owners[ci][si] = NULL;
        }
        mdrv_crit_unlock(key);
        return st;
    }

    h.words[DMA_W_MAGIC] = DMA_MAGIC;
    h.words[DMA_W_FLAGS] = DMA_ST_READY << DMA_STATE_SHIFT;
    h.words[DMA_W_DESC] = ((uint32_t)cfg->ctrl << DMA_DESC_CTRL_POS) |
                          ((uint32_t)cfg->channel << DMA_DESC_CH_POS) |
                          ((uint32_t)cfg->request << DMA_DESC_REQ_POS) |
                          ((uint32_t)cfg->width << DMA_DESC_WIDTH_POS) |
                          ((uint32_t)cfg->priority << DMA_DESC_PRIO_POS) |
                          (cfg->circular ? DMA_CIRC_BIT : 0UL);
    ptr_store(&h.words[DMA_W_CB], (uintptr_t)cfg->cb);
    mem_store(&h.words[DMA_W_CBCTX], cfg->cb_ctx);
    key = mdrv_crit_lock();
    hdr_store(d, &h);
    mdrv_crit_unlock(key);
    return MDRV_OK;
}

/* Abort an active (or stuck) channel. Returns MDRV_OK when the channel is
 * disabled (state READY, or already READY), or MDRV_ERR_TIMEOUT when EN could
 * not be cleared (state STUCK). Emits ABORTED once for an active transfer in
 * task context with the handle interrupts masked. */
static mdrv_status_t dma_abort_flow(mdrv_dma_t *d, bool *was_init) {
    dma_hdr_t h;
    mdrv_dma_cb_t cb = NULL;
    void *ctx = NULL;
    bool active = false;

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
    if (state == DMA_ST_ACTIVE) {
        cb = (mdrv_dma_cb_t)ptr_load(&h.words[DMA_W_XCB]);
        ctx = mem_load(&h.words[DMA_W_XCTX]);
        active = true;
        hdr_set_state(&h, DMA_ST_READY);
        hdr_set_last(&h, (uint32_t)MDRV_ERR_ABORTED);
        hdr_store(d, &h);
    }
    mdrv_crit_unlock(key);

    ps_load(d, &ps);
    mdrv_status_t stop = mdrv_dma_port_stop(&ps, DMA_STOP_TIMEOUT_MS);
    ps_store(d, &ps);
    key = mdrv_crit_lock();
    hdr_load(d, &h);
    if (stop != MDRV_OK) {
        hdr_set_state(&h, DMA_ST_STUCK);
        hdr_set_last(&h, (uint32_t)MDRV_ERR_TIMEOUT);
    } else {
        hdr_set_state(&h, DMA_ST_READY);
    }
    hdr_store(d, &h);
    mdrv_crit_unlock(key);

    if (active && (cb != NULL)) {
        cb(d, MDRV_EVENT_ABORTED, MDRV_ERR_ABORTED, ctx);
    }
    return (stop == MDRV_OK) ? MDRV_OK : stop;
}

mdrv_status_t mdrv_dma_abort(mdrv_dma_t *d) {
    if (d == NULL) {
        return MDRV_ERR_ARG;
    }
    bool was_init = false;
    return dma_abort_flow(d, &was_init);
}

mdrv_status_t mdrv_dma_deinit(mdrv_dma_t *d) {
    if (d == NULL) {
        return MDRV_ERR_ARG;
    }
    dma_hdr_t h;
    bool was_init = false;
    mdrv_status_t st = dma_abort_flow(d, &was_init);
    if (!was_init) {
        return MDRV_OK; /* idempotent on uninitialised storage */
    }
    if (st != MDRV_OK) {
        return st; /* channel still active: keep owner bound, retry later */
    }

    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    uint32_t desc = hdr_desc(&h);
    uint32_t ci = 0U;
    uint32_t si = 0U;
    if (hdr_is_init(&h) && slot_from_desc(desc, &ci, &si) &&
        (mdrv_dma_owners[ci][si] == d)) {
        mdrv_dma_owners[ci][si] = NULL;
    }
    hdr_store(d, &h);
    mdrv_crit_unlock(key);

    mdrv_dma_port_state_t ps;
    ps_load(d, &ps);
    mdrv_dma_port_deinit(&ps);
    ps_store(d, &ps);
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
    mdrv_crit_unlock(key);
    if (!init) {
        return MDRV_ERR_STATE;
    }
    *out_desc = hdr_desc(&h);
    return MDRV_OK;
}

static mdrv_status_t dma_start_gate(mdrv_dma_t *d, const dma_start_req_t *rq) {
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    uint32_t state = hdr_state(&h);
    bool circ = (h.words[DMA_W_FLAGS] & DMA_CIRC_BIT) != 0UL;
    mdrv_crit_unlock(key);
    if (state != DMA_ST_READY) {
        return MDRV_ERR_BUSY;
    }
    if (circ && (rq->dir == MDRV_DMA_MEM2MEM)) {
        return MDRV_ERR_UNSUPPORTED;
    }
    return MDRV_OK;
}

static void dma_start_commit(mdrv_dma_t *d, const dma_start_req_t *rq) {
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    hdr_set_state(&h, DMA_ST_ACTIVE);
    h.words[DMA_W_FLAGS] = (h.words[DMA_W_FLAGS] & ~(3U << DMA_DIR_SHIFT)) |
                           (((uint32_t)rq->dir & 3U) << DMA_DIR_SHIFT);
    h.words[DMA_W_COUNT] = rq->count;
    h.words[DMA_W_PERIPH] = rq->periph_addr;
    mem_store(&h.words[DMA_W_MEM], rq->mem);
    if (rq->override_cb) {
        ptr_store(&h.words[DMA_W_XCB], (uintptr_t)rq->cb);
        mem_store(&h.words[DMA_W_XCTX], rq->ctx);
    } else {
        ptr_store(&h.words[DMA_W_XCB], ptr_load(&h.words[DMA_W_CB]));
        mem_store(&h.words[DMA_W_XCTX], mem_load(&h.words[DMA_W_CBCTX]));
    }
    hdr_store(d, &h);
    mdrv_crit_unlock(key);
}

static mdrv_status_t dma_start_run(mdrv_dma_t *d, const dma_start_req_t *rq) {
    uint32_t desc = 0U;
    mdrv_status_t st = dma_start_check(d, rq, &desc);
    if (st != MDRV_OK) {
        return st;
    }
    st = dma_start_gate(d, rq);
    if (st != MDRV_OK) {
        return st;
    }
    uint32_t width = desc_get(desc, DMA_DESC_WIDTH_POS);
    size_t bytes = (size_t)rq->count * (size_t)width_bytes(width);
    st = mdrv_dma_buf_check(rq->mem, bytes);
    if (st != MDRV_OK) {
        return st;
    }
    if (rq->dir == MDRV_DMA_MEM2PERIPH) {
        mdrv_dma_port_cache_clean(rq->mem, bytes);
    }
    /* Re-check under the lock in case another task started a transfer. */
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    bool ready = (hdr_state(&h) == DMA_ST_READY);
    mdrv_crit_unlock(key);
    if (!ready) {
        return MDRV_ERR_BUSY;
    }
    dma_start_commit(d, rq);
    mdrv_dma_port_state_t ps;
    ps_load(d, &ps);
    st = mdrv_dma_port_start(&ps, rq->dir, rq->mem, rq->periph_addr, rq->count);
    ps_store(d, &ps);
    if (st != MDRV_OK) {
        key = mdrv_crit_lock();
        hdr_load(d, &h);
        if (hdr_state(&h) == DMA_ST_ACTIVE) {
            hdr_set_state(&h, DMA_ST_READY);
        }
        hdr_store(d, &h);
        mdrv_crit_unlock(key);
    }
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
        ps_load(d, &ps);
        mdrv_dma_port_wait_poll(&ps);
        ps_store(d, &ps);
        key = mdrv_crit_lock();
        hdr_load(d, &h);
        uint32_t st_now = hdr_state(&h);
        uint32_t last_now = (h.words[DMA_W_FLAGS] >> DMA_LAST_SHIFT) & DMA_LAST_MASK;
        mdrv_crit_unlock(key);
        if (st_now != DMA_ST_ACTIVE) {
            return (mdrv_status_t)last_now;
        }
        if ((timeout_ms == MDRV_TIMEOUT_FOREVER) ||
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
        uint32_t width = desc_get(hdr_desc(&h), DMA_DESC_WIDTH_POS);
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
    if (!owner_slot(ctrl, channel, &ci, &si)) {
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
    ps_load(d, &ps);
    bool terminal = mdrv_dma_port_irq_ack(&ps, &st);
    ps_store(d, &ps);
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
