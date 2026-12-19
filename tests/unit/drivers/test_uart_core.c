/* test_uart_core.c — host unit tests for the portable UART driver (src/uart/uart.c)
 * against the link-time fake UART/DMA ports (MDRV_FAMILY_F1|F4|H7).
 *
 * Covers init validation, poll TX/RX, IRQ TX/RX + error flags, RX ring,
 * DMA TX/RX, abort, timeout_ms == 0, zero-length, baud math vectors.
 */
#include <string.h>

#include "core/irq_bindings.h"
#include "fake_dma_port.h"
#include "fake_uart_port.h"
#include "mdrv/board.h"
#include "mdrv_test.h"
#include "uart_port.h"

bool board_dma_addr_ok(const void *addr, size_t len) {
    (void)len;
#if defined(MDRV_FAMILY_H7)
    if (((uintptr_t)addr % 32U) != 0U) {
        return false;
    }
#endif
    return addr != NULL;
}

static mdrv_test_cb_rec_t g_cb;
static uint32_t g_cb_calls;

static void uart_cb(mdrv_uart_t *u, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    (void)u;
    g_cb_calls++;
    mdrv_test_cb_record((mdrv_test_cb_rec_t *)ctx, (int32_t)ev, (int32_t)st, ctx);
}

static void reset_fixture(void) {
    (void)memset(mdrv_dma_owners, 0, sizeof(mdrv_dma_owners));
    (void)memset(mdrv_uart_owners, 0, sizeof(mdrv_uart_owners));
    mdrv_fake_uart_reset();
    mdrv_fake_dma_reset();
}

static mdrv_uart_config_t cfg_poll(void) {
    mdrv_uart_config_t c = MDRV_UART_CONFIG_DEFAULT;
    c.baud = 115200U;
    c.format = MDRV_UART_FMT_8N1;
    c.tx_mode = MDRV_XFER_POLL;
    c.rx_mode = MDRV_XFER_POLL;
    c.cb = uart_cb;
    c.cb_ctx = &g_cb;
    return c;
}

static mdrv_uart_id_t first_id(void) {
    return MDRV_UART1;
}

static void clear_cb(void) {
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
}

/* Initialise a DMA handle on the default route reported by the fake map for
 * the requested UART direction and width. */
static bool init_dma_on_route(mdrv_uart_id_t id, mdrv_dir_t dir, mdrv_dma_width_t width,
                              mdrv_dma_t *d, mdrv_dma_config_t *cfg) {
    mdrv_dma_route_t r;
    if (!mdrv_dma_port_map_uart(id, dir, &r)) {
        return false;
    }
    *cfg = (mdrv_dma_config_t)MDRV_DMA_CONFIG_DEFAULT;
    cfg->ctrl = r.ctrl;
    cfg->channel = r.channel;
    cfg->request = r.request;
    cfg->width = width;
    return mdrv_dma_init(d, cfg) == MDRV_OK;
}

/* Initialise a DMA handle with an explicit (ctrl, channel, request, width). */
static bool init_dma_raw(uint32_t ctrl, uint8_t channel, uint8_t request, mdrv_dma_width_t width,
                         mdrv_dma_t *d, mdrv_dma_config_t *cfg) {
    *cfg = (mdrv_dma_config_t)MDRV_DMA_CONFIG_DEFAULT;
    cfg->ctrl = (mdrv_dma_ctrl_t)ctrl;
    cfg->channel = channel;
    cfg->request = request;
    cfg->width = width;
    return mdrv_dma_init(d, cfg) == MDRV_OK;
}

/* Initialise a TX and an RX DMA handle on the UART's default routes. */
static bool init_dma_pair(mdrv_uart_id_t id, mdrv_dma_t *txd, mdrv_dma_config_t *tcfg,
                          mdrv_dma_t *rxd, mdrv_dma_config_t *rcfg) {
    if (!init_dma_on_route(id, MDRV_DIR_TX, MDRV_DMA_WIDTH_8, txd, tcfg)) {
        return false;
    }
    if (!init_dma_on_route(id, MDRV_DIR_RX, MDRV_DMA_WIDTH_8, rxd, rcfg)) {
        return mdrv_dma_deinit(txd) == MDRV_OK;
    }
    return true;
}

static uint8_t alt_dma_channel(uint8_t channel) {
#if defined(MDRV_FAMILY_F1)
    return (channel == 1U) ? 2U : 1U;
#else
    return (channel == 0U) ? 1U : 0U;
#endif
}

/* Trigger IRQs until the direction goes idle (bounded); returns the count. */
static uint32_t trigger_until_idle(mdrv_uart_t *u, mdrv_dir_t dir, mdrv_uart_id_t id,
                                   uint32_t max_irqs) {
    uint32_t n = 0U;
    while (mdrv_uart_is_busy(u, dir) && (n < max_irqs)) {
        if (!mdrv_fake_uart_trigger_irq(id)) {
            return max_irqs + 1U;
        }
        n++;
    }
    return n;
}

/* Fake-only setup: put one byte into the USART TX engine while its TC/TXE
 * flags are stalled for @p stall_polls status reads. Used to model a still
 * shifting transmitter without touching driver internals: the fake resolves
 * slots by instance id, so a standalone port state reaches the same slot. */
static bool prime_fake_tx_stall(mdrv_uart_id_t id, uint32_t stall_polls) {
    mdrv_uart_port_state_t ps;
    mdrv_uart_baud_t baud = {0U, 0x0271U, 115200U};
    mdrv_uart_config_t c = cfg_poll();
    (void)memset(&ps, 0, sizeof(ps));
    if (mdrv_uart_port_init(&ps, id, &c, &baud) != MDRV_OK) {
        return false;
    }
    if (!mdrv_fake_uart_set_tx_stall_polls(id, stall_polls)) {
        return false;
    }
    mdrv_uart_port_tx_put(&ps, 0xEEU);
    return true;
}

