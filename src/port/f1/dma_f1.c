/* dma_f1.c -- DMA1 backend for STM32F103 (fixed channels 1..7, no DMAMUX).
 *
 * Register accesses go through src/port/common/reg.h with offsets taken from
 * the CMSIS DMA_TypeDef / DMA_Channel_TypeDef layout. Sources:
 *  - RM0008 Rev 21 §13.3.3 (channel configuration procedure, circular and
 *    memory-to-memory rules), §13.3.5 (transfer error), §13.4.1 (DMA_ISR),
 *    §13.4.2 (DMA_IFCR), §13.4.3 (DMA_CCRx), §13.4.4 (DMA_CNDTRx),
 *    §13.4.5/§13.4.6 (CPAR/CMAR), §13.3.7 Table 78 (request map, dma_map_f1.c).
 *  - ES096 Rev 15 §2.4.1: never clear GIFx while the channel is active; clear
 *    only CTCIFx/CHTIFx/CTEIFx via IFCR. §2.4.2: 32-bit aligned accesses.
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

_Static_assert(offsetof(DMA_Channel_TypeDef, CCR) == 0x00U, "DMA_CCRx offset");
_Static_assert(offsetof(DMA_Channel_TypeDef, CNDTR) == 0x04U, "DMA_CNDTRx offset");
_Static_assert(offsetof(DMA_Channel_TypeDef, CPAR) == 0x08U, "DMA_CPARx offset");
_Static_assert(offsetof(DMA_Channel_TypeDef, CMAR) == 0x0CU, "DMA_CMARx offset");
_Static_assert(offsetof(DMA_TypeDef, ISR) == 0x00U, "DMA_ISR offset");
_Static_assert(offsetof(DMA_TypeDef, IFCR) == 0x04U, "DMA_IFCR offset");

/* Backend state words (fits MDRV_DMA_PORT_STATE_WORDS). */
enum { PS_MAGIC = 0, PS_CTRL, PS_CH, PS_CFG, PS_FLAGS, PS_WORDS_USED };

#define PS_MAGIC_VALUE 0x4631444DU /* "F1DM" */
#define CFG_CIRC_BIT (1UL << 0U)
#define CFG_WIDTH_SHIFT 1U
#define CFG_PRIO_SHIFT 3U
#define CFG_WIDTH_MASK 0x3UL
#define CFG_PRIO_MASK 0x3UL
/* Deferred terminal status: a real TC/TE was observed in ISR context while
 * EN was still 1. The NVIC line is masked and the hardware flag retained; the
 * status is remembered in *ps so a later irq_ack() delivers it once EN reads
 * 0 (never before: hardware may still access the borrowed buffer). */
#define FLAG_PENDING_TC (1UL << 0U)
#define FLAG_PENDING_ERR (1UL << 1U)
#define FLAG_PENDING_MASK (FLAG_PENDING_TC | FLAG_PENDING_ERR)

/* Short bounded internal wait for EN=0 before (re)programming (no timeout
 * parameter on init/start; matches the portable core's stop timeout). */
#define EN_CLEAR_TIMEOUT_MS 10U

/* DMA_ISR/IFCR per-channel flag layout: 4 bits at 4*(ch-1):
 * GIF (0), TCIF/CTCIF (1), HTIF/CHTIF (2), TEIF/CTEIF (3). */
#define CH_SHIFT(ch) (((uint32_t)(ch) - 1U) * 4U)
#define FLAG_TC_MASK (DMA_IFCR_CTCIF1_Msk)
#define FLAG_HT_MASK (DMA_IFCR_CHTIF1_Msk)
#define FLAG_TE_MASK (DMA_IFCR_CTEIF1_Msk)
#define FLAG_CLEAR_MASK (FLAG_TC_MASK | FLAG_HT_MASK | FLAG_TE_MASK)

static uintptr_t channel_base(uint32_t ch) {
    /* CMSIS: DMA1_Channel1_BASE = DMA1_BASE + 0x08, stride 0x14 (RM0008 Table 81). */
    return (uintptr_t)DMA1_BASE + 0x08U + ((uintptr_t)(ch - 1U) * 0x14U);
}

static volatile uint32_t *ch_reg(uint32_t ch, size_t off) {
    return (volatile uint32_t *)(channel_base(ch) + (uintptr_t)off);
}

static volatile uint32_t *isr_reg(void) {
    return (volatile uint32_t *)((uintptr_t)DMA1_BASE + offsetof(DMA_TypeDef, ISR));
}

static volatile uint32_t *ifcr_reg(void) {
    return (volatile uint32_t *)((uintptr_t)DMA1_BASE + offsetof(DMA_TypeDef, IFCR));
}

