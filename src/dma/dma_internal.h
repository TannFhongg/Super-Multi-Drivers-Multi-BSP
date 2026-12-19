/* dma_internal.h — private handle-layout helpers for src/dma/dma.c.
 * Not a port contract; included only by dma.c. Keep functions small (the
 * complexity checker scans headers too). */
#ifndef MDRV_DMA_INTERNAL_H
#define MDRV_DMA_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mdrv/caps.h"
#include "mdrv/dma.h"
#include "mdrv/types.h"
#include "core/crit.h"
#include "core/dma_transfer.h"
#include "core/irq_bindings.h"
#include "dma_port.h"
#include "mdrv/board.h"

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
/* Distinct field masks: ctrl 3 bits (0..7), channel 3 bits (F1 1..7, F4/H7
 * 0..7), request 8 bits (F4 0..7, H7 0..115), width 2 bits, priority 2 bits.
 * Channel/request values are never truncated by a narrower field. */
#define DMA_DESC_CTRL_MASK  0x7UL
#define DMA_DESC_CH_MASK    0x1FUL
#define DMA_DESC_REQ_MASK   0xFFUL
#define DMA_DESC_WIDTH_MASK 0x3UL
#define DMA_DESC_PRIO_MASK  0x3UL

#define DMA_STOP_TIMEOUT_MS 10U

enum { DMA_ST_UNINIT = 0, DMA_ST_READY = 1, DMA_ST_ACTIVE = 2, DMA_ST_STUCK = 3 };

typedef struct {
    uint32_t words[DMA_W_HEADER_WORDS];
} dma_hdr_t;

static inline void ptr_store(uint32_t *slot, uintptr_t value) {
    slot[0] = (uint32_t)(value & 0xFFFFFFFFUL);
    slot[1] = (uint32_t)((uint64_t)value >> 32);
}

static inline uintptr_t ptr_load(const uint32_t *slot) {
    uint64_t v = ((uint64_t)slot[1] << 32) | (uint64_t)slot[0];
    return (uintptr_t)v;
}

static inline void mem_store(uint32_t *slot, const void *p) {
    ptr_store(slot, (uintptr_t)p);
}

static inline void *mem_load(const uint32_t *slot) {
    return (void *)ptr_load(slot);
}

static inline void hdr_load(const mdrv_dma_t *d, dma_hdr_t *out) {
    (void)memcpy(out, d->priv, sizeof(*out));
}

static inline void hdr_store(mdrv_dma_t *d, const dma_hdr_t *h) {
    (void)memcpy(d->priv, h, sizeof(*h));
}

static inline uint32_t hdr_state(const dma_hdr_t *h) {
    return (h->words[DMA_W_FLAGS] >> DMA_STATE_SHIFT) & DMA_STATE_MASK;
}

static inline void hdr_set_state(dma_hdr_t *h, uint32_t state) {
    h->words[DMA_W_FLAGS] = (h->words[DMA_W_FLAGS] & ~(uint32_t)DMA_STATE_MASK) |
                            (state & DMA_STATE_MASK);
}

static inline void hdr_set_last(dma_hdr_t *h, uint32_t status) {
    h->words[DMA_W_FLAGS] =
        (h->words[DMA_W_FLAGS] & ~(((uint32_t)DMA_LAST_MASK) << DMA_LAST_SHIFT)) |
        ((status & DMA_LAST_MASK) << DMA_LAST_SHIFT);
}

static inline bool hdr_is_init(const dma_hdr_t *h) {
    return h->words[DMA_W_MAGIC] == DMA_MAGIC;
}

static inline uint32_t width_bytes(uint32_t width) {
    if (width == (uint32_t)MDRV_DMA_WIDTH_16) {
        return 2U;
    }
    if (width == (uint32_t)MDRV_DMA_WIDTH_32) {
        return 4U;
    }
    return 1U;
}

static inline uint32_t hdr_desc(const dma_hdr_t *h) {
    return h->words[DMA_W_DESC];
}

static inline uint32_t desc_field(uint32_t desc, uint32_t shift, uint32_t mask) {
    return (desc >> shift) & mask;
}

static inline uint32_t desc_ctrl(uint32_t desc) {
    return desc_field(desc, DMA_DESC_CTRL_POS, DMA_DESC_CTRL_MASK);
}

static inline uint32_t desc_ch(uint32_t desc) {
    return desc_field(desc, DMA_DESC_CH_POS, DMA_DESC_CH_MASK);
}