static void test_uart_baud_math_vectors(void) {
    mdrv_uart_baud_t b;
    /* ADR-0013 / docs/hw/timing-uart.md worked examples (OVER16). */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(72000000U, 115200U, false, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x0271U, b.brr);
    MDRV_TEST_ASSERT_EQ_U32(0U, b.presc_code);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(36000000U, 115200U, false, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x0139U, b.brr);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(50000000U, 115200U, false, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x01B2U, b.brr);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(100000000U, 921600U, false, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x006DU, b.brr);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(120000000U, 115200U, true, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x0412U, b.brr);
    /* Exact 2 % trap: 50 MHz / 3 062 500 -> 2.0408 % -> ARG. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(50000000U, 3062500U, false, &b));
    /* Raw BRR < 16 -> ARG; too slow -> ARG; zero/NULL -> ARG. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(120000000U, 9600000U, true, &b));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(72000000U, 1U, false, &b));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(0U, 115200U, false, &b));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(72000000U, 0U, false, &b));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(72000000U, 115200U, false, NULL));
    /* H7 prescaler search: 120 MHz / 115200 with /12 code 6 (f_pres=10 MHz) is
     * not selected because code 0 already passes with D=1042. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(120000000U, 921600U, true, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x0082U, b.brr);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(8000000U, 9600U, true, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x0341U, b.brr);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(48000000U, 921600U, true, &b));
    MDRV_TEST_ASSERT_EQ_U32(0x0034U, b.brr);
    /* H7 prescaler search: 120 MHz / 1000 baud needs D=120000 (>0xFFFF) at /1;
     * /2 gives 60000 (code 1) which is in range and passes. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_baud_calc(120000000U, 1000U, true, &b));
    MDRV_TEST_ASSERT_EQ_U32(60000U, (uint32_t)b.brr);
    MDRV_TEST_ASSERT_EQ_U32(1U, (uint32_t)b.presc_code);
    /* Out of range at every prescaler (D > 0xFFFF even at /256) -> ARG. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(120000000U, 1U, true, &b));
    /* F1/F4 (no prescaler): 120 MHz / 1000 needs D=120000 > 0xFFFF -> ARG. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_baud_calc(120000000U, 1000U, false, &b));
}

static void test_uart_init_validate_and_deinit(void) {
    static mdrv_uart_t a;
    static mdrv_uart_t b;
    static mdrv_uart_config_t cfg;
    cfg = cfg_poll();
    static uint8_t ring[16];

    reset_fixture();
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;

    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(NULL, first_id(), &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&a, first_id(), NULL));
    cfg.baud = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&a, first_id(), &cfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA; /* tx_dma NULL */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&a, first_id(), &cfg));
    cfg = cfg_poll();
    cfg.rx_ring = ring; /* ring_len 0 mismatch */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&a, first_id(), &cfg));
    cfg = cfg_poll();
    cfg.format = MDRV_UART_FMT_9N1;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED, mdrv_uart_init(&a, first_id(), &cfg));
#if !defined(MDRV_FAMILY_H7)
    cfg.format = MDRV_UART_FMT_7N1;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED, mdrv_uart_init(&a, first_id(), &cfg));
#endif
    cfg = cfg_poll();
    /* Infeasible baud (clock too slow) -> ARG before hardware. */
    cfg.baud = 1U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&a, first_id(), &cfg));
    cfg = cfg_poll();

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&a, first_id(), &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_init(&a, first_id(), &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_uart_init(&b, first_id(), &cfg));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&a, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&a));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&a)); /* idempotent */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&b, first_id(), &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&b));
}

static void test_uart_poll_tx_rx_and_errors(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    cfg = cfg_poll();
    static const uint8_t msg[4] = {'A', 'B', 'C', 'D'};
    static uint8_t out[4];
    static mdrv_fake_uart_stats_t st;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Zero-length: OK, no hardware access. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write(&u, msg, 0U, 10U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read(&u, out, 0U, 10U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_write(&u, NULL, 1U, 10U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_read(&u, NULL, 1U, 10U));

    /* Poll TX with loopback then poll RX. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_loopback(first_id(), true));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write(&u, msg, sizeof(msg), 50U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read(&u, out, sizeof(out), 50U));
    MDRV_TEST_ASSERT_MEM_EQ(msg, out, sizeof(msg));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_EQ_U32(sizeof(msg), (uint32_t)st.tx_count);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);

    /* RX error: byte delivered, error returned (FE). */
    mdrv_fake_uart_set_loopback(first_id(), false);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0x5AU, MDRV_UART_PSTAT_FE));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_FRAMING, mdrv_uart_read(&u, out, 1U, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0x5AU, (uint32_t)out[0]);
    /* PE and ORE priorities: ORE > FE > PE. */
    (void)mdrv_fake_uart_inject_rx(first_id(), 0x61U, MDRV_UART_PSTAT_PE);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_PARITY, mdrv_uart_read(&u, out, 1U, 10U));
    (void)mdrv_fake_uart_inject_rx(first_id(), 0x62U,
                                   MDRV_UART_PSTAT_ORE | MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_PE);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_OVERRUN, mdrv_uart_read(&u, out, 1U, 10U));

    /* TX stall -> timeout, handle stays initialised and reusable. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_tx_stall_polls(first_id(), 1000U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT,
                            mdrv_uart_write(&u, msg, sizeof(msg), MDRV_TIMEOUT_NONBLOCKING));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_tx_stall_polls(first_id(), 0U));
    /* RX without data and timeout 0 -> TIMEOUT. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT,
                            mdrv_uart_read(&u, out, 1U, MDRV_TIMEOUT_NONBLOCKING));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_irq_async_and_abort(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    cfg = cfg_poll();
    static const uint8_t msg[4] = {1U, 2U, 3U, 4U};
    static uint8_t rx[4];
    static mdrv_fake_uart_stats_t st;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_IRQ;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Async write: zero-length OK no callback; normal completes once */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, msg, 0U));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, msg, sizeof(msg)));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_uart_write_async(&u, msg, sizeof(msg)));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_uart_write(&u, msg, 1U, 10U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_TRUE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));

    /* Async read: inject bytes and trigger IRQ until complete */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    for (uint32_t i = 0U; i < sizeof(rx); i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), msg[i], 0U));
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    }
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_MEM_EQ(msg, rx, sizeof(rx));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));

    /* Error byte during async read: byte delivered + ERROR callback once. */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, 1U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0x77U, MDRV_UART_PSTAT_FE));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ERROR, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_FRAMING, g_cb.last_status);
    MDRV_TEST_ASSERT_EQ_U32(0x77U, (uint32_t)rx[0]);

    /* Abort while active -> ABORTED once in task context; idle abort no cb. */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, msg, sizeof(msg)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_abort(&u, (mdrv_dir_t)9));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));

    /* deinit while active: ABORTED once then clean */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, msg, sizeof(msg)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    /* Calls on deinitialised handle -> STATE */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_write_async(&u, msg, 1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_abort(&u, MDRV_DIR_TX));
}

