/* dma_f4.c Ã¢ÂÂ DMA1/DMA2 stream backend for STM32F411 (8 streams x CHSEL).
 *
 * Register accesses go through src/port/common/reg.h with offsets from the
 * CMSIS DMA_TypeDef / DMA_Stream_TypeDef layout (identical layout on H7, but
 * H7 has its own backend for DMAMUX/TRBUFF). Sources:
 *  - RM0383 Rev 4 §9.3.3 (CHSEL stream/channel selection), §9.3.5 (stream
 *    configuration), §9.3.6 (memory-to-memory: DMA2 only; FIFO mode only),
 *    §9.3.12 (FIFO: direct mode vs FIFO mode, 4-word FIFO), §9.3.17
 *    (peripheral/memory increment, MINC/PINC), §9.5 (registers: LISR/HISR,
 *    LIFCR/HIFCR, SxCR, SxNDTR, SxPAR, SxM0AR, SxFCR).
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

#define PS_MAGIC_VALUE 0x4634444DU /* "F4DM" */
#define CFG_CIRC_BIT (1UL << 0U)
#define CFG_WIDTH_SHIFT 1U
#define CFG_PRIO_SHIFT 3U
#define CFG_CHSEL_SHIFT 5U
#define CFG_WIDTH_MASK 0x3UL
#define CFG_PRIO_MASK 0x3UL
#define CFG_CHSEL_MASK 0x7UL
#define FLAG_STARTED (1UL << 0U)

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

#define FLAG_FEIF  (1UL << 0U)
#define FLAG_DMEIF (1UL << 2U)
#define FLAG_TEIF  (1UL << 3U)
#define FLAG_HTIF  (1UL << 4U)
#define FLAG_TCIF  (1UL << 5U)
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
        return MDRV_ERR_ARG;
    }
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    /* RM0383 §9.3.17: a stream must be disabled before configuration; clear
     * all flags afterwards. */
    reg_clear_bits32(cr, DMA_SxCR_EN);
    clear_stream_flags(ci, s);
    /* Direct mode is the reset default (FCR.DMDIS=0 = FIFO enabled on F4/F7?
     * RM0383 §9.5.10: FCR reset 0x21 -> DMDIS=0 (FIFO mode), FTH=01 (1/4).
     * Write direct mode (DMDIS=1, FTH=01 = 0x25) so byte/word widths work
     * without FIFO burst alignment constraints. */
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, FCR)),
                DMA_SxFCR_DMDIS | DMA_SxFCR_FTH_0);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), 0U);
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
        reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), 0U);
        clear_stream_flags(ci, s);
    }
    if (ps != NULL) {
        (void)memset(ps, 0, sizeof(*ps));
    }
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

static mdrv_status_t start_check(uint32_t cfg, mdrv_dma_dir_t dir, const void *mem,
                                 uint32_t periph_addr, uint32_t count) {
    if ((mem == NULL) || (count == 0U) || (count > 0xFFFFU) ||
        ((uint32_t)dir > (uint32_t)MDRV_DMA_MEM2MEM)) {
        return MDRV_ERR_ARG;
    }
    if ((dir == MDRV_DMA_MEM2MEM) && ((cfg & CFG_CIRC_BIT) != 0U)) {
        /* RM0383 9.3.6: memory-to-memory is not allowed in circular mode. */
        return MDRV_ERR_UNSUPPORTED;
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
    bool circular = (cfg & CFG_CIRC_BIT) != 0U;
    if ((dir == MDRV_DMA_MEM2MEM) && ((ci == 0U) || circular)) {
        /* RM0383 §9.3.6: only DMA2 supports memory-to-memory; no circular. */
        return MDRV_ERR_UNSUPPORTED;
    }
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    /* RM0383 §9.3.3: stream disabled before programming PAR/M0AR/NDTR/CR. */
    reg_clear_bits32(cr, DMA_SxCR_EN);
    clear_stream_flags(ci, s);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, PAR)), periph_addr);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, M0AR)), (uint32_t)(uintptr_t)mem);
    reg_write32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, NDTR)), count);
    reg_write32(cr, cr_value(cfg, dir, circular));
    nvic_enable_irq(stream_irqn(ci, s));
    ps->words[PS_FLAGS] |= FLAG_STARTED;
    reg_set_bits32(cr, DMA_SxCR_EN);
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
    volatile uint32_t *cr = st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR));
    /* RM0383 §9.3.17: clear EN, then wait until EN reads 0 before clearing
     * flags and reusing the stream. */
    reg_clear_bits32(cr, DMA_SxCR_EN);
    uint8_t cleared = reg_wait_bits32(cr, DMA_SxCR_EN, 0U, timeout_ms, board_tick_ms);
    clear_stream_flags(ci, s);
    return (cleared != 0U) ? MDRV_OK : MDRV_ERR_TIMEOUT;
}

bool mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status) {
    uint32_t ci = 0U;
    uint32_t s = 0U;
    if ((out_status == NULL) || !ps_decode(ps, &ci, &s)) {
        return false;
    }
    uint32_t shift = stream_shift(s);
    uint32_t flags = reg_read32(status_reg(ci, s)) >> shift;
    if ((flags & (FLAG_TEIF | FLAG_DMEIF | FLAG_FEIF)) != 0U) {
        mask_irq(ci, s);
        reg_clear_bits32(st_reg(ci, s, offsetof(DMA_Stream_TypeDef, CR)), DMA_SxCR_EN);
        clear_stream_flags(ci, s);
        *out_status = MDRV_ERR_DMA;
        return true;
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
    /* Non-circular: hardware cleared EN at TC (RM0383 §9.3.14); mask IRQ and
     * clear flags. */
    mask_irq(ci, s);
    clear_stream_flags(ci, s);
    *out_status = MDRV_OK;
    return true;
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
    (void)addr;
    (void)len;
}
