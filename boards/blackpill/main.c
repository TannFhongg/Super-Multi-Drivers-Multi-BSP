/*
 * main.c — P0 boot skeleton application for BlackPill.
 *
 * Reset_Handler calls board_early_init(), sets up .data/.bss and the FPU, then
 * board_init() (clock tree, SysTick, LED) and finally main(). This app blinks
 * the status LED every 500 ms using board_tick_ms() and the board LED contract.
 *
 * Hardware status: UNTESTED-HW (P0, no board was run).
 */
#include <stdint.h>

#include "mdrv/board.h"

int main(void);

int main(void) {
    uint32_t last = board_tick_ms();
    bool on = false;

    board_led(BOARD_LED_STATUS, on);
    for (;;) {
        uint32_t now = board_tick_ms();
        if ((uint32_t)(now - last) >= 500UL) {
            last = now;
            on = !on;
            board_led(BOARD_LED_STATUS, on);
        }
    }
}