static void test_uart_irq_ring_wrap_and_count_read(void) {
    static mdrv_uart_t u;
    static uint8_t ring[4];
    static uint8_t out[8];
    static mdrv_uart_config_t cfg;
    cfg = cfg_poll();
    size_t got = 0U;
    reset_fixture();
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    cfg.rx_mode = MDRV_XFER_IRQ;
    cfg.rx_ring = ring;
    cfg.rx_ring_len = sizeof(ring);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_uart_rx_ring_count(&u));

    /* Fill ring with wrap: 6 bytes over capacity 4 -> overrun callback. */
    for (uint8_t i = 0U; i < 4U; i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), (uint8_t)(0x10U + i), 0U));
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    }
    MDRV_TEST_ASSERT_EQ_SIZE(4U, mdrv_uart_rx_ring_count(&u));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0xEEU, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_OVERRUN, g_cb.last_status);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ERROR, g_cb.last_event);
    MDRV_TEST_ASSERT_EQ_SIZE(4U, mdrv_uart_rx_ring_count(&u));

    /* Read 2 from ring, push 2 more (wrap), read rest. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_rx_ring_read(&u, out, 2U, &got));
    MDRV_TEST_ASSERT_EQ_SIZE(2U, got);
    MDRV_TEST_ASSERT_EQ_U32(0x10U, (uint32_t)out[0]);
    MDRV_TEST_ASSERT_EQ_U32(0x11U, (uint32_t)out[1]);
    for (uint8_t i = 0U; i < 2U; i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), (uint8_t)(0x20U + i), 0U));
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    }
    MDRV_TEST_ASSERT_EQ_SIZE(4U, mdrv_uart_rx_ring_count(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_rx_ring_read(&u, out, 4U, &got));
    MDRV_TEST_ASSERT_EQ_SIZE(4U, got);
    MDRV_TEST_ASSERT_EQ_U32(0x12U, (uint32_t)out[0]);
    MDRV_TEST_ASSERT_EQ_U32(0x13U, (uint32_t)out[1]);
    MDRV_TEST_ASSERT_EQ_U32(0x20U, (uint32_t)out[2]);
    MDRV_TEST_ASSERT_EQ_U32(0x21U, (uint32_t)out[3]);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_uart_rx_ring_count(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_rx_ring_read(&u, out, 1U, NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_rx_ring_read(NULL, out, 0U, &got));
    /* Error byte in ring mode dropped from ring + ERROR callback. */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0x99U, MDRV_UART_PSTAT_PE));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_PARITY, g_cb.last_status);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_uart_rx_ring_count(&u));
    /* Blocking read with ring takes buffered bytes first. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0x44U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read(&u, out, 1U, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0x44U, (uint32_t)out[0]);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_dma_engines(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[8];
    static MDRV_DMA_BUFFER uint8_t rx[8];
    static mdrv_uart_config_t cfg;
    cfg = cfg_poll();
    static mdrv_dma_config_t tcfg;
    tcfg = (mdrv_dma_config_t)MDRV_DMA_CONFIG_DEFAULT;
    static mdrv_dma_config_t rcfg;
    rcfg = (mdrv_dma_config_t)MDRV_DMA_CONFIG_DEFAULT;
    static mdrv_dma_route_t r;
    static mdrv_fake_dma_stats_t dst;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(first_id(), MDRV_DIR_TX, &r));
    tcfg.ctrl = r.ctrl;
    tcfg.channel = r.channel;
    tcfg.request = r.request;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&txd, &tcfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(first_id(), MDRV_DIR_RX, &r));
    rcfg.ctrl = r.ctrl;
    rcfg.channel = r.channel;
    rcfg.request = r.request;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&rxd, &rcfg));

    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));
    for (uint8_t i = 0U; i < 4U; i++) {
        tx[i] = (uint8_t)(0xA0U + i);
    }

    /* Async DMA TX: DMA TC fires -> wait for USART TC via scripted IRQ. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, 4U));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(1U, dst.start_calls);
    /* DMA IRQ completes TX DMA; USART TC is already set (fake) -> completes
     * once through the TX callback. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)tcfg.ctrl, tcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));

    /* DMA RX: TC from DMA completes with RX callback. */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, 4U));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)rcfg.ctrl, rcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));

    /* Blocking DMA write with timeout 0: starts, returns TIMEOUT, stops. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT,
                            mdrv_uart_write(&u, tx, 4U, MDRV_TIMEOUT_NONBLOCKING));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));

    /* DMA error -> ERROR callback with MDRV_ERR_DMA. */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, 4U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)rcfg.ctrl, rcfg.channel,
                                                    MDRV_FAKE_DMA_EV_ERROR));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, g_cb.last_status);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ERROR, g_cb.last_event);

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}


