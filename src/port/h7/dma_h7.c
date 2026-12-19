/* dma_h7.c - DMA1/DMA2 stream backend for STM32H743 with DMAMUX1.
 *
 * The stream register layout matches F4 (LISR/HISR/LIFCR/HIFCR, SxCR, SxNDTR,
 * SxPAR, SxM0AR, SxFCR). Differences from F4:
 *  - Stream request selection is done by DMAMUX1_CxCR (x = 0..7 for DMA1,
 *    8..15 for DMA2): DMAREQ_ID[6:0] = cfg.request (RM0433 §17.3.2,
 *    Table 124; 0 = no request for MEM2MEM, valid lines 1..115).
 *  - There is no SxCR.CHSEL field; DMAMUX1 is clocked with DMA1EN/DMA2EN
 *    (RM0433 §8.7.41).
 *  - ES0392 Rev 16 §2.20.4 (USART DMA stream lock, Rev X/T/V/4/5/6): bit 20
 *    of DMA_SxCR (reserved "alternative peripheral DMA channel protocol",
 *    CMSIS name DMA_SxCR_TRBUFF) must be set on streams serving a USART/UART
 *    request line (DMAMUX1 lines 41-46, 63-66, 71-72, 79-82; RM0433 Table 124).
 *  - Buffer checks/cache maintenance are delegated to board_dma_addr_ok and
 *    cache.h through mdrv_dma_buf_check/mdrv_dma_cache_*; DTCM/ITCM are
 *    unreachable by DMA1/2 (RM0433 §2.1.6) and rejected by the board hook.
 *
 * Sources: RM0433 Rev 9 §15.3 (DMA), §15.5 (registers), §17.3.2 Table 124
 * (DMAMUX1), §17.6.1 (DMAMUX_CxCR), §2.1.6 and Table 3 (memory reachability),
 * §2.4 (D2 domain SRAM), ES0392 Rev 16 §2.20.4.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "dma/dma_port.h"
#include "mdrv/board.h"
#include "mdrv/caps.h"
#include "mdrv/dma.h"
#include "cache.h"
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

#define PS_MAGIC_VALUE 0x4837444DU /* "H7DM" */
#define CFG_CIRC_BIT (1UL << 0U)
#define CFG_WIDTH_SHIFT 1U
#define CFG_PRIO_SHIFT 3U
#define CFG_REQ_SHIFT 5U
#define CFG_WIDTH_MASK 0x3UL
#define CFG_PRIO_MASK 0x3UL
#define CFG_REQ_MASK 0x7FUL
#define FLAG_STARTED (1UL << 0U)
/* A terminal event was detected in ISR context but EN had not yet cleared.
 * The stream is contained: the NVIC line is masked and the hardware terminal
 * flag is left set so the level line stays asserted without storming the CPU.
 * The terminal status is remembered in *ps; once EN is observed 0 the line is
 * re-armed so the real vector delivers the terminal event exactly once, or a
 * bounded task stop/abort supersedes it. */
#define FLAG_PENDING_TC (1UL << 1U)
#define FLAG_PENDING_ERR (1UL << 2U)
#define FLAG_PENDING_MASK (FLAG_PENDING_TC | FLAG_PENDING_ERR)

/* Short bounded internal wait for EN=0 before init/start reprogramming. */
#define DMA_EN_CLEAR_TIMEOUT_MS 10U

#define FLAG_FEIF  (1UL << 0U)
#define FLAG_DMEIF (1UL << 2U)
#define FLAG_TEIF  (1UL << 3U)
#define FLAG_HTIF  (1UL << 4U)
#define FLAG_TCIF  (1UL << 5U)
#define FLAG_CLEAR_ALL (FLAG_FEIF | FLAG_DMEIF | FLAG_TEIF | FLAG_HTIF | FLAG_TCIF)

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

static uintptr_t ctrl_base(uint32_t ci) {
    return (ci == 0U) ? (uintptr_t)DMA1_BASE : (uintptr_t)DMA2_BASE;
}

static volatile uint32_t *ctrl_reg(uint32_t ci, size_t off) {
    return (volatile uint32_t *)(ctrl_base(ci) + (uintptr_t)off);
}

static uintptr_t stream_base(uint32_t ci, uint32_t s) {
    return ctrl_base(ci) + 0x10U + ((uintptr_t)s * 0x18U);
}

static volatile uint32_t *st_reg(uint32_t ci, uint32_t s, size_t off) {
    return (volatile uint32_t *)(stream_base(ci, s) + (uintptr_t)off);
}

