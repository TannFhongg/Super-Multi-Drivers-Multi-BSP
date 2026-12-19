/* dma_f4.c - DMA1/DMA2 stream backend for STM32F411 (8 streams x CHSEL).
 *
 * Register accesses go through src/port/common/reg.h with offsets from the
 * CMSIS DMA_TypeDef / DMA_Stream_TypeDef layout (identical layout on H7, but
 * H7 has its own backend for DMAMUX/TRBUFF). Sources:
 *  - RM0383 Rev 4 §9.3.3 (CHSEL stream/channel selection), §9.3.5 (stream
 *    configuration), §9.3.6 (memory-to-memory: DMA2 only; FIFO mode only),
 *    §9.3.12 (FIFO: direct mode vs FIFO mode, 4-word FIFO), §9.3.17
 *    (peripheral/memory increment, MINC/PINC; stream disabled before
 *    reprogramming), §9.5 (registers: LISR/HISR, LIFCR/HIFCR, SxCR, SxNDTR,
 *    SxPAR, SxM0AR, SxFCR).
 *  - ES0287 Rev 6 §2.2.11: DMA2 AHB/APB2 concurrent corruption affects
 *    QUADSPI/FSMC/GPIO-as-destination only; USART/SPI/I2C and SRAM transfers
 *    are unaffected (no driver change).
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "dma/dma_port.h"
#include "mdrv/board.h"
#include "mdrv/caps.h"
#include "mdrv/dma.h"
#include "nvic.h"
#include "port/common/reg.h"
#include "port/common/rcc_periph.h"

_Static_assert(offsetof(DMA_Stream_TypeDef, CR) == 0x00U, "DMA_SxCR offset");
_Static_assert(offsetof(DMA_Stream_TypeDef, NDTR) == 0x04U, "DMA_SxNDTR offset");
_Static_assert(offsetof(DMA_Stream_TypeDef, PAR) == 0x08U, "DMA_SxPAR offset");
_Static_assert(offsetof(DMA_Stream_TypeDef, M0AR) == 0x0CU, "DMA_SxM0AR offset");
_Static_assert(offsetof(DMA_Stream_TypeDef, FCR) == 0x14U, "DMA_SxFCR offset");
_Static_assert(offsetof(DMA_TypeDef, LISR) == 0x00U, "DMA_LISR offset");
_Static_assert(offsetof(DMA_TypeDef, HISR) == 0x04U, "DMA_HISR offset");
_Static_assert(offsetof(DMA_TypeDef, LIFCR) == 0x08U, "DMA_LIFCR offset");
_Static_assert(offsetof(DMA_TypeDef, HIFCR) == 0x0CU, "DMA_HIFCR offset");

enum { PS_MAGIC = 0, PS_CTRL, PS_STREAM, PS_CFG, PS_FLAGS, PS_WORDS_USED };
_Static_assert(PS_WORDS_USED <= MDRV_DMA_PORT_STATE_WORDS, "DMA port state too small");

#define PS_MAGIC_VALUE 0x4634444DU /* "F4DM" */
#define CFG_CIRC_BIT (1U << 0U)
#define CFG_WIDTH_SHIFT 1U
#define CFG_PRIO_SHIFT 3U
#define CFG_CHSEL_SHIFT 5U
#define CFG_WIDTH_MASK 0x3U
#define CFG_PRIO_MASK 0x3U
#define CFG_CHSEL_MASK 0x7U
#define FLAG_STARTED (1U << 0U)
/* A real terminal event was detected in ISR context while EN was still set.
 * The stream is masked and contained; the terminal status is remembered here
 * and delivered once by a later irq_ack() call when EN reads 0 (never before:
 * hardware may still access the borrowed buffer). While deferred, irq_ack()
 * returns false with *out_status = MDRV_ERR_TIMEOUT for the portable deferred
 * service to retry. */
#define FLAG_PENDING_TC (1U << 1U)
#define FLAG_PENDING_ERR (1U << 2U)
#define FLAG_PENDING_MASK (FLAG_PENDING_TC | FLAG_PENDING_ERR)

/* Short bounded internal wait for EN=0 before init/start reprogramming. */
#define DMA_EN_CLEAR_TIMEOUT_MS 10U
/* Hard poll cap so a frozen tick hook (SysTick not started yet, or a host
 * fake without auto-step) can never turn the internal wait into a hang. */
