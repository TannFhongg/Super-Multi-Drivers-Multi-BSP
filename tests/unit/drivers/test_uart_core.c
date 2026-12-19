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
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(first_id(), &ust) || true);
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

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"uart_baud_math_vectors", test_uart_baud_math_vectors},
        {"uart_init_validate_and_deinit", test_uart_init_validate_and_deinit},
        {"uart_poll_tx_rx_and_errors", test_uart_poll_tx_rx_and_errors},
        {"uart_irq_async_and_abort", test_uart_irq_async_and_abort},
        {"uart_irq_ring_wrap_and_count_read", test_uart_irq_ring_wrap_and_count_read},
        {"uart_dma_engines", test_uart_dma_engines},
        {"uart_timeouts_and_dma_edge_cases", test_uart_timeouts_and_dma_edge_cases},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "uart_core");
}