static uint32_t channel_irqn(uint32_t ch) {
    switch (ch) {
    case 1U:
        return (uint32_t)DMA1_Channel1_IRQn;
    case 2U:
        return (uint32_t)DMA1_Channel2_IRQn;
    case 3U:
        return (uint32_t)DMA1_Channel3_IRQn;
    case 4U:
        return (uint32_t)DMA1_Channel4_IRQn;
    case 5U:
        return (uint32_t)DMA1_Channel5_IRQn;
    case 6U:
        return (uint32_t)DMA1_Channel6_IRQn;
    default:
        return (uint32_t)DMA1_Channel7_IRQn;
    }
}

static bool ps_decode(const mdrv_dma_port_state_t *ps, uint32_t *ch) {
    if ((ps == NULL) || (ps->words[PS_MAGIC] != PS_MAGIC_VALUE)) {
        return false;
    }
    uint32_t c = ps->words[PS_CH];
    if ((ps->words[PS_CTRL] != (uint32_t)MDRV_DMA1) || (c < 1U) || (c > 7U)) {
        return false;
    }
    *ch = c;
    return true;
}

static uint32_t cfg_width(uint32_t cfg) {
    return (cfg >> CFG_WIDTH_SHIFT) & CFG_WIDTH_MASK;
}

static uint32_t cfg_prio(uint32_t cfg) {
    return (cfg >> CFG_PRIO_SHIFT) & CFG_PRIO_MASK;
}