static void test_uart_timeouts_and_dma_edge_cases(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[8];
    static MDRV_DMA_BUFFER uint8_t rx[8];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_dma_route_t r;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    size_t got = 0U;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;

    /* Poll-mode TX timeout with TXE stalled (non-blocking + blocking timeout). */
    cfg = cfg_poll();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_tx_stall_polls(first_id(), 500U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT,
                            mdrv_uart_write(&u, tx, 2U, MDRV_TIMEOUT_NONBLOCKING));
    mdrv_test_tick_reset(5U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_write(&u, tx, 2U, 3U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_tx_stall_polls(first_id(), 0U));
    /* RX poll timeout with finite deadline and no data. */
    mdrv_test_tick_reset(10U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_read(&u, rx, 2U, 3U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT,
                            mdrv_uart_read(&u, rx, 2U, MDRV_TIMEOUT_NONBLOCKING));
    /* IRQ polling mode async -> UNSUPPORTED */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED, mdrv_uart_write_async(&u, tx, 2U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED, mdrv_uart_read_async(&u, rx, 2U));
    /* ring read with NULL u / invalid handle / zero len */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_rx_ring_read(NULL, rx, 0U, &got));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_uart_rx_ring_count(NULL));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));

    /* IRQ-mode TX timeout (blocking) stops hardware; abort RX once. */
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_IRQ;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));
    mdrv_test_tick_reset(20U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT,
                            mdrv_uart_write(&u, tx, 2U, MDRV_TIMEOUT_NONBLOCKING));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_read(&u, rx, 1U, 2U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, 1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));

    /* DMA mode blocking with scripted TC and with DMA error. */
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(first_id(), MDRV_DIR_TX, &r));
    tcfg = (mdrv_dma_config_t)MDRV_DMA_CONFIG_DEFAULT;
    tcfg.ctrl = r.ctrl;
    tcfg.channel = r.channel;
    tcfg.request = r.request;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&txd, &tcfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(first_id(), MDRV_DIR_RX, &r));
    rcfg = (mdrv_dma_config_t)MDRV_DMA_CONFIG_DEFAULT;
    rcfg.ctrl = r.ctrl;
    rcfg.channel = r.channel;
    rcfg.request = r.request;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));
    /* simulate DMA write error on start -> returns error and leaves idle */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_DMA));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, mdrv_uart_write(&u, tx, 2U, 10U));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_DMA));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, mdrv_uart_read(&u, rx, 2U, 10U));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    /* RX DMA error callback path */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, 2U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)rcfg.ctrl, rcfg.channel,
                                                    MDRV_FAKE_DMA_EV_ERROR));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, g_cb.last_status);
    /* TX DMA error callback path */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, 2U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)tcfg.ctrl, tcfg.channel,
                                                    MDRV_FAKE_DMA_EV_ERROR));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    (void)dst;
    /* deinit while DMA active aborts DMA and emits ABORTED once */
    mdrv_test_cb_reset(&g_cb);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, 2U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

/* --------------------------------------------------- P1 regression cases */

