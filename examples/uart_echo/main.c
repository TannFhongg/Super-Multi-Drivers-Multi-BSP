/*
 * examples/uart_echo/main.c — UART echo example for all three boards.
 *
 * Echoes every byte received on USART1 back to the sender using the
 * configured engine (polling here; change tx_mode/rx_mode to MDRV_XFER_IRQ
 * to exercise the interrupt path). Uses public API only (mdrv/<header>.h + board.h).
 *
 * Wiring: USART1 TX PA9, RX PA10 (AF7 on H7; default pins on F1/F4) at
 * 115200 8N1. Connect a USB-UART adapter (TX/RX crossed, common GND) or the
 * on-board bridge if routed to PA9/PA10 (H743 DevEBox routing: see
 * docs/hw/pinmap-h743vit6.md; UNTESTED-HW).
 *
 * Hardware status: UNTESTED-HW (no HIL log for this example yet).
 */
#include <stddef.h>
#include <stdint.h>

#include "mdrv/board.h"
#include "mdrv/caps.h"
#include "mdrv/uart.h"

static mdrv_uart_t g_uart;

static void echo_cb(mdrv_uart_t *u, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    (void)u;
    (void)ev;
    (void)st;
    (void)ctx;
}

int main(void) {
    board_pinmux(MDRV_PERIPH_UART, (uint8_t)MDRV_UART1);

    mdrv_uart_config_t cfg = MDRV_UART_CONFIG_DEFAULT;
    cfg.baud = 115200U;
    cfg.format = MDRV_UART_FMT_8N1;
    cfg.tx_mode = MDRV_XFER_POLL;
    cfg.rx_mode = MDRV_XFER_POLL;
    cfg.cb = echo_cb;
    cfg.cb_ctx = NULL;

    if (mdrv_uart_init(&g_uart, MDRV_UART1, &cfg) != MDRV_OK) {
        board_led(BOARD_LED_STATUS, true);
        for (;;) {
            /* init failed: LED solid */
        }
    }
    uint8_t byte = 0U;
    for (;;) {
        mdrv_status_t st = mdrv_uart_read(&g_uart, &byte, 1U, MDRV_TIMEOUT_FOREVER);
        if (st == MDRV_OK) {
            mdrv_status_t wst = mdrv_uart_write(&g_uart, &byte, 1U, 100U);
            (void)wst;
        } else {
            /* framing/parity/overrun: byte still delivered when read; report error */
            board_led(BOARD_LED_STATUS, true);
        }
    }
}
