#include <cstdint>

extern "C" {
#include "cache.h"
#include "mdrv_cmsis.h"
#include "mdrv_reg_shim.h"
#include "mdrv_shadow_h7.h"
#include "mdrv_test.h"
#include "nvic.h"
#include "reg.h"
}

namespace {

void test_cpp17_shadow_h7_interop(void) {
    static const uint8_t tx_buf[16] = {0U};
    mdrv_reg_shim_reset();
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();

    /* rcc_periph.h is C11-only (_Static_assert / designated array init); drive RCC via reg.h. */
    reg_set_bits32(&RCC->APB2ENR, 1U << RCC_APB2ENR_USART1EN_Pos);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_uart_clock_enabled(0U));

    mdrv_shadow_h7_uart_set_busy(0U, true);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&USART1->ISR) & USART_ISR_BUSY_Msk) != 0U);
    mdrv_shadow_h7_uart_set_busy(0U, false);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->ISR) & USART_ISR_BUSY_Msk);

    nvic_enable_irq(static_cast<uint32_t>(USART1_IRQn));
    cache_dcache_clean(tx_buf, sizeof(tx_buf));
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"cpp17_shadow_h7_interop", test_cpp17_shadow_h7_interop},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "shadow_h7_cpp17");
}
