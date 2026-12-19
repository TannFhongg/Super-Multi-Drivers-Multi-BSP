#ifndef MDRV_FAKE_DMA_PORT_H
#define MDRV_FAKE_DMA_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dma_port.h"
#include "fake_port_common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_FAKE_DMA_CTRL_MAX   2U
#define MDRV_FAKE_DMA_CH_SLOTS   8U
#define MDRV_FAKE_DMA_FILL_CAP   128U

typedef enum {
    MDRV_FAKE_DMA_EV_NONE = 0,  /* No terminal event (spurious IRQ) */
    MDRV_FAKE_DMA_EV_TC = 1,    /* Transfer complete (non-terminal wrap if circular) */
    MDRV_FAKE_DMA_EV_ERROR = 2  /* Transfer error (TE/DME/FE -> terminal MDRV_ERR_DMA) */
} mdrv_fake_dma_event_kind_t;

typedef struct {
    uint32_t validate_calls;
    uint32_t init_calls;
    uint32_t deinit_calls;
    uint32_t start_calls;
    uint32_t stop_calls;
    uint32_t irq_disable_calls;
    uint32_t irq_ack_calls;
    uint32_t wait_poll_calls;
    uint32_t cache_clean_calls;
    uint32_t cache_invalidate_calls;
    uint32_t irq_raise_count;
    uint32_t spurious_irq_count;
    uint32_t wrap_count;
    uint32_t rearm_count;

    bool initialized;
    bool active;
    bool irq_enabled;
    bool en_stuck;
    bool circular;
    bool has_pending_event;
    mdrv_fake_dma_event_kind_t pending_event;

    uint32_t ctrl;
    uint8_t channel;
    uint8_t request;
    mdrv_dma_width_t width;
    mdrv_dma_prio_t priority;
    mdrv_dma_dir_t last_dir;
    const void *last_mem;
    uint32_t last_periph_addr;
    uint32_t last_count;
    uint32_t last_stop_timeout_ms;
    const void *last_cache_addr;
    size_t last_cache_len;
    uint32_t last_irq_ctrl;
    uint8_t last_irq_channel;
} mdrv_fake_dma_stats_t;

void mdrv_fake_dma_reset(void);
void mdrv_fake_dma_get_stats(mdrv_fake_dma_stats_t *out);
bool mdrv_fake_dma_get_slot_stats(uint32_t ctrl, uint8_t raw_ch, mdrv_fake_dma_stats_t *out);

bool mdrv_fake_dma_push_init_status(mdrv_status_t st);
bool mdrv_fake_dma_push_start_status(mdrv_status_t st);
bool mdrv_fake_dma_push_stop_status(mdrv_status_t st);

void mdrv_fake_dma_set_en_stuck(uint32_t ctrl, uint8_t raw_ch, bool stuck);
void mdrv_fake_dma_set_stop_delay_ms(uint32_t ctrl, uint8_t raw_ch, uint32_t delay_ms);
bool mdrv_fake_dma_set_rx_fill(uint32_t ctrl, uint8_t raw_ch, const uint8_t *data, size_t len);

bool mdrv_fake_dma_queue_event(uint32_t ctrl, uint8_t raw_ch, mdrv_fake_dma_event_kind_t ev);
bool mdrv_fake_dma_script_wait_event(uint32_t ctrl, uint8_t raw_ch, uint32_t poll_delay,
                                     mdrv_fake_dma_event_kind_t ev, uint32_t tick_step_ms);
bool mdrv_fake_dma_trigger_irq(uint32_t ctrl, uint8_t raw_ch, mdrv_fake_dma_event_kind_t ev);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_FAKE_DMA_PORT_H */