static uint32_t cfg_word(const mdrv_dma_config_t *cfg) {
    return (cfg->circular ? CFG_CIRC_BIT : 0U) |
           (((uint32_t)cfg->width & CFG_WIDTH_MASK) << CFG_WIDTH_SHIFT) |
           (((uint32_t)cfg->priority & CFG_PRIO_MASK) << CFG_PRIO_SHIFT);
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

/* Clear TC/HT/TE without touching GIF (ES096 §2.4.1). */
static void clear_channel_flags(uint32_t ch) {
    reg_write32(ifcr_reg(), FLAG_CLEAR_MASK << CH_SHIFT(ch));
}

static void mask_irq(uint32_t ch) {
    nvic_disable_irq(channel_irqn(ch));
    nvic_clear_pending(channel_irqn(ch));
}

static bool wait_en_cleared(volatile uint32_t *ccr, uint32_t timeout_ms) {
    return reg_wait_bits32(ccr, DMA_CCR_EN, 0U, timeout_ms, board_tick_ms) != 0U;
}

mdrv_status_t mdrv_dma_port_validate(const mdrv_dma_config_t *cfg) {
    if (cfg == NULL) {
        return MDRV_ERR_ARG;
    }
    if ((uint32_t)cfg->ctrl >= (uint32_t)MDRV_DMA_MAX_CONTROLLERS) {
        return MDRV_ERR_ARG;
    }
    if ((cfg->channel < 1U) || (cfg->channel > 7U)) {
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
    (void)memset(ps, 0, sizeof(*ps));
    mdrv_status_t st = mdrv_dma_port_validate(cfg);
    if (st != MDRV_OK) {
        return st;
    }
    if ((cfg->ctrl != MDRV_DMA1) || !rcc_periph_enable(RCC_PERIPH_DMA1)) {
        return MDRV_ERR_ARG;
    }
    uint32_t ch = (uint32_t)cfg->channel;
    volatile uint32_t *ccr = ch_reg(ch, offsetof(DMA_Channel_TypeDef, CCR));
    /* RM0008 §13.3.3: disable the channel before programming; wait bounded
     * for EN=0 and never reprogram a channel that is still active. */
    mask_irq(ch);
    reg_clear_bits32(ccr, DMA_CCR_EN);
    if (!wait_en_cleared(ccr, EN_CLEAR_TIMEOUT_MS)) {
        return MDRV_ERR_TIMEOUT;
    }
    clear_channel_flags(ch);
    reg_write32(ccr, 0U);
    ps->words[PS_MAGIC] = PS_MAGIC_VALUE;
    ps->words[PS_CTRL] = (uint32_t)cfg->ctrl;
    ps->words[PS_CH] = ch;
    ps->words[PS_CFG] = cfg_word(cfg);
    ps->words[PS_FLAGS] = 0U;
    return MDRV_OK;
}

void mdrv_dma_port_deinit(mdrv_dma_port_state_t *ps) {
    uint32_t ch = 0U;
    if (ps_decode(ps, &ch)) {
        mask_irq(ch);
        reg_clear_bits32(ch_reg(ch, offsetof(DMA_Channel_TypeDef, CCR)),
                         DMA_CCR_EN | DMA_CCR_TCIE | DMA_CCR_TEIE | DMA_CCR_HTIE);
        clear_channel_flags(ch);
    }
    if (ps != NULL) {
        (void)memset(ps, 0, sizeof(*ps));
    }
}

void mdrv_dma_port_clock_release(uint32_t ctrl_index) {
    /* F1 has only DMA1 (controller index 0); gate the shared bus clock when
     * the portable core reports the last owner released. */
    if (ctrl_index == (uint32_t)MDRV_DMA1) {
        (void)rcc_periph_disable(RCC_PERIPH_DMA1);
    }
}

static uint32_t ccr_value(uint32_t cfg, mdrv_dma_dir_t dir, bool circular) {
    uint32_t w = cfg_width(cfg);
    uint32_t value = ((w << DMA_CCR_PSIZE_Pos) | (w << DMA_CCR_MSIZE_Pos) |
                      (cfg_prio(cfg) << DMA_CCR_PL_Pos) | DMA_CCR_MINC | DMA_CCR_TCIE |
                      DMA_CCR_TEIE);
    if (dir == MDRV_DMA_MEM2PERIPH) {
        value |= DMA_CCR_DIR;
    } else if (dir == MDRV_DMA_MEM2MEM) {
        value |= DMA_CCR_MEM2MEM | DMA_CCR_PINC;
    } else {
        /* PERIPH2MEM: DIR = 0. */
    }
    return circular ? (value | DMA_CCR_CIRC) : value;
}

static mdrv_status_t start_check(uint32_t cfg, mdrv_dma_dir_t dir, const void *mem,
                                 uint32_t periph_addr, uint32_t count) {
    if ((mem == NULL) || (count == 0U) || (count > 0xFFFFU) ||
        ((uint32_t)dir > (uint32_t)MDRV_DMA_MEM2MEM)) {
        return MDRV_ERR_ARG;
    }
    if ((dir == MDRV_DMA_MEM2MEM) && ((cfg & CFG_CIRC_BIT) != 0U)) {
        /* RM0008 §13.3.3: MEM2MEM may not be used together with circular mode. */
        return MDRV_ERR_UNSUPPORTED;
    }
    uint32_t wb = width_bytes(cfg_width(cfg));
    return ((((uintptr_t)mem % wb) != 0U) || ((periph_addr % wb) != 0U)) ? MDRV_ERR_ARG : MDRV_OK;
}

mdrv_status_t mdrv_dma_port_start(mdrv_dma_port_state_t *ps, mdrv_dma_dir_t dir,
                                  const void *mem, uint32_t periph_addr, uint32_t count) {
    uint32_t ch = 0U;
    if (!ps_decode(ps, &ch)) {
        return MDRV_ERR_ARG;
    }
    uint32_t cfg = ps->words[PS_CFG];
    mdrv_status_t chk = start_check(cfg, dir, mem, periph_addr, count);
    if (chk != MDRV_OK) {
        return chk;
    }
    bool circular = (cfg & CFG_CIRC_BIT) != 0U;
    volatile uint32_t *ccr = ch_reg(ch, offsetof(DMA_Channel_TypeDef, CCR));
    /* RM0008 §13.3.3 steps 1-6: mask the line, disable the channel (bounded
     * EN=0 wait), clear flags, then program while disabled. MEM2MEM: CPAR is
     * the source address, CMAR the destination; DIR is ignored and both
     * pointers increment. */
    mask_irq(ch);
    reg_clear_bits32(ccr, DMA_CCR_EN);
    if (!wait_en_cleared(ccr, EN_CLEAR_TIMEOUT_MS)) {
        return MDRV_ERR_TIMEOUT;
    }
    clear_channel_flags(ch);
    ps->words[PS_FLAGS] &= ~(uint32_t)FLAG_PENDING_MASK;
    reg_write32(ch_reg(ch, offsetof(DMA_Channel_TypeDef, CPAR)), periph_addr);
    reg_write32(ch_reg(ch, offsetof(DMA_Channel_TypeDef, CMAR)), (uint32_t)(uintptr_t)mem);
    reg_write32(ch_reg(ch, offsetof(DMA_Channel_TypeDef, CNDTR)), count);
    reg_write32(ccr, ccr_value(cfg, dir, circular));
    nvic_enable_irq(channel_irqn(ch));
    reg_set_bits32(ccr, DMA_CCR_EN);
    return MDRV_OK;
}

void mdrv_dma_port_irq_disable(mdrv_dma_port_state_t *ps) {
    uint32_t ch = 0U;
    if (ps_decode(ps, &ch)) {
        mask_irq(ch);
    }
}

mdrv_status_t mdrv_dma_port_stop(mdrv_dma_port_state_t *ps, uint32_t timeout_ms) {
    uint32_t ch = 0U;
    if (!ps_decode(ps, &ch)) {
        return MDRV_OK;
    }
    mask_irq(ch);
    volatile uint32_t *ccr = ch_reg(ch, offsetof(DMA_Channel_TypeDef, CCR));
    /* RM0008 §13.4.3: clear EN and wait EN=0 bounded by timeout_ms; clear
     * channel flags best effort even on timeout (ES096 §2.4.1: no GIF). */
    reg_clear_bits32(ccr, DMA_CCR_EN | DMA_CCR_TCIE | DMA_CCR_TEIE | DMA_CCR_HTIE);
    bool cleared = wait_en_cleared(ccr, timeout_ms);
    clear_channel_flags(ch);
    ps->words[PS_FLAGS] &= ~(uint32_t)FLAG_PENDING_MASK;
    return cleared ? MDRV_OK : MDRV_ERR_TIMEOUT;
}

/* Finish a terminal event without blocking in the ISR. The NVIC line is
 * masked so a still-set flag cannot storm. If EN does not read 0 yet, retain
 * the terminal status in *ps and leave the hardware flag set (ES096 §2.4.1:
 * no GIF clear while active), returning false with *out_status set to the
 * deferred marker MDRV_ERR_TIMEOUT. A later irq_ack() reports it once. */
static bool irq_ack_terminal(mdrv_dma_port_state_t *ps, uint32_t ch, mdrv_status_t status,
                             mdrv_status_t *out_status) {
    mask_irq(ch);
    volatile uint32_t *ccr = ch_reg(ch, offsetof(DMA_Channel_TypeDef, CCR));
    reg_clear_bits32(ccr, DMA_CCR_EN | DMA_CCR_TCIE | DMA_CCR_TEIE | DMA_CCR_HTIE);
    if ((reg_read32(ccr) & DMA_CCR_EN) != 0U) {
        ps->words[PS_FLAGS] &= ~(uint32_t)FLAG_PENDING_MASK;
        ps->words[PS_FLAGS] |= (status == MDRV_OK) ? FLAG_PENDING_TC : FLAG_PENDING_ERR;
        *out_status = MDRV_ERR_TIMEOUT;
        return false;
    }
    clear_channel_flags(ch);
    ps->words[PS_FLAGS] &= ~(uint32_t)FLAG_PENDING_MASK;
    *out_status = status;
    return true;
}

/* Retry of a deferred terminal event: report it only once EN reads 0. A
 * saved error is preserved, and a live TEIF raised after the deferral takes
 * precedence over the saved TC status (same precedence as H7/F4). */
static bool irq_ack_pending(mdrv_dma_port_state_t *ps, uint32_t ch,
                            mdrv_status_t *out_status) {
    uint32_t pending = ps->words[PS_FLAGS] & FLAG_PENDING_MASK;
    uint32_t flags = reg_read32(isr_reg()) >> CH_SHIFT(ch);
    bool err = ((pending & FLAG_PENDING_ERR) != 0U) || ((flags & FLAG_TE_MASK) != 0U);
    return irq_ack_terminal(ps, ch, err ? MDRV_ERR_DMA : MDRV_OK, out_status);
}

static bool irq_ack_flags(mdrv_dma_port_state_t *ps, uint32_t ch,
                          mdrv_status_t *out_status) {
    uint32_t shift = CH_SHIFT(ch);
    uint32_t flags = reg_read32(isr_reg()) >> shift;
    bool te = (flags & FLAG_TE_MASK) != 0U;
    bool tc = (flags & FLAG_TC_MASK) != 0U;
    if (!te && !tc) {
        if ((flags & FLAG_HT_MASK) != 0U) {
            /* Half-transfer is informational only (HTIE is not enabled). */
            reg_write32(ifcr_reg(), FLAG_HT_MASK << shift);
        }
        return false;
    }
    if (!te && ((ps->words[PS_CFG] & CFG_CIRC_BIT) != 0U)) {
        /* Circular wrap: clear TC/HT and keep the channel running (dma.h). */
        clear_channel_flags(ch);
        return false;
    }
    /* F1 keeps EN set after TC/TE (RM0008 §13.4.3); disable and mask IRQ. */
    return irq_ack_terminal(ps, ch, te ? MDRV_ERR_DMA : MDRV_OK, out_status);
}

bool mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status) {
    uint32_t ch = 0U;
    if ((out_status == NULL) || !ps_decode(ps, &ch)) {
        return false;
    }
    if ((ps->words[PS_FLAGS] & FLAG_PENDING_MASK) != 0U) {
        return irq_ack_pending(ps, ch, out_status);
    }
    return irq_ack_flags(ps, ch, out_status);
}

void mdrv_dma_port_wait_poll(mdrv_dma_port_state_t *ps) {
    /* The BSP SysTick deferred-DMA hook is the sole retry route; the task-side
     * wait loops never re-arm or synthesize an IRQ. */
    (void)ps;
}

void mdrv_dma_port_cache_clean(const void *addr, size_t len) {
    /* Cortex-M3 (F103) has no D-cache. */
    (void)addr;
    (void)len;
}

void mdrv_dma_port_cache_invalidate(const void *addr, size_t len) {
    (void)addr;
    (void)len;
}