static void test_uart_irq_delayed_tc_keeps_tx_busy(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static const uint8_t msg[1] = {0x41U};
    static mdrv_fake_uart_stats_t st;
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_IRQ;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Delayed TC: the first IRQ shifts the byte but the transmitter is still
     * busy, so TX stays busy and no callback fires until the TC interrupt. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_tx_stall_polls(first_id(), 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, msg, sizeof(msg)));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, st.tx_count);
    MDRV_TEST_ASSERT_TRUE(st.tc_ie);
    MDRV_TEST_ASSERT_FALSE(st.txe_ie);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);

    /* TC arrives on a later IRQ: complete exactly once in ISR context. */
    (void)trigger_until_idle(&u, MDRV_DIR_TX, first_id(), 16U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb.last_status);
    MDRV_TEST_ASSERT_TRUE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_FALSE(st.tc_ie);
    MDRV_TEST_ASSERT_FALSE(st.txe_ie);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_irq_duplex_preserves_rx_irq(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static const uint8_t tx_msg[1] = {0x5AU};
    static uint8_t rx[2];
    static mdrv_fake_uart_stats_t st;
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_IRQ;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* RX and TX are active concurrently on the shared USART/NVIC line. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx_msg, sizeof(tx_msg)));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_TRUE(st.irq_enabled);
    MDRV_TEST_ASSERT_TRUE(st.rxne_ie);
    MDRV_TEST_ASSERT_TRUE(st.error_ie);

    /* TX completion must not mask the shared NVIC line or the RX sources. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_TRUE(st.irq_enabled);
    MDRV_TEST_ASSERT_TRUE(st.rxne_ie);
    MDRV_TEST_ASSERT_TRUE(st.error_ie);
    MDRV_TEST_ASSERT_FALSE(st.txe_ie);
    MDRV_TEST_ASSERT_FALSE(st.tc_ie);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));

    /* The still-active RX buffer receives both bytes and completes once. */
    clear_cb();
    for (uint32_t i = 0U; i < sizeof(rx); i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), (uint8_t)(0x30U + i), 0U));
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    }
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb.last_status);
    MDRV_TEST_ASSERT_EQ_U32(0x30U, (uint32_t)rx[0]);
    MDRV_TEST_ASSERT_EQ_U32(0x31U, (uint32_t)rx[1]);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_TRUE(st.irq_enabled);
    MDRV_TEST_ASSERT_TRUE(st.rxne_ie);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_irq_rx_error_terminates(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static uint8_t rx[4];
    static mdrv_fake_uart_stats_t st;
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_IRQ;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Error on the first byte of a 4-byte async read: the byte is delivered,
     * the read terminates with ERROR once and RX leaves busy. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0x0CU, MDRV_UART_PSTAT_FE));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ERROR, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_FRAMING, g_cb.last_status);
    MDRV_TEST_ASSERT_TRUE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_EQ_U32(0x0CU, (uint32_t)rx[0]);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    /* Later IRQs must not re-deliver the terminated transfer. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, st.rx_count);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_irq_rx_error_without_rxne(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static uint8_t rx[4];
    static mdrv_fake_uart_stats_t st;
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_IRQ;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Error flag without RXNE (external injected flag, no byte): rx_isr must
     * clear the flag and terminate the pending read with the error status. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_flags(first_id(), MDRV_UART_PSTAT_ORE));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ERROR, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_OVERRUN, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_TRUE(st.irq_enabled);

    /* Error-without-RXNE during a blocking read returns the error status and
     * never invokes the user callback. */
    clear_cb();
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_flags(first_id(), MDRV_UART_PSTAT_PE));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_script_wait_irq(first_id(), 0U, 1U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_PARITY, mdrv_uart_read(&u, rx, 1U, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_irq_rx_error_blocking_read(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static uint8_t rx[4];
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_IRQ;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Blocking IRQ-mode read returns the framing status (not TIMEOUT), still
     * delivers the byte, never calls the user callback and leaves RX idle. */
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0x0DU, MDRV_UART_PSTAT_FE));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_script_wait_irq(first_id(), 0U, 1U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_FRAMING, mdrv_uart_read(&u, rx, sizeof(rx), 10U));
    MDRV_TEST_ASSERT_EQ_U32(0x0DU, (uint32_t)rx[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_irq_tx_completion_does_not_consume_rx(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static const uint8_t tx_msg[1] = {0x55U};
    static uint8_t rx[2];
    static mdrv_fake_uart_stats_t st;
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_IRQ;
    cfg.rx_mode = MDRV_XFER_POLL;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* A byte is pending while RX is poll-owned (no IRQ read/ring): the TX-only
     * ISR path must not consume it, so it stays for the next read. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0x66U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx_msg, sizeof(tx_msg)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &st));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, st.rx_count);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.rx_get_calls);

    /* The queued byte is still delivered to a following blocking read. */
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read(&u, rx, 1U, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0x66U, (uint32_t)rx[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
}

static void test_uart_dma_tx_delayed_tc_no_replay(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[4];
    static MDRV_DMA_BUFFER uint8_t rx[4];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    tx[0] = 0xA1U;
    tx[1] = 0xA2U;
    tx[2] = 0xA3U;
    tx[3] = 0xA4U;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Model a transmitter still shifting the last frame, with RX DMA active
     * on the other route when the TX DMA TC interrupt fires. */
    MDRV_TEST_ASSERT_TRUE(prime_fake_tx_stall(first_id(), 8U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(first_id(), 0xC3U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)tcfg.ctrl, tcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.txe_ie);
    MDRV_TEST_ASSERT_TRUE(ust.tc_ie);
    MDRV_TEST_ASSERT_TRUE(ust.irq_enabled);
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    /* The RX DMA request was not clobbered by the TX DMA completion. */
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(1U, dst.start_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, dst.irq_ack_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);

    /* True TC completes TX once; the TXE path is never re-entered (no replay)
     * and the shared NVIC line / RX request stay active. */
    (void)trigger_until_idle(&u, MDRV_DIR_TX, first_id(), 16U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb.last_status);
    MDRV_TEST_ASSERT_TRUE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_EQ_U32(1U, ust.tx_put_calls); /* only the prime byte */
    MDRV_TEST_ASSERT_FALSE(ust.tc_ie);
    MDRV_TEST_ASSERT_FALSE(ust.txe_ie);
    MDRV_TEST_ASSERT_TRUE(ust.irq_enabled);
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(1U, dst.start_calls);
    MDRV_TEST_ASSERT_FALSE(dst.active);
    /* A further IRQ must not replay the transfer or call back again. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(first_id()));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_EQ_U32(1U, ust.tx_put_calls);

    /* RX DMA still completes once with its own data. */
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)rcfg.ctrl, rcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

static void test_uart_dma_duplex_preserves_both_directions(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[8];
    static MDRV_DMA_BUFFER uint8_t rx[8];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    for (uint8_t i = 0U; i < sizeof(tx); i++) {
        tx[i] = (uint8_t)(0x10U + i);
    }
    (void)memset(rx, 0, sizeof(rx));

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* TX DMA then RX DMA on distinct routes: both request lines stay set. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));

    /* Staggered TX DMA completion clears only TX; RX stays active. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)tcfg.ctrl, tcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);

    /* RX DMA completion copies the fake fill and clears RX only. */
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_set_rx_fill((uint32_t)rcfg.ctrl, rcfg.channel, tx,
                                                    sizeof(tx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)rcfg.ctrl, rcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb.last_status);
    MDRV_TEST_ASSERT_MEM_EQ(tx, rx, sizeof(tx));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);

    /* A TX start failure leaves a concurrently active RX untouched. */
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_DMA));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, mdrv_uart_write_async(&u, tx, 2U));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

static void test_uart_dma_staggered_abort_per_direction(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[4];
    static MDRV_DMA_BUFFER uint8_t rx[4];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    tx[0] = 0x01U;
    tx[1] = 0x02U;
    tx[2] = 0x03U;
    tx[3] = 0x04U;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* Both directions active, then abort only RX. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_FALSE(dst.active);
    /* Repeating the abort on the now-idle RX emits nothing. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* The still-active TX completes normally after the RX abort. */
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)tcfg.ctrl, tcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

/* Stuck-EN abort on RX (REQ-ARCH-DRV-003 section 2.5): the RX DMA channel
 * refuses to stop while TX DMA is active. A first abort returns TIMEOUT with
 * no ABORTED and keeps RX busy; a later retry that observes EN=0 emits
 * ABORTED exactly once, keeps the handle initialised, and TX stays active. */
static void test_uart_dma_abort_stop_timeout_retry(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[4];
    static MDRV_DMA_BUFFER uint8_t rx[4];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    tx[0] = 0x11U;
    tx[1] = 0x22U;
    tx[2] = 0x33U;
    tx[3] = 0x44U;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    mdrv_fake_dma_set_en_stuck((uint32_t)rcfg.ctrl, rcfg.channel, true);

    /* First abort: EN stuck -> TIMEOUT, no callback, RX stays busy/stuck. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1] == &u);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_FALSE(dst.irq_enabled);
    /* The opposite direction's DMA channel was not stopped or disabled. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_TRUE(dst.irq_enabled);

    /* EN clears: a retry emits ABORTED exactly once and keeps the handle. */
    mdrv_fake_dma_set_en_stuck((uint32_t)rcfg.ctrl, rcfg.channel, false);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1] == &u);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_FALSE(dst.active);

    /* Another retry is an idle no-op: still exactly one ABORTED. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* Abort the remaining TX direction: a second ABORTED, then clean deinit. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(2U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1] == NULL);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

/* Stuck-EN deinit on TX while RX is also active: the first deinit returns
 * TIMEOUT after stopping RX (RX gets its single ABORTED), keeps TX active,
 * the handle initialised and the owner slot claimed. When EN clears, a deinit
 * retry emits TX's ABORTED once, releases the slot and clears the handle. */