/* DMAMUX1 channel register: x = 8*ci + s (RM0433 §17.3.2). */
static volatile uint32_t *mux_reg(uint32_t ci, uint32_t s) {
    return (volatile uint32_t *)((uintptr_t)DMAMUX1_BASE +
                                 ((uintptr_t)((ci * 8U) + s) * 4U));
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

/* Clear EN and wait until it reads 0, bounded by timeout_ms.
 * RM0433 §15.3.17 / §15.5.5: a stream must be disabled before reprogramming. */
static uint8_t disable_stream_bounded(uint32_t ci, uint32_t s, uint32_t timeout_ms) {
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    reg_clear_bits32(cr, DMA_SxCR_EN);
    return reg_wait_bits32(cr, DMA_SxCR_EN, 0U, timeout_ms, board_tick_ms);
}

/* RM0433 §15.5.10: DMDIS=0 enables direct mode, DMDIS=1 enables FIFO mode.
 * FTH=01 (half full) matches the reset value and is kept in both modes.
 * Direct mode is forbidden in MEM2MEM (RM0433 §15.3.8). */
static uint32_t fcr_value(bool mem2mem) {
    uint32_t value = (uint32_t)DMA_SxFCR_FTH_0;
    if (mem2mem) {
        value |= (uint32_t)DMA_SxFCR_DMDIS;
    }
    return value;
}

/* RM0433 Table 124: USART/UART request lines (not contiguous). */
static bool is_uart_request(uint32_t req) {
    return ((req >= 41U) && (req <= 46U)) || ((req >= 63U) && (req <= 66U)) ||
           ((req >= 71U) && (req <= 72U)) || ((req >= 79U) && (req <= 82U));
}

mdrv_status_t mdrv_dma_port_validate(const mdrv_dma_config_t *cfg) {
    if (cfg == NULL) {
        return MDRV_ERR_ARG;
    }
    if ((uint32_t)cfg->ctrl >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) {
        return MDRV_ERR_ARG;
    }
    /* Stream 0..7; DMAMUX1 request lines are 1..115 (0 = no request; 116..127
     * are Reserved in RM0433 Table 124). */
    if ((cfg->channel > 7U) || (cfg->request > 115U)) {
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
    if (disable_stream_bounded(ci, s, DMA_EN_CLEAR_TIMEOUT_MS) == 0U) {
        /* Channel did not disable: do not reprogram it or initialise *ps. */
        return MDRV_ERR_TIMEOUT;
    }
    clear_stream_flags(ci, s);
    /* Peripheral transfers default to direct mode (DMDIS=0, FTH=01);
     * MEM2MEM switches to FIFO mode (DMDIS=1) in mdrv_dma_port_start(). */
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, FCR)), fcr_value(false));
    /* DMAMUX1 request selection: DMAREQ_ID only, synchronisation disabled
     * (RM0433 §17.6.1: SOIE/EGE/SE/SPOL/NBREQ/SYNC_ID kept 0). */
    reg_write32(mux_reg(ci, s), (uint32_t)cfg->request & (uint32_t)DMAMUX_CxCR_DMAREQ_ID_Msk);
    /* ES0392 Rev 16 §2.20.4: set reserved bit 20 (CMSIS DMA_SxCR_TRBUFF) on
     * streams serving USART/UART request lines to avoid stream lock-up. */
    uint32_t cr_init = is_uart_request(cfg->request) ? (uint32_t)DMA_SxCR_TRBUFF : 0U;
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), cr_init);
    (void)memset(ps, 0, sizeof(*ps));
    ps->words[PS_MAGIC] = PS_MAGIC_VALUE;
    ps->words[PS_CTRL] = ci;
    ps->words[PS_STREAM] = s;
    ps->words[PS_CFG] = (cfg->circular ? CFG_CIRC_BIT : 0U) |
                        (((uint32_t)cfg->width & CFG_WIDTH_MASK) << CFG_WIDTH_SHIFT) |
                        (((uint32_t)cfg->priority & CFG_PRIO_MASK) << CFG_PRIO_SHIFT) |
                        (((uint32_t)cfg->request & CFG_REQ_MASK) << CFG_REQ_SHIFT);
    ps->words[PS_FLAGS] = 0U;
    return MDRV_OK;
}

void mdrv_dma_port_deinit(mdrv_dma_port_state_t *ps) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (ps_decode(ps, &ci, &s)) {
        mask_irq(ci, s);
        /* Best-effort bounded disable; never reset or gate the shared
         * controller clock here (another stream may still be owned). Only
         * rewrite the stream configuration once EN reads 0 (RM0433 §15.3.17). */
        if (disable_stream_bounded(ci, s, DMA_EN_CLEAR_TIMEOUT_MS) != 0U) {
            reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), 0U);
            reg_write32(mux_reg(ci, s), 0U);
        }
        clear_stream_flags(ci, s);
    }
    if (ps != NULL) {
        (void)memset(ps, 0, sizeof(*ps));
    }
}