#define DMA_EN_WAIT_POLL_LIMIT 10000UL

/* Per-stream flag positions within LISR/HISR and LIFCR/HIFCR (RM0383 §9.5.1-4):
 * streams 0..3 in LISR/LIFCR at shifts 0, 6, 16, 22; streams 4..7 in
 * HISR/HIFCR at the same shifts relative to stream 4. */
static uint32_t stream_shift(uint32_t s) {
    switch (s & 3U) {
    case 0U:
        return 0U;
    case 1U:
        return 6U;
    case 2U:
        return 16U;
    default:
        return 22U;
    }
}

#define FLAG_FEIF  (1U << 0U)
#define FLAG_DMEIF (1U << 2U)
#define FLAG_TEIF  (1U << 3U)
#define FLAG_HTIF  (1U << 4U)
#define FLAG_TCIF  (1U << 5U)
#define FLAG_ALL   (FLAG_FEIF | FLAG_DMEIF | FLAG_TEIF | FLAG_HTIF | FLAG_TCIF)
#define FLAG_CLEAR_ALL (FLAG_FEIF | FLAG_DMEIF | FLAG_TEIF | FLAG_HTIF | FLAG_TCIF)

static uintptr_t ctrl_base(uint32_t ci) {
    return (ci == 0U) ? (uintptr_t)DMA1_BASE : (uintptr_t)DMA2_BASE;
}

static volatile uint32_t *ctrl_reg(uint32_t ci, size_t off) {
    return (volatile uint32_t *)(ctrl_base(ci) + (uintptr_t)off);
}

static uintptr_t stream_base(uint32_t ci, uint32_t s) {
    /* CMSIS: DMAx_Stream0_BASE = DMAx_BASE + 0x010, stride 0x18 (RM0383 §9.5.5). */
    return ctrl_base(ci) + 0x10U + ((uintptr_t)s * 0x18U);
}

static volatile uint32_t *st_reg(uint32_t ci, uint32_t s, size_t off) {
    return (volatile uint32_t *)(stream_base(ci, s) + (uintptr_t)off);
}

static const uint8_t k_dma1_irqn[8] = {
    (uint8_t)DMA1_Stream0_IRQn, (uint8_t)DMA1_Stream1_IRQn, (uint8_t)DMA1_Stream2_IRQn,
    (uint8_t)DMA1_Stream3_IRQn, (uint8_t)DMA1_Stream4_IRQn, (uint8_t)DMA1_Stream5_IRQn,
    (uint8_t)DMA1_Stream6_IRQn, (uint8_t)DMA1_Stream7_IRQn,
};
static const uint8_t k_dma2_irqn[8] = {
    (uint8_t)DMA2_Stream0_IRQn, (uint8_t)DMA2_Stream1_IRQn, (uint8_t)DMA2_Stream2_IRQn,
    (uint8_t)DMA2_Stream3_IRQn, (uint8_t)DMA2_Stream4_IRQn, (uint8_t)DMA2_Stream5_IRQn,
    (uint8_t)DMA2_Stream6_IRQn, (uint8_t)DMA2_Stream7_IRQn,
};

static uint32_t stream_irqn(uint32_t ci, uint32_t s) {
    return (uint32_t)((ci == 0U) ? k_dma1_irqn[s] : k_dma2_irqn[s]);
}

static bool ps_decode(const mdrv_dma_port_state_t *ps, uint32_t *ci, uint32_t *s) {
    if ((ps == NULL) || (ps->words[PS_MAGIC] != PS_MAGIC_VALUE)) {
        return false;
    }
    uint32_t c = ps->words[PS_CTRL];
    uint32_t st = ps->words[PS_STREAM];
    if ((c >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) || (st > 7U)) {
        return false;
    }
    *ci = c;
    *s = st;
    return true;
}

static uint32_t cfg_width(uint32_t cfg) {
    return (cfg >> CFG_WIDTH_SHIFT) & CFG_WIDTH_MASK;
}

static uint32_t width_bytes(uint32_t width) {
    if (width == (uint32_t)MDRV_DMA_WIDTH_16) {
        return 2U;
    }
    if (width == (uint32_t)MDRV_DMA_WIDTH_32) {
        return 4U;
    }
    return 1U;
}