static void test_uart_dma_deinit_stop_timeout_retry(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[4];
    static MDRV_DMA_BUFFER uint8_t rx[4];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    tx[0] = 0x51U;
    tx[1] = 0x52U;
    tx[2] = 0x53U;
    tx[3] = 0x54U;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    mdrv_fake_dma_set_en_stuck((uint32_t)tcfg.ctrl, tcfg.channel, true);

    /* RX stops and reports its ABORTED; TX is stuck so deinit returns TIMEOUT
     * without releasing the slot or claiming the handle is clean. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1] == &u);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.initialized);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&txd));

    /* EN clears: the retry emits TX's ABORTED once, clears the handle and
     * releases the UART owner slot; further API calls report STATE. */
    mdrv_fake_dma_set_en_stuck((uint32_t)tcfg.ctrl, tcfg.channel, false);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_EQ_U32(2U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1] == NULL);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.initialized);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_FALSE(dst.active);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_write_async(&u, tx, 1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

/* Configure a UART with one or both DMA engines bound to the given handles
 * and assert that init is rejected with ARG before any hardware access. */
static void assert_dma_init_rejected(mdrv_uart_t *u, mdrv_dma_t *txd, mdrv_dma_t *rxd,
                                     mdrv_uart_id_t id, mdrv_status_t expected) {
    static mdrv_uart_config_t cfg;
    static mdrv_fake_uart_stats_t ust;
    cfg = cfg_poll();
    if (txd != NULL) {
        cfg.tx_mode = MDRV_XFER_DMA;
        cfg.tx_dma = txd;
    }
    if (rxd != NULL) {
        cfg.rx_mode = MDRV_XFER_DMA;
        cfg.rx_dma = rxd;
    }
    MDRV_TEST_ASSERT_STATUS(expected, mdrv_uart_init(u, id, &cfg));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(id, &ust));
    MDRV_TEST_ASSERT_FALSE(ust.initialized);
}

static void test_uart_dma_route_and_width_validation(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static mdrv_dma_route_t rt;
    static mdrv_dma_route_t rr;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_dma_stats_t dst;
    static mdrv_uart_config_t cfg;
    static mdrv_uart_config_t ecfg;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(first_id(), MDRV_DIR_TX, &rt));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(first_id(), MDRV_DIR_RX, &rr));

    /* Wrong width: 16-bit and 32-bit items are rejected on the TX route. */
    MDRV_TEST_ASSERT_TRUE(init_dma_on_route(first_id(), MDRV_DIR_TX, MDRV_DMA_WIDTH_16, &txd,
                                            &tcfg));
    assert_dma_init_rejected(&u, &txd, NULL, first_id(), MDRV_ERR_ARG);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_TRUE(init_dma_on_route(first_id(), MDRV_DIR_TX, MDRV_DMA_WIDTH_32, &txd,
                                            &tcfg));
    assert_dma_init_rejected(&u, &txd, NULL, first_id(), MDRV_ERR_ARG);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));

    /* Wrong route: the RX route handle is rejected for TX; the RX route
     * handle under TX mode with the TX handle under RX mode is rejected. */
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    assert_dma_init_rejected(&u, &rxd, NULL, first_id(), MDRV_ERR_ARG);
    /* Same handle for TX and RX is rejected (opposite route mismatch). */
    assert_dma_init_rejected(&u, &txd, &txd, first_id(), MDRV_ERR_ARG);
    assert_dma_init_rejected(&u, &rxd, &rxd, first_id(), MDRV_ERR_ARG);
    /* Swapped routes: TX handle bound as RX and RX handle bound as TX. */
    assert_dma_init_rejected(&u, &rxd, &txd, first_id(), MDRV_ERR_ARG);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));

    /* Wrong channel: a valid free channel that is not the TX route. */
    MDRV_TEST_ASSERT_TRUE(init_dma_raw((uint32_t)rt.ctrl, alt_dma_channel(rt.channel),
                                       rt.request, MDRV_DMA_WIDTH_8, &txd, &tcfg));
    assert_dma_init_rejected(&u, &txd, NULL, first_id(), MDRV_ERR_ARG);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));

#if !defined(MDRV_FAMILY_F1)
    /* Request/CHSEL mismatch on F4/H7. */
    MDRV_TEST_ASSERT_TRUE(init_dma_raw((uint32_t)rt.ctrl, rt.channel,
                                       (uint8_t)(rt.request + 1U), MDRV_DMA_WIDTH_8, &txd,
                                       &tcfg));
    assert_dma_init_rejected(&u, &txd, NULL, first_id(), MDRV_ERR_ARG);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    /* Wrong controller on the same stream number. */
    uint32_t other_ctrl = (rt.ctrl == MDRV_DMA1) ? (uint32_t)MDRV_DMA2 : (uint32_t)MDRV_DMA1;
    MDRV_TEST_ASSERT_TRUE(init_dma_raw(other_ctrl, rt.channel, rt.request, MDRV_DMA_WIDTH_8,
                                       &txd, &tcfg));
    assert_dma_init_rejected(&u, &txd, NULL, first_id(), MDRV_ERR_ARG);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