static inline uint32_t desc_req(uint32_t desc) {
    return desc_field(desc, DMA_DESC_REQ_POS, DMA_DESC_REQ_MASK);
}

/* Width occupies bits 24..25; priority occupies bits 26..27 and must never
 * leak into the width decode. */
static inline uint32_t desc_width(uint32_t desc) {
    return desc_field(desc, DMA_DESC_WIDTH_POS, DMA_DESC_WIDTH_MASK);
}

static inline uint32_t desc_prio(uint32_t desc) {
    return desc_field(desc, DMA_DESC_PRIO_POS, DMA_DESC_PRIO_MASK);
}

static inline void ps_load(const mdrv_dma_t *d, mdrv_dma_port_state_t *ps) {
    (void)memcpy(ps, &d->priv[DMA_W_PS], sizeof(*ps));
}
static inline void ps_store(mdrv_dma_t *d, const mdrv_dma_port_state_t *ps) {
    (void)memcpy(&d->priv[DMA_W_PS], ps, sizeof(*ps));
}

static inline bool dma_owner_slot(mdrv_dma_ctrl_t ctrl, uint8_t channel, uint32_t *out_ci,
                                  uint32_t *out_si) {
    uint32_t ci = (uint32_t)ctrl;
    if (ci >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) {
        return false;
    }
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    if ((channel < 1U) || (channel > 7U)) {
        return false;
    }
#else
    if (channel > 7U) {
        return false;
    }
#endif
    *out_ci = ci;
    *out_si = (uint32_t)channel;
    return true;
}

static inline bool dma_slot_from_desc(uint32_t desc, uint32_t *out_ci, uint32_t *out_si) {
    return dma_owner_slot((mdrv_dma_ctrl_t)desc_ctrl(desc), (uint8_t)desc_ch(desc), out_ci,
                          out_si);
}

/* Clear this handle's owner slot and gate the shared controller bus clock
 * only if no other slot of that controller is still owned (used by successful
 * deinit after quiescence and by failed-init rollback of the slot this call
 * took). */
static inline void dma_release_claim_if_last(mdrv_dma_t *d, uint32_t ci, uint32_t si) {
    bool last = true;
    mdrv_crit_key_t key = mdrv_crit_lock();
    if (mdrv_dma_owners[ci][si] == d) {
        mdrv_dma_owners[ci][si] = NULL;
    }
    for (uint32_t i = 0U; i < 8U; i++) {
        if ((i != si) && (mdrv_dma_owners[ci][i] != NULL)) {
            last = false;
            break;
        }
    }
    if (last) {
        /* Non-blocking RCC write under the same lock as the slot clear so a
         * concurrent init cannot claim the slot between the last-owner check
         * and gating the shared controller clock (init re-enables the clock
         * after claiming). */
        mdrv_dma_port_clock_release(ci);
    }
    mdrv_crit_unlock(key);
}

/* Settle the handle after mdrv_dma_port_start() returned. Successful starts
 * preserve the backend state changes (e.g. FLAG_STARTED) unless an IRQ
 * already completed the transfer; non-timeout rejections restore the
 * pre-start handle byte-for-byte while still ACTIVE; EN-timeout keeps the
 * handle claimed and STUCK. */
static void dma_start_settle(mdrv_dma_t *d, mdrv_status_t st, const dma_hdr_t *before,
                             const mdrv_dma_port_state_t *ps,
                             const mdrv_dma_port_state_t *ps_before) {
    dma_hdr_t h;
    mdrv_crit_key_t key = mdrv_crit_lock();
    hdr_load(d, &h);
    uint32_t now = hdr_state(&h);
    if (st == MDRV_OK) {
        if (now == DMA_ST_ACTIVE) {
            ps_store(d, ps);
        }
    } else if (st == MDRV_ERR_TIMEOUT) {
        if (now == DMA_ST_ACTIVE) {
            hdr_set_state(&h, DMA_ST_STUCK);
            now = DMA_ST_STUCK;
        }
        if (now == DMA_ST_STUCK) {
            ps_store(d, ps);
        }
        hdr_set_last(&h, (uint32_t)MDRV_ERR_TIMEOUT);
        hdr_store(d, &h);
    } else if (now == DMA_ST_ACTIVE) {
        /* Restore the pre-start handle byte-for-byte; if an IRQ already
         * moved the handle out of ACTIVE, its newer state is kept. */
        hdr_store(d, before);
        ps_store(d, ps_before);
    }
    mdrv_crit_unlock(key);
}

#endif /* MDRV_DMA_INTERNAL_H */