static volatile uint32_t *status_reg(uint32_t ci, uint32_t s) {
    return ctrl_reg(ci, (s < 4U) ? offsetof(DMA_TypeDef, LISR) : offsetof(DMA_TypeDef, HISR));
}

static volatile uint32_t *clear_reg(uint32_t ci, uint32_t s) {
    return ctrl_reg(ci, (s < 4U) ? offsetof(DMA_TypeDef, LIFCR) : offsetof(DMA_TypeDef, HIFCR));
}

static void clear_stream_flags(uint32_t ci, uint32_t s) {
    reg_write32(clear_reg(ci, s), FLAG_CLEAR_ALL << stream_shift(s));
}

static void mask_irq(uint32_t ci, uint32_t s) {
    nvic_disable_irq(stream_irqn(ci, s));
    nvic_clear_pending(stream_irqn(ci, s));
}

static rcc_periph_t rcc_for_ctrl(uint32_t ci) {
    return (ci == 0U) ? RCC_PERIPH_DMA1 : RCC_PERIPH_DMA2;
}

/* RM0383 §9.3.17: a stream must be disabled (EN read as 0) before it is
 * reprogrammed. Clear EN and wait until it reads 0, bounded by timeout_ms and
 * by a hard poll cap (see DMA_EN_WAIT_POLL_LIMIT). Returns 1 when EN read 0
 * (or timeout_ms == 0 and the single check already saw EN=0), 0 on timeout. */
static uint8_t disable_stream_bounded(uint32_t ci, uint32_t s, uint32_t timeout_ms) {
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    reg_clear_bits32(cr, DMA_SxCR_EN);
    uint32_t start = board_tick_ms();
    for (uint32_t i = 0U; i < DMA_EN_WAIT_POLL_LIMIT; i++) {
        if ((reg_read32(cr) & DMA_SxCR_EN) == 0U) {
            return 1U;
        }
        if ((uint32_t)(board_tick_ms() - start) >= timeout_ms) {
            return 0U;
        }
    }
    return 0U;
}

/* RM0383 §9.5.10: DMDIS=0 enables direct mode, DMDIS=1 enables FIFO mode.
 * FTH=01 (half full) matches the reset value and is kept in both modes.
 * Peripheral transfers use direct mode; direct mode is forbidden for MEM2MEM
 * (RM0383 §9.3.6), which uses FIFO mode. */
static uint32_t fcr_value(bool mem2mem) {
    uint32_t value = (uint32_t)DMA_SxFCR_FTH_0;
    if (mem2mem) {
        value |= (uint32_t)DMA_SxFCR_DMDIS;
    }
    return value;
}

mdrv_status_t mdrv_dma_port_validate(const mdrv_dma_config_t *cfg) {
    if (cfg == NULL) {
        return MDRV_ERR_ARG;
    }
    if ((uint32_t)cfg->ctrl >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) {
        return MDRV_ERR_ARG;
    }
    if ((cfg->channel > 7U) || (cfg->request > 7U)) {
        return MDRV_ERR_ARG;
    }
    if (((uint32_t)cfg->width > (uint32_t)MDRV_DMA_WIDTH_32) ||
        ((uint32_t)cfg->priority > (uint32_t)MDRV_DMA_PRIO_VERY_HIGH)) {
        return MDRV_ERR_ARG;
    }
    return MDRV_OK;
}

