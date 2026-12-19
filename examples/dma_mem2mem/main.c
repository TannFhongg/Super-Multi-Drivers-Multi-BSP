/*
 * examples/dma_mem2mem/main.c — DMA memory-to-memory smoke example.
 *
 * Copies two .dma_buffer buffers through the DMA core on all three boards
 * (BluePill DMA1 fixed channel, BlackPill DMA2 stream + CHSEL, H743 DMA1/2
 * stream + DMAMUX1) and reports PASS/FAIL on the status LED and, when the UART
 * driver is enabled (MDRV_ENABLE_UART=ON), on USART1. With
 * MDRV_ENABLE_UART=OFF the DMA copy still runs and the result is shown on the
 * status LED only. Uses public API only (mdrv/<header>.h + board.h).
 *
 * Wiring: USART1 TX on PA9 (115200 8N1) to observe the serial report when
 * UART is enabled; the LED is the board status LED. No external wiring is
 * required for the DMA copy itself.
 *
 * Hardware status: UNTESTED-HW (no HIL log for this example yet).
 */
#include <stddef.h>
#include <stdint.h>

#include "mdrv/board.h"
#include "mdrv/caps.h"
#include "mdrv/dma.h"
#if defined(MDRV_ENABLE_UART) && MDRV_ENABLE_UART
#define EX_UART_REPORT 1
#include "mdrv/uart.h"
#else
#define EX_UART_REPORT 0
#endif

#define COPY_LEN 32U

static MDRV_DMA_BUFFER uint8_t g_src[COPY_LEN];
static MDRV_DMA_BUFFER uint8_t g_dst[COPY_LEN];

static mdrv_dma_t g_dma;
#if EX_UART_REPORT
static mdrv_uart_t g_uart;
#endif

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#define EX_DMA_CTRL MDRV_DMA1
#define EX_DMA_CHANNEL 1U /* channel 1..7 (fixed mapping) */
#define EX_DMA_REQUEST 0U /* ignored on F1 */
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
/* RM0383 §9.3.6: memory-to-memory transfers work on DMA2 only. */
#define EX_DMA_CTRL MDRV_DMA2
#define EX_DMA_CHANNEL 0U /* stream 0..7 */
#define EX_DMA_REQUEST 0U /* CHSEL 0..7 (unused for MEM2MEM) */
#else
/* H743: DMA1/DMA2 streams; DMAMUX request 0 = no request (MEM2MEM). */
#define EX_DMA_CTRL MDRV_DMA1
#define EX_DMA_CHANNEL 0U /* stream 0..7 */
#define EX_DMA_REQUEST 0U /* DMAMUX1 request line 0 = no request */
#endif

static void dma_done_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    (void)d;
    (void)ev;
    (void)st;
    (void)ctx;
}

#if EX_UART_REPORT
static void report(const char *text) {
    size_t n = 0U;
    while (text[n] != '\0') {
        n++;
    }
    mdrv_status_t wst = mdrv_uart_write(&g_uart, (const uint8_t *)text, n, 100U);
    (void)wst;
}
#endif

int main(void) {
    board_pinmux(MDRV_PERIPH_DMA, 1U);
#if EX_UART_REPORT
    board_pinmux(MDRV_PERIPH_UART, (uint8_t)MDRV_UART1);

    mdrv_uart_config_t ucfg = MDRV_UART_CONFIG_DEFAULT;
    ucfg.baud = 115200U;
    ucfg.format = MDRV_UART_FMT_8N1;
    mdrv_status_t ist = mdrv_uart_init(&g_uart, MDRV_UART1, &ucfg);
    (void)ist;
#endif

    for (uint32_t i = 0U; i < COPY_LEN; i++) {
        g_src[i] = (uint8_t)(0xA5U + i);
        g_dst[i] = 0U;
    }

    mdrv_dma_config_t dcfg = MDRV_DMA_CONFIG_DEFAULT;
    dcfg.ctrl = EX_DMA_CTRL;
    dcfg.channel = EX_DMA_CHANNEL;
    dcfg.request = EX_DMA_REQUEST;
    dcfg.width = MDRV_DMA_WIDTH_8;
    dcfg.priority = MDRV_DMA_PRIO_MEDIUM;
    dcfg.circular = false;
    dcfg.cb = dma_done_cb;
    dcfg.cb_ctx = NULL;

    mdrv_status_t st = mdrv_dma_buf_check(g_src, COPY_LEN);
    if (st == MDRV_OK) {
        st = mdrv_dma_buf_check(g_dst, COPY_LEN);
    }
    if (st == MDRV_OK) {
        st = mdrv_dma_init(&g_dma, &dcfg);
    }
    if (st == MDRV_OK) {
        /* MEM2MEM: periph_addr is the memory source (dma.h); mem is the
         * destination buffer. */
        st = mdrv_dma_start(&g_dma, MDRV_DMA_MEM2MEM, g_dst, (uint32_t)(uintptr_t)g_src,
                            (size_t)COPY_LEN);
    }
    if (st == MDRV_OK) {
        st = mdrv_dma_wait(&g_dma, 100U);
    }
    bool ok = (st == MDRV_OK);
    if (ok) {
        for (uint32_t i = 0U; i < COPY_LEN; i++) {
            if (g_dst[i] != (uint8_t)(0xA5U + i)) {
                ok = false;
                break;
            }
        }
    }
    mdrv_status_t dst = mdrv_dma_deinit(&g_dma);
    (void)dst;
    board_led(BOARD_LED_STATUS, ok);
#if EX_UART_REPORT
    report(ok ? "DMA MEM2MEM PASS\r\n" : "DMA MEM2MEM FAIL\r\n");
    mdrv_status_t ust = mdrv_uart_deinit(&g_uart);
    (void)ust;
#endif
    for (;;) {
        /* idle: LED keeps the result */
    }
}