#else
    /* F1 has a fixed request mapping: cfg.request is ignored by the route
     * check, so a non-zero request still matches the TX route. */
    MDRV_TEST_ASSERT_TRUE(init_dma_raw((uint32_t)rt.ctrl, rt.channel, 7U, MDRV_DMA_WIDTH_8,
                                       &txd, &tcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
#endif

    /* An uninitialised DMA handle is a STATE error, not a route mismatch. */
    ecfg = cfg_poll();
    ecfg.tx_mode = MDRV_XFER_DMA;
    ecfg.tx_dma = &txd;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_init(&u, first_id(), &ecfg));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));

    /* Correct routes with 8-bit width are accepted and reach hardware only
     * at transfer time; a rejected route leaves start_calls at zero. */
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(0U, dst.start_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(0U, dst.start_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
    clear_cb();
}

static void test_uart_f4_sparse_id_uart6(void) {
#if defined(MDRV_FAMILY_F4)
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static mdrv_fake_uart_stats_t st;
    static uint8_t ring[4];
    cfg = cfg_poll();

    reset_fixture();
    clear_cb();
    /* USART6 is id 6 while MDRV_UART_MAX_INSTANCES is 3 on F4: the driver
     * must map sparse ids onto the 8-slot owner table. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, MDRV_UART6, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_init(&u, MDRV_UART6, &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[5] == &u);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[0] == NULL);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(MDRV_UART6, &st));
    MDRV_TEST_ASSERT_TRUE(st.initialized);
    MDRV_TEST_ASSERT_EQ_U32(100000000U, mdrv_uart_port_clock_hz(MDRV_UART6));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write(&u, (const uint8_t *)"A", 1U, 10U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(MDRV_UART6, &st));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, st.tx_count);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[5] == NULL);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(MDRV_UART6, &st));
    MDRV_TEST_ASSERT_FALSE(st.initialized);

    /* The released slot is reusable, including IRQ ring operation. */
    cfg.rx_mode = MDRV_XFER_IRQ;
    cfg.rx_ring = ring;
    cfg.rx_ring_len = sizeof(ring);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, MDRV_UART6, &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(MDRV_UART6, 0x7EU, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(MDRV_UART6));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_uart_rx_ring_count(&u));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(MDRV_UART6, &st));
    MDRV_TEST_ASSERT_TRUE(st.irq_enabled);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);

    /* Id 3 is not an F4 instance even though it is below UART6. */
    cfg = cfg_poll();
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&u, (mdrv_uart_id_t)3, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&u, (mdrv_uart_id_t)9, &cfg));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
#else
    /* Only F4 has the sparse id-6 instance; elsewhere id 6 is either absent
     * (F1) or a dense id (H7 USART6), never the sparse F4 slot. */
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART1));
#endif
}

static void test_uart_family_instances(void) {
    static mdrv_uart_t u;
    static mdrv_uart_config_t cfg;
    static const mdrv_uart_id_t ids[] = {
#if defined(MDRV_FAMILY_F1)
        MDRV_UART1, MDRV_UART2, MDRV_UART3
#elif defined(MDRV_FAMILY_F4)
        MDRV_UART1, MDRV_UART2, MDRV_UART6
#else
        MDRV_UART1, MDRV_UART2, MDRV_UART3, MDRV_UART4,
        MDRV_UART5, MDRV_UART6, MDRV_UART7, MDRV_UART8
#endif
    };
    cfg = cfg_poll();

    reset_fixture();
    clear_cb();
    for (size_t i = 0U; i < sizeof(ids) / sizeof(ids[0]); i++) {
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, ids[i], &cfg));
        MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[(uint32_t)ids[i] - 1U] == &u);
        MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_uart_init(&u, ids[i], &cfg));
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
        MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[(uint32_t)ids[i] - 1U] == NULL);
    }
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&u, (mdrv_uart_id_t)0, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_init(&u, (mdrv_uart_id_t)9, &cfg));

    /* Two different instances may be initialised at the same time. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, ids[0], &cfg));
    static mdrv_uart_t v;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&v, ids[1], &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&v));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
}

/* Stuck DMA start (EN not cleared before programming) is distinct from a
 * stuck stop: the DMA handle moves to STUCK and keeps its claim/buffer, the
 * UART direction stays active with no request line enabled, and the abort
 * retry reports ABORTED exactly once. Blocking calls never call back. */
static void test_uart_dma_tx_start_timeout_retains_claim(void) {
    static mdrv_uart_t u;
    static mdrv_uart_t other_u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static mdrv_dma_t other_d;
    static MDRV_DMA_BUFFER uint8_t tx[8];
    static MDRV_DMA_BUFFER uint8_t rx[8];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    tx[0] = 0x71U;
    tx[1] = 0x72U;
    tx[2] = 0x73U;
    tx[3] = 0x74U;
    (void)memset(rx, 0, sizeof(rx));

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* TX DMA start times out (EN did not clear): the DMA handle is STUCK and
     * the UART TX stays active; DMAT is not enabled for a rejected start. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_TIMEOUT));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1U] == &u);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)tcfg.ctrl][tcfg.channel] == &txd);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(1U, dst.start_calls);
    MDRV_TEST_ASSERT_FALSE(dst.active);
    MDRV_TEST_ASSERT_FALSE(dst.irq_enabled);
    /* Claims stay exclusive while stuck: another handle cannot claim the DMA
     * channel or the UART instance. */
    static mdrv_dma_config_t ocfg;
    ocfg = tcfg;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_init(&other_d, &ocfg));
    static mdrv_uart_config_t oucfg;
    oucfg = cfg;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_uart_init(&other_u, first_id(), &oucfg));

    /* Abort retry observes EN=0: one ABORTED, claims released for reuse. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    /* Repeating the abort on the now-idle direction emits nothing. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* The handle is reusable: a fresh TX DMA transfer is accepted on the
     * same channel and can be aborted with a single ABORTED. */
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, 2U));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(2U, dst.start_calls);
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));

    /* Blocking write with a stuck DMA start returns TIMEOUT, keeps TX busy
     * and never invokes the user callback, even when later aborted. */
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_TIMEOUT));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_write(&u, tx, 2U, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&txd));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