mdrv_status_t mdrv_dma_port_init(mdrv_dma_port_state_t *ps, const mdrv_dma_config_t *cfg) {
    if ((ps == NULL) || (cfg == NULL)) {
        return MDRV_ERR_ARG;
    }
    mdrv_status_t st = mdrv_dma_port_validate(cfg);
    if (st != MDRV_OK) {
        return st;
    }
    uint32_t ci = (uint32_t)cfg->ctrl;
    uint32_t s = cfg->channel;
    if (!rcc_periph_enable(rcc_for_ctrl(ci))) {
        return MDRV_ERR_UNSUPPORTED;
    }
    mask_irq(ci, s);
    /* RM0383 §9.3.17: await EN=0 bounded before touching the stream. If EN
     * does not clear, leave the stream untouched (do not program it) and
     * report TIMEOUT; the portable core rolls back only its own claim. */
    if (disable_stream_bounded(ci, s, DMA_EN_CLEAR_TIMEOUT_MS) == 0U) {
        return MDRV_ERR_TIMEOUT;
    }
    clear_stream_flags(ci, s);
    /* Peripheral transfers default to direct mode (DMDIS=0, FTH=01); MEM2MEM
     * switches to FIFO mode (DMDIS=1) in mdrv_dma_port_start(). */
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, FCR)), fcr_value(false));
    /* RM0383 §9.3.3: program the static CHSEL selection without enabling the
     * stream. */
    uint32_t chsel = ((uint32_t)cfg->request & CFG_CHSEL_MASK) << DMA_SxCR_CHSEL_Pos;
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), chsel);
    (void)memset(ps, 0, sizeof(*ps));
    ps->words[PS_MAGIC] = PS_MAGIC_VALUE;
    ps->words[PS_CTRL] = ci;
    ps->words[PS_STREAM] = s;
    ps->words[PS_CFG] = (cfg->circular ? CFG_CIRC_BIT : 0U) |
                        (((uint32_t)cfg->width & CFG_WIDTH_MASK) << CFG_WIDTH_SHIFT) |
                        (((uint32_t)cfg->priority & CFG_PRIO_MASK) << CFG_PRIO_SHIFT) |
                        (((uint32_t)cfg->request & CFG_CHSEL_MASK) << CFG_CHSEL_SHIFT);
    ps->words[PS_FLAGS] = 0U;
    return MDRV_OK;
}

void mdrv_dma_port_deinit(mdrv_dma_port_state_t *ps) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (ps_decode(ps, &ci, &s)) {
        mask_irq(ci, s);
        /* Best-effort bounded disable. Never reset or gate the shared
         * controller clock here (another stream may still be owned); only
         * rewrite the stream configuration once EN reads 0 (RM0383 §9.3.17). */
        if (disable_stream_bounded(ci, s, DMA_EN_CLEAR_TIMEOUT_MS) != 0U) {
            reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), 0U);
        }
        clear_stream_flags(ci, s);
    }
    if (ps != NULL) {
        (void)memset(ps, 0, sizeof(*ps));
    }
}

/* Gate the shared controller bus clock off. Called by the portable core only
 * when the last owner of controller `ctrl_index` has been released (successful
 * deinit or failed-init rollback of its own claim). */
void mdrv_dma_port_clock_release(uint32_t ctrl_index) {
    if (ctrl_index >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) {
        return;
    }
    (void)rcc_periph_disable(rcc_for_ctrl(ctrl_index));
}

static uint32_t cr_value(uint32_t cfg, mdrv_dma_dir_t dir, bool circular) {
    uint32_t w = cfg_width(cfg);
    uint32_t chsel = (cfg >> CFG_CHSEL_SHIFT) & CFG_CHSEL_MASK;
    uint32_t prio = (cfg >> CFG_PRIO_SHIFT) & CFG_PRIO_MASK;
    uint32_t value = ((chsel << DMA_SxCR_CHSEL_Pos) | (prio << DMA_SxCR_PL_Pos) |
                      (w << DMA_SxCR_PSIZE_Pos) | (w << DMA_SxCR_MSIZE_Pos) |
                      DMA_SxCR_MINC | DMA_SxCR_TCIE | DMA_SxCR_TEIE | DMA_SxCR_DMEIE);
    if (dir == MDRV_DMA_MEM2PERIPH) {
        /* RM0383 §9.5.5 DIR: 01 = memory-to-peripheral. */
        value |= DMA_SxCR_DIR_0;
    } else if (dir == MDRV_DMA_MEM2MEM) {
        /* DIR: 10 = memory-to-memory; PINC increments the source (PAR). */
        value |= DMA_SxCR_DIR_1 | DMA_SxCR_PINC;
    } else {
        /* PERIPH2MEM: DIR = 00. */
    }
    return circular ? (value | DMA_SxCR_CIRC) : value;
}

/* Argument checks before any register access (ARG precedence over
 * UNSUPPORTED). Alignment of memory and peripheral addresses follows the
 * configured item width (RM0383 §9.3.17 transfer width). */
static mdrv_status_t start_args_check(uint32_t cfg, const void *mem, uint32_t periph_addr,
                                      uint32_t count) {
    if ((mem == NULL) || (count == 0U) || (count > 0xFFFFU)) {
        return MDRV_ERR_ARG;
    }
    uint32_t wb = width_bytes(cfg_width(cfg));
    if ((((uintptr_t)mem % wb) != 0U) || ((periph_addr % wb) != 0U)) {
        return MDRV_ERR_ARG;
    }
    return MDRV_OK;
}

