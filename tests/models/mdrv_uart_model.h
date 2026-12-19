#ifndef MDRV_UART_MODEL_H
#define MDRV_UART_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_MODEL_UART_ERR_NONE 0x00U
#define MDRV_MODEL_UART_ERR_PE   0x01U
#define MDRV_MODEL_UART_ERR_FE   0x02U
#define MDRV_MODEL_UART_ERR_NE   0x04U
#define MDRV_MODEL_UART_ERR_ORE  0x08U

typedef enum {
    MDRV_MODEL_FAM_F1 = 0,
    MDRV_MODEL_FAM_F4 = 1,
    MDRV_MODEL_FAM_H7 = 2
} mdrv_model_family_t;

typedef enum {
    MDRV_MODEL_EVT_NONE = 0,
    MDRV_MODEL_EVT_COMPLETE = 1,
    MDRV_MODEL_EVT_ERROR = 2,
    MDRV_MODEL_EVT_ABORTED = 3
} mdrv_model_event_t;

typedef struct {
    bool valid;
    uint8_t presc_code;
    uint16_t presc_div;
    uint32_t divisor_d;
    uint16_t brr;
    uint32_t actual_baud_floor;
    uint32_t err_permille_floor;
} mdrv_uart_baud_result_t;

typedef struct mdrv_uart_model mdrv_uart_model_t;

typedef void (*mdrv_uart_model_cb_t)(mdrv_model_event_t evt, uint8_t err_flags, void *ctx);

struct mdrv_uart_model {
    uint8_t *rx_buf;
    uint8_t *rx_err;
    size_t rx_cap;
    size_t rx_head;
    size_t rx_tail;
    size_t rx_count;

    bool ovrdis;
    bool loopback;
    bool idle_pending;
    bool ore_pending;
    mdrv_uart_model_t *peer;

    const uint8_t *tx_src;
    size_t tx_len;
    size_t tx_pos;
    bool tx_active;

    uint32_t complete_count;
    uint32_t error_count;
    uint32_t aborted_count;
    mdrv_model_event_t last_event;
    uint8_t last_err_flags;
    mdrv_uart_model_cb_t cb;
    void *cb_ctx;
};

/* Independent RM0008 / RM0383 / RM0433 integer baud math. */
bool mdrv_uart_model_compute_brr(mdrv_model_family_t family, uint32_t f_ck_hz, uint32_t baud,
                                 bool over8, mdrv_uart_baud_result_t *out);

/* Independent RM0008 Table 78 / RM0383 Tables 27-28 / RM0433 Table 124 conflict check. */
bool mdrv_dma_model_conflicts(mdrv_model_family_t family, uint8_t ctrl_a, uint8_t stream_or_ch_a,
                              uint8_t ctrl_b, uint8_t stream_or_ch_b);

/* Stateful UART wire / FIFO / fault model. Caller owns rx_buf and rx_err arrays. */
bool mdrv_uart_model_init(mdrv_uart_model_t *m, uint8_t *rx_buf, uint8_t *rx_err, size_t rx_cap,
                          bool ovrdis);
void mdrv_uart_model_set_callback(mdrv_uart_model_t *m, mdrv_uart_model_cb_t cb, void *ctx);
void mdrv_uart_model_set_loopback(mdrv_uart_model_t *m, bool enable);
void mdrv_uart_model_connect_peer(mdrv_uart_model_t *m, mdrv_uart_model_t *peer);

bool mdrv_uart_model_rx_inject(mdrv_uart_model_t *m, uint8_t byte, uint8_t err_flags);
bool mdrv_uart_model_rx_pop(mdrv_uart_model_t *m, uint8_t *out_byte, uint8_t *out_err);
void mdrv_uart_model_inject_idle(mdrv_uart_model_t *m);
bool mdrv_uart_model_take_idle(mdrv_uart_model_t *m);
bool mdrv_uart_model_take_ore(mdrv_uart_model_t *m);

bool mdrv_uart_model_tx_start(mdrv_uart_model_t *m, const uint8_t *data, size_t len);
size_t mdrv_uart_model_tx_step(mdrv_uart_model_t *m, size_t max_bytes, uint8_t inject_err);
bool mdrv_uart_model_tx_abort(mdrv_uart_model_t *m);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_UART_MODEL_H */