static void test_uart_dma_rx_start_timeout_retains_claim(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[8];
    static MDRV_DMA_BUFFER uint8_t rx[8];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;
    (void)memset(rx, 0, sizeof(rx));

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* TX DMA is accepted on its route; the RX start then times out. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_TIMEOUT));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&rxd));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1U] == &u);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)tcfg.ctrl][tcfg.channel] == &txd);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)rcfg.ctrl][rcfg.channel] == &rxd);
    /* DMAR is not enabled for the rejected RX start; the accepted TX request
     * on the opposite route is untouched. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(1U, dst.start_calls);
    MDRV_TEST_ASSERT_FALSE(dst.active);
    MDRV_TEST_ASSERT_FALSE(dst.irq_enabled);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_TRUE(dst.irq_enabled);

    /* Abort retry on RX emits exactly one ABORTED and leaves TX running. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&rxd));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_TRUE(ust.tx_dma);
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* The opposite TX DMA completes normally once. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_trigger_irq((uint32_t)tcfg.ctrl, tcfg.channel,
                                                    MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(2U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_BOTH));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

/* Stuck TX DMA start while RX DMA is active, then a stop timeout on the TX
 * abort retry: the first abort returns TIMEOUT with no callback and keeps TX
 * claimed; the second retry emits ABORTED exactly once, RX stays active with
 * its request line, and deinit aborts RX with the second ABORTED. */
static void test_uart_dma_stuck_start_parallel_stop_timeout(void) {
    static mdrv_uart_t u;
    static mdrv_dma_t txd;
    static mdrv_dma_t rxd;
    static MDRV_DMA_BUFFER uint8_t tx[8];
    static MDRV_DMA_BUFFER uint8_t rx[8];
    static mdrv_uart_config_t cfg;
    static mdrv_dma_config_t tcfg;
    static mdrv_dma_config_t rcfg;
    static mdrv_fake_uart_stats_t ust;
    static mdrv_fake_dma_stats_t dst;

    reset_fixture();
    clear_cb();
    MDRV_TEST_ASSERT_TRUE(init_dma_pair(first_id(), &txd, &tcfg, &rxd, &rcfg));
    cfg = cfg_poll();
    cfg.tx_mode = MDRV_XFER_DMA;
    cfg.rx_mode = MDRV_XFER_DMA;
    cfg.tx_dma = &txd;
    cfg.rx_dma = &rxd;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_init(&u, first_id(), &cfg));

    /* RX DMA accepted; TX DMA start times out. DMAT stays off, DMAR stays on. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_read_async(&u, rx, sizeof(rx)));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_TIMEOUT));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_write_async(&u, tx, sizeof(tx)));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)tcfg.ctrl, tcfg.channel, &dst));
    MDRV_TEST_ASSERT_EQ_U32(1U, dst.start_calls);
    MDRV_TEST_ASSERT_FALSE(dst.active);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_TRUE(dst.irq_enabled);

    /* Stop also times out on the first TX abort: no callback, still claimed. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_stop_status(MDRV_ERR_TIMEOUT));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1U] == &u);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)tcfg.ctrl][tcfg.channel] == &txd);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)rcfg.ctrl][rcfg.channel] == &rxd);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_TRUE(dst.irq_enabled);

    /* Retry observes EN=0: exactly one ABORTED for TX, RX untouched. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&txd));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_is_busy(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_is_busy(&u, MDRV_DIR_RX));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.tx_dma);
    MDRV_TEST_ASSERT_TRUE(ust.rx_dma);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)rcfg.ctrl, rcfg.channel, &dst));
    MDRV_TEST_ASSERT_TRUE(dst.active);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_abort(&u, MDRV_DIR_TX));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* Deinit aborts the still-active RX once and releases the slot. */
    clear_cb();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_deinit(&u));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb.last_status);
    MDRV_TEST_ASSERT_FALSE(g_cb.last_in_isr);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_owners[first_id() - 1U] == NULL);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&rxd));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust));
    MDRV_TEST_ASSERT_FALSE(ust.rx_dma);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&txd));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&rxd));
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"uart_baud_math_vectors", test_uart_baud_math_vectors},
        {"uart_init_validate_and_deinit", test_uart_init_validate_and_deinit},
        {"uart_poll_tx_rx_and_errors", test_uart_poll_tx_rx_and_errors},
        {"uart_irq_async_and_abort", test_uart_irq_async_and_abort},
        {"uart_irq_ring_wrap_and_count_read", test_uart_irq_ring_wrap_and_count_read},
        {"uart_dma_engines", test_uart_dma_engines},
        {"uart_timeouts_and_dma_edge_cases", test_uart_timeouts_and_dma_edge_cases},
        {"uart_irq_delayed_tc_keeps_tx_busy", test_uart_irq_delayed_tc_keeps_tx_busy},
        {"uart_irq_duplex_preserves_rx_irq", test_uart_irq_duplex_preserves_rx_irq},
        {"uart_irq_rx_error_terminates", test_uart_irq_rx_error_terminates},
        {"uart_irq_rx_error_without_rxne", test_uart_irq_rx_error_without_rxne},
        {"uart_irq_rx_error_blocking_read", test_uart_irq_rx_error_blocking_read},
        {"uart_irq_tx_completion_does_not_consume_rx",
         test_uart_irq_tx_completion_does_not_consume_rx},
        {"uart_dma_tx_delayed_tc_no_replay", test_uart_dma_tx_delayed_tc_no_replay},
        {"uart_dma_duplex_preserves_both_directions",
         test_uart_dma_duplex_preserves_both_directions},
        {"uart_dma_staggered_abort_per_direction",
         test_uart_dma_staggered_abort_per_direction},
        {"uart_dma_abort_stop_timeout_retry", test_uart_dma_abort_stop_timeout_retry},
        {"uart_dma_deinit_stop_timeout_retry", test_uart_dma_deinit_stop_timeout_retry},
        {"uart_dma_tx_start_timeout_retains_claim", test_uart_dma_tx_start_timeout_retains_claim},
        {"uart_dma_rx_start_timeout_retains_claim", test_uart_dma_rx_start_timeout_retains_claim},
        {"uart_dma_stuck_start_parallel_stop_timeout",
         test_uart_dma_stuck_start_parallel_stop_timeout},
        {"uart_dma_route_and_width_validation", test_uart_dma_route_and_width_validation},
        {"uart_f4_sparse_id_uart6", test_uart_f4_sparse_id_uart6},
        {"uart_family_instances", test_uart_family_instances},
    };
    mdrv_test_init(0x4D445256U);
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "uart_core");
}