/* Direction and mode restrictions before any register access. */
static mdrv_status_t start_mode_check(uint32_t cfg, mdrv_dma_dir_t dir, uint32_t ci) {
    if ((uint32_t)dir > (uint32_t)MDRV_DMA_MEM2MEM) {
        return MDRV_ERR_ARG;
    }
    if (dir != MDRV_DMA_MEM2MEM) {
        return MDRV_OK;
    }
    if ((cfg & CFG_CIRC_BIT) != 0U) {
        /* RM0383 §9.3.6: memory-to-memory is not allowed in circular mode. */
        return MDRV_ERR_UNSUPPORTED;
    }
    if (ci == 0U) {
        /* RM0383 §9.3.6: only the DMA2 controller supports memory-to-memory
         * transfers (DMA1 has no AHB peripheral port to the bus matrix). */
        return MDRV_ERR_UNSUPPORTED;
    }
    return MDRV_OK;
}

mdrv_status_t mdrv_dma_port_start(mdrv_dma_port_state_t *ps, mdrv_dma_dir_t dir,
                                  const void *mem, uint32_t periph_addr, uint32_t count) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (!ps_decode(ps, &ci, &s)) {
        return MDRV_ERR_ARG;
    }
    uint32_t cfg = ps->words[PS_CFG];
    mdrv_status_t chk = start_args_check(cfg, mem, periph_addr, count);
    if (chk != MDRV_OK) {
        return chk;
    }
    chk = start_mode_check(cfg, dir, ci);
    if (chk != MDRV_OK) {
        return chk;
    }
    bool mem2mem = (dir == MDRV_DMA_MEM2MEM);
    /* RM0383 §9.3.17: await EN=0 bounded before reprogramming. On timeout the
     * stream is left untouched (still active/stuck) and TIMEOUT is returned. */
    if (disable_stream_bounded(ci, s, DMA_EN_CLEAR_TIMEOUT_MS) == 0U) {
        return MDRV_ERR_TIMEOUT;
    }
    bool circular = (cfg & CFG_CIRC_BIT) != 0U;
    clear_stream_flags(ci, s);
    /* RM0383 §9.3.6 / §9.5.10: direct mode for peripheral transfers, FIFO mode
     * for MEM2MEM (direct mode is forbidden in MEM2MEM). */
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, FCR)), fcr_value(mem2mem));
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, PAR)), periph_addr);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, M0AR)), (uint32_t)(uintptr_t)mem);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, NDTR)), count);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)),
                cr_value(cfg, dir, circular));
    nvic_enable_irq(stream_irqn(ci, s));
    ps->words[PS_FLAGS] = FLAG_STARTED;
    reg_set_bits32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), DMA_SxCR_EN);
    return MDRV_OK;
}

void mdrv_dma_port_irq_disable(mdrv_dma_port_state_t *ps) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (ps_decode(ps, &ci, &s)) {
        mask_irq(ci, s);
        /* Abort/deinit cancels a deferred terminal event; stop() clears the
         * hardware flags/EN and reuse resets the marker on start. */
        ps->words[PS_FLAGS] &= ~FLAG_PENDING_MASK;
    }
}

mdrv_status_t mdrv_dma_port_stop(mdrv_dma_port_state_t *ps, uint32_t timeout_ms) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (!ps_decode(ps, &ci, &s)) {
        return MDRV_OK;
    }
    mask_irq(ci, s);
    /* RM0383 §9.3.17: clear EN, then wait until EN reads 0 before clearing
     * flags and reusing the stream. On timeout the NVIC line stays masked and
     * flags are still cleared best effort; the caller must not reuse the
     * stream. */
    uint8_t cleared = disable_stream_bounded(ci, s, timeout_ms);
    clear_stream_flags(ci, s);
    ps->words[PS_FLAGS] &= ~FLAG_PENDING_MASK;
    return (cleared != 0U) ? MDRV_OK : MDRV_ERR_TIMEOUT;
}

/* Deferred terminal status: TE/DME/FE always take priority over TC, whether
 * recorded when the event was deferred or still visible in hardware. */