/* Gate the shared controller bus clock off. Called by the portable core only
 * when the last owner of `ctrl_index` has been released. */
void mdrv_dma_port_clock_release(uint32_t ctrl_index) {
    if (ctrl_index >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) {
        return;
    }
    (void)rcc_periph_disable(rcc_for_ctrl(ctrl_index));
}

static uint32_t cr_value(uint32_t cfg, mdrv_dma_dir_t dir, bool circular, uint32_t req) {
    uint32_t w = cfg_width(cfg);
    uint32_t prio = (cfg >> CFG_PRIO_SHIFT) & CFG_PRIO_MASK;
    uint32_t value = ((prio << DMA_SxCR_PL_Pos) | (w << DMA_SxCR_PSIZE_Pos) |
                      (w << DMA_SxCR_MSIZE_Pos) | DMA_SxCR_MINC | DMA_SxCR_TCIE |
                      DMA_SxCR_TEIE | DMA_SxCR_DMEIE);
    if (dir == MDRV_DMA_MEM2PERIPH) {
        value |= DMA_SxCR_DIR_0;
    } else if (dir == MDRV_DMA_MEM2MEM) {
        value |= DMA_SxCR_DIR_1 | DMA_SxCR_PINC;
    } else {
        /* PERIPH2MEM: DIR = 00. */
    }
    if (circular) {
        value |= DMA_SxCR_CIRC;
    }
    /* ES0392 Rev 16 §2.20.4: set reserved bit 20 (CMSIS DMA_SxCR_TRBUFF) on
     * streams serving USART/UART request lines to avoid stream lock-up. */
    if (is_uart_request(req)) {
        value |= DMA_SxCR_TRBUFF;
    }
    return value;
}

static mdrv_status_t start_check(uint32_t cfg, mdrv_dma_dir_t dir, const void *mem,
                                 uint32_t periph_addr, uint32_t count) {
    if ((mem == NULL) || (count == 0U) || (count > 0xFFFFU) ||
        ((uint32_t)dir > (uint32_t)MDRV_DMA_MEM2MEM)) {
        return MDRV_ERR_ARG;
    }
    if ((dir == MDRV_DMA_MEM2MEM) && ((cfg & CFG_CIRC_BIT) != 0U)) {
        return MDRV_ERR_UNSUPPORTED; /* RM0433 §15.3.8: MEM2MEM, no circular */
    }
    uint32_t wb = width_bytes(cfg_width(cfg));
    return ((((uintptr_t)mem % wb) != 0U) || ((periph_addr % wb) != 0U)) ? MDRV_ERR_ARG : MDRV_OK;
}

mdrv_status_t mdrv_dma_port_start(mdrv_dma_port_state_t *ps, mdrv_dma_dir_t dir,
                                  const void *mem, uint32_t periph_addr, uint32_t count) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (!ps_decode(ps, &ci, &s)) {
        return MDRV_ERR_ARG;
    }
    uint32_t cfg = ps->words[PS_CFG];
    mdrv_status_t chk = start_check(cfg, dir, mem, periph_addr, count);
    if (chk != MDRV_OK) {
        return chk;
    }
    /* RM0433 §15.3.17: the stream must be disabled before reprogramming. If
     * EN does not clear, leave the channel untouched and report TIMEOUT. */
    if (disable_stream_bounded(ci, s, DMA_EN_CLEAR_TIMEOUT_MS) == 0U) {
        return MDRV_ERR_TIMEOUT;
    }
    bool circular = (cfg & CFG_CIRC_BIT) != 0U;
    bool mem2mem = (dir == MDRV_DMA_MEM2MEM);
    uint32_t req = (cfg >> CFG_REQ_SHIFT) & CFG_REQ_MASK;
    clear_stream_flags(ci, s);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, FCR)), fcr_value(mem2mem));
    reg_write32(mux_reg(ci, s), req & (uint32_t)DMAMUX_CxCR_DMAREQ_ID_Msk);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, PAR)), periph_addr);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, M0AR)), (uint32_t)(uintptr_t)mem);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, NDTR)), count);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)),
                cr_value(cfg, dir, circular, req));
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
    }
}