static mdrv_status_t pending_status(uint32_t pending, uint32_t flags) {
    if (((pending & FLAG_PENDING_ERR) != 0U) ||
        ((flags & (FLAG_TEIF | FLAG_DMEIF | FLAG_FEIF)) != 0U)) {
        return MDRV_ERR_DMA;
    }
    return MDRV_OK;
}

/* ISR-safe terminal commit: mask the NVIC line, clear EN and flags, and report
 * the terminal event only when EN reads 0 (RM0383 §9.3.17: hardware may still
 * access the buffer while EN=1). If EN is still 1, remember the terminal
 * status in *ps and signal the deferral through *out_status so the portable
 * deferred service retries later; never wait in ISR context. */
static bool terminal_commit(mdrv_dma_port_state_t *ps, uint32_t ci, uint32_t s,
                            mdrv_status_t status, mdrv_status_t *out_status) {
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    mask_irq(ci, s);
    reg_clear_bits32(cr, DMA_SxCR_EN);
    clear_stream_flags(ci, s);
    ps->words[PS_FLAGS] &= ~FLAG_PENDING_MASK;
    if ((reg_read32(cr) & DMA_SxCR_EN) == 0U) {
        *out_status = status;
        return true;
    }
    ps->words[PS_FLAGS] |= (status == MDRV_OK) ? FLAG_PENDING_TC : FLAG_PENDING_ERR;
    *out_status = MDRV_ERR_TIMEOUT;
    return false;
}

/* Retry a deferred terminal event. While EN still reads 1 only EN is observed
 * (no NVIC or flag writes, so repeated retries cannot storm the NVIC); once
 * EN reads 0 the remembered status is delivered exactly once, with hardware
 * TE/DME/FE flags still taking priority over TC. */
static bool deferred_commit(mdrv_dma_port_state_t *ps, uint32_t ci, uint32_t s,
                            uint32_t pending, mdrv_status_t *out_status) {
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    if ((reg_read32(cr) & DMA_SxCR_EN) != 0U) {
        *out_status = MDRV_ERR_TIMEOUT;
        return false;
    }
    uint32_t shift = stream_shift(s);
    uint32_t flags = (reg_read32(status_reg(ci, s)) >> shift) & 0x3FU;
    mdrv_status_t st = pending_status(pending, flags);
    clear_stream_flags(ci, s);
    ps->words[PS_FLAGS] &= ~FLAG_PENDING_MASK;
    *out_status = st;
    return true;
}

bool mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if ((out_status == NULL) || !ps_decode(ps, &ci, &s)) {
        return false;
    }
    uint32_t pending = ps->words[PS_FLAGS] & FLAG_PENDING_MASK;
    if (pending != 0U) {
        return deferred_commit(ps, ci, s, pending, out_status);
    }
    uint32_t shift = stream_shift(s);
    uint32_t flags = (reg_read32(status_reg(ci, s)) >> shift) & 0x3FU;
    if ((flags & (FLAG_TEIF | FLAG_DMEIF | FLAG_FEIF)) != 0U) {
        return terminal_commit(ps, ci, s, MDRV_ERR_DMA, out_status);
    }
    if ((flags & FLAG_TCIF) == 0U) {
        if ((flags & FLAG_HTIF) != 0U) {
            reg_write32(clear_reg(ci, s), FLAG_HTIF << shift);
        }
        return false;
    }
    if ((ps->words[PS_CFG] & CFG_CIRC_BIT) != 0U) {
        /* Circular wrap: hardware reloads NDTR and keeps EN=1; clear TC/HT
         * and stay active (dma.h circular RX repeats on wrap). */
        clear_stream_flags(ci, s);
        return false;
    }
    /* Non-circular TC: complete only once EN reads 0; never signal buffer
     * reuse while hardware may still access it. */
    return terminal_commit(ps, ci, s, MDRV_OK, out_status);
}

void mdrv_dma_port_wait_poll(mdrv_dma_port_state_t *ps) {
    (void)ps;
}

void mdrv_dma_port_cache_clean(const void *addr, size_t len) {
    /* Cortex-M4 (F411) has no D-cache. */
    (void)addr;
    (void)len;
}

void mdrv_dma_port_cache_invalidate(const void *addr, size_t len) {
    /* Cortex-M4 (F411) has no D-cache. */
    (void)addr;
    (void)len;
}