mdrv_status_t mdrv_dma_port_stop(mdrv_dma_port_state_t *ps, uint32_t timeout_ms) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (!ps_decode(ps, &ci, &s)) {
        return MDRV_OK;
    }
    mask_irq(ci, s);
    /* RM0433 §15.3.17 / §15.5.5: clear EN and wait until EN reads 0 before
     * clearing flags (bounded by timeout_ms). On timeout flags are still
     * cleared best effort, and the caller must not reuse the channel. */
    uint8_t cleared = disable_stream_bounded(ci, s, timeout_ms);
    clear_stream_flags(ci, s);
    /* An explicit stop/abort supersedes any contained terminal event; the
     * portable core reports ABORTED once when EN=0 is observed. */
    ps->words[PS_FLAGS] &= ~FLAG_PENDING_MASK;
    return (cleared != 0U) ? MDRV_OK : MDRV_ERR_TIMEOUT;
}

/* ISR-safe terminal commit: mask the NVIC line, clear EN and report the
 * terminal event only when EN is observed 0 (RM0433 §15.3.17: the stream must
 * be disabled before the buffer can be reused). If EN is still 1 the stream is
 * contained: the NVIC line stays masked and the hardware terminal flag is
 * left asserted (so the level-sensitive DMA interrupt line stays asserted for
 * a later NVIC re-arm), and the terminal status is remembered in *ps. Never
 * waits or retries in a loop here. */
static bool terminal_if_disabled(mdrv_dma_port_state_t *ps, uint32_t ci, uint32_t s,
                                 mdrv_status_t status, mdrv_status_t *out_status) {
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    mask_irq(ci, s);
    reg_clear_bits32(cr, DMA_SxCR_EN);
    if ((reg_read32(cr) & DMA_SxCR_EN) == 0U) {
        clear_stream_flags(ci, s);
        ps->words[PS_FLAGS] &= ~FLAG_PENDING_MASK;
        *out_status = status;
        return true;
    }
    ps->words[PS_FLAGS] &= ~FLAG_PENDING_MASK;
    ps->words[PS_FLAGS] |= (status == MDRV_OK) ? FLAG_PENDING_TC : FLAG_PENDING_ERR;
    return false;
}

static mdrv_status_t pending_status(uint32_t pending, uint32_t flags) {
    if (((pending & FLAG_PENDING_ERR) != 0U) ||
        ((flags & (FLAG_TEIF | FLAG_DMEIF | FLAG_FEIF)) != 0U)) {
        return MDRV_ERR_DMA;
    }
    return MDRV_OK;
}

bool mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if ((out_status == NULL) || !ps_decode(ps, &ci, &s)) {
        return false;
    }
    uint32_t shift = stream_shift(s);
    uint32_t flags = (reg_read32(status_reg(ci, s)) >> shift) & 0x3FU;
    uint32_t pending = ps->words[PS_FLAGS] & FLAG_PENDING_MASK;
    if (pending != 0U) {
        return terminal_if_disabled(ps, ci, s, pending_status(pending, flags), out_status);
    }
    if ((flags & (FLAG_TEIF | FLAG_DMEIF | FLAG_FEIF)) != 0U) {
        return terminal_if_disabled(ps, ci, s, MDRV_ERR_DMA, out_status);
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
    /* Non-circular TC: complete only once EN is observed 0. */
    return terminal_if_disabled(ps, ci, s, MDRV_OK, out_status);
}

void mdrv_dma_port_wait_poll(mdrv_dma_port_state_t *ps) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if (!ps_decode(ps, &ci, &s)) {
        return;
    }
    if ((ps->words[PS_FLAGS] & FLAG_PENDING_MASK) == 0U) {
        return;
    }
    /* A contained terminal event waits for EN=0. Once the stream is observed
     * disabled, re-arm the NVIC line: the retained hardware terminal flag
     * keeps the level-sensitive DMA interrupt line asserted, so the real
     * vector fires in ISR context and delivers the terminal event exactly
     * once. Called from the portable wait loop (task context, interrupts
     * enabled); never from the ISR. */
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    if ((reg_read32(cr) & DMA_SxCR_EN) == 0U) {
        nvic_enable_irq(stream_irqn(ci, s));
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
        /* The host NVIC hook only records the enable; simulate the vector
         * entry so shadow tests observe the same deferred delivery as the
         * target (mirrors the host fake port's wait_poll). */
        mdrv_dma_irq_handler((mdrv_dma_ctrl_t)ci, (uint8_t)s);
#endif
    }
}

void mdrv_dma_port_cache_clean(const void *addr, size_t len) {
    cache_dcache_clean(addr, len);
}

void mdrv_dma_port_cache_invalidate(const void *addr, size_t len) {
    cache_dcache_invalidate(addr, len);
}
