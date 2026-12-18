/*
 * @file startup.c
 * @brief Vector table, Reset_Handler and default handlers for blackpill.
 *
 * Vector table layout follows the Armv7-M architecture (PM0214) and the
 * IRQn_Type list of the CMSIS device header stm32f411xe.h.
 * Reset sequence: board_early_init() (H7 supply config) -> copy .data from
 * flash -> zero .bss -> enable FPU (M4/M7) -> set VTOR -> board_init() -> main().
 * Interrupt handlers are weak aliases of Default_Handler; drivers and the BSP
 * override the ones they use. Reserved vector slots are 0.
 */

#include <stdint.h>

#include "mdrv/board.h"
#include "stm32f4xx.h"

extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

int main(void);
void Reset_Handler(void);
void Default_Handler(void);

/* Core exception handlers (weak aliases; override with a strong definition). */
void NMI_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Non-maskable interrupt */
void HardFault_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Hard fault */
void MemManage_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Memory management fault */
void BusFault_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Bus fault */
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Usage fault */
void SVC_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Supervisor call */
void DebugMon_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Debug monitor */
void PendSV_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Pendable service call */
void SysTick_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* System tick timer */

/* Peripheral interrupt handlers from the CMSIS IRQn_Type list. */
void WWDG_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 0 */
void PVD_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 1 */
void TAMP_STAMP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 2 */
void RTC_WKUP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 3 */
void FLASH_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 4 */
void RCC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 5 */
void EXTI0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 6 */
void EXTI1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 7 */
void EXTI2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 8 */
void EXTI3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 9 */
void EXTI4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 10 */
void DMA1_Stream0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 11 */
void DMA1_Stream1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 12 */
void DMA1_Stream2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 13 */
void DMA1_Stream3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 14 */
void DMA1_Stream4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 15 */
void DMA1_Stream5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 16 */
void DMA1_Stream6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 17 */
void ADC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 18 */
void EXTI9_5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 23 */
void TIM1_BRK_TIM9_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 24 */
void TIM1_UP_TIM10_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 25 */
void TIM1_TRG_COM_TIM11_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 26 */
void TIM1_CC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 27 */
void TIM2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 28 */
void TIM3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 29 */
void TIM4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 30 */
void I2C1_EV_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 31 */
void I2C1_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 32 */
void I2C2_EV_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 33 */
void I2C2_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 34 */
void SPI1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 35 */
void SPI2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 36 */
void USART1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 37 */
void USART2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 38 */
void EXTI15_10_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 40 */
void RTC_Alarm_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 41 */
void OTG_FS_WKUP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 42 */
void DMA1_Stream7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 47 */
void SDIO_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 49 */
void TIM5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 50 */
void SPI3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 51 */
void DMA2_Stream0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 56 */
void DMA2_Stream1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 57 */
void DMA2_Stream2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 58 */
void DMA2_Stream3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 59 */
void DMA2_Stream4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 60 */
void OTG_FS_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 67 */
void DMA2_Stream5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 68 */
void DMA2_Stream6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 69 */
void DMA2_Stream7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 70 */
void USART6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 71 */
void I2C3_EV_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 72 */
void I2C3_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 73 */
void FPU_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 81 */
void SPI4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 84 */

/* Vector table placed at the start of flash (.isr_vector in the linker script). */
__attribute__((section(".isr_vector"), used))
const uint32_t g_mdrv_vectors[16 + 85U] = {
    [0] = (uint32_t)(uintptr_t)&_estack,
    [1] = (uint32_t)(uintptr_t)Reset_Handler,
    [2] = (uint32_t)(uintptr_t)NMI_Handler,
    [3] = (uint32_t)(uintptr_t)HardFault_Handler,
    [4] = (uint32_t)(uintptr_t)MemManage_Handler,
    [5] = (uint32_t)(uintptr_t)BusFault_Handler,
    [6] = (uint32_t)(uintptr_t)UsageFault_Handler,
    [11] = (uint32_t)(uintptr_t)SVC_Handler,
    [12] = (uint32_t)(uintptr_t)DebugMon_Handler,
    [14] = (uint32_t)(uintptr_t)PendSV_Handler,
    [15] = (uint32_t)(uintptr_t)SysTick_Handler,
    [16 + 0] = (uint32_t)(uintptr_t)WWDG_IRQHandler,
    [16 + 1] = (uint32_t)(uintptr_t)PVD_IRQHandler,
    [16 + 2] = (uint32_t)(uintptr_t)TAMP_STAMP_IRQHandler,
    [16 + 3] = (uint32_t)(uintptr_t)RTC_WKUP_IRQHandler,
    [16 + 4] = (uint32_t)(uintptr_t)FLASH_IRQHandler,
    [16 + 5] = (uint32_t)(uintptr_t)RCC_IRQHandler,
    [16 + 6] = (uint32_t)(uintptr_t)EXTI0_IRQHandler,
    [16 + 7] = (uint32_t)(uintptr_t)EXTI1_IRQHandler,
    [16 + 8] = (uint32_t)(uintptr_t)EXTI2_IRQHandler,
    [16 + 9] = (uint32_t)(uintptr_t)EXTI3_IRQHandler,
    [16 + 10] = (uint32_t)(uintptr_t)EXTI4_IRQHandler,
    [16 + 11] = (uint32_t)(uintptr_t)DMA1_Stream0_IRQHandler,
    [16 + 12] = (uint32_t)(uintptr_t)DMA1_Stream1_IRQHandler,
    [16 + 13] = (uint32_t)(uintptr_t)DMA1_Stream2_IRQHandler,
    [16 + 14] = (uint32_t)(uintptr_t)DMA1_Stream3_IRQHandler,
    [16 + 15] = (uint32_t)(uintptr_t)DMA1_Stream4_IRQHandler,
    [16 + 16] = (uint32_t)(uintptr_t)DMA1_Stream5_IRQHandler,
    [16 + 17] = (uint32_t)(uintptr_t)DMA1_Stream6_IRQHandler,
    [16 + 18] = (uint32_t)(uintptr_t)ADC_IRQHandler,
    [16 + 23] = (uint32_t)(uintptr_t)EXTI9_5_IRQHandler,
    [16 + 24] = (uint32_t)(uintptr_t)TIM1_BRK_TIM9_IRQHandler,
    [16 + 25] = (uint32_t)(uintptr_t)TIM1_UP_TIM10_IRQHandler,
    [16 + 26] = (uint32_t)(uintptr_t)TIM1_TRG_COM_TIM11_IRQHandler,
    [16 + 27] = (uint32_t)(uintptr_t)TIM1_CC_IRQHandler,
    [16 + 28] = (uint32_t)(uintptr_t)TIM2_IRQHandler,
    [16 + 29] = (uint32_t)(uintptr_t)TIM3_IRQHandler,
    [16 + 30] = (uint32_t)(uintptr_t)TIM4_IRQHandler,
    [16 + 31] = (uint32_t)(uintptr_t)I2C1_EV_IRQHandler,
    [16 + 32] = (uint32_t)(uintptr_t)I2C1_ER_IRQHandler,
    [16 + 33] = (uint32_t)(uintptr_t)I2C2_EV_IRQHandler,
    [16 + 34] = (uint32_t)(uintptr_t)I2C2_ER_IRQHandler,
    [16 + 35] = (uint32_t)(uintptr_t)SPI1_IRQHandler,
    [16 + 36] = (uint32_t)(uintptr_t)SPI2_IRQHandler,
    [16 + 37] = (uint32_t)(uintptr_t)USART1_IRQHandler,
    [16 + 38] = (uint32_t)(uintptr_t)USART2_IRQHandler,
    [16 + 40] = (uint32_t)(uintptr_t)EXTI15_10_IRQHandler,
    [16 + 41] = (uint32_t)(uintptr_t)RTC_Alarm_IRQHandler,
    [16 + 42] = (uint32_t)(uintptr_t)OTG_FS_WKUP_IRQHandler,
    [16 + 47] = (uint32_t)(uintptr_t)DMA1_Stream7_IRQHandler,
    [16 + 49] = (uint32_t)(uintptr_t)SDIO_IRQHandler,
    [16 + 50] = (uint32_t)(uintptr_t)TIM5_IRQHandler,
    [16 + 51] = (uint32_t)(uintptr_t)SPI3_IRQHandler,
    [16 + 56] = (uint32_t)(uintptr_t)DMA2_Stream0_IRQHandler,
    [16 + 57] = (uint32_t)(uintptr_t)DMA2_Stream1_IRQHandler,
    [16 + 58] = (uint32_t)(uintptr_t)DMA2_Stream2_IRQHandler,
    [16 + 59] = (uint32_t)(uintptr_t)DMA2_Stream3_IRQHandler,
    [16 + 60] = (uint32_t)(uintptr_t)DMA2_Stream4_IRQHandler,
    [16 + 67] = (uint32_t)(uintptr_t)OTG_FS_IRQHandler,
    [16 + 68] = (uint32_t)(uintptr_t)DMA2_Stream5_IRQHandler,
    [16 + 69] = (uint32_t)(uintptr_t)DMA2_Stream6_IRQHandler,
    [16 + 70] = (uint32_t)(uintptr_t)DMA2_Stream7_IRQHandler,
    [16 + 71] = (uint32_t)(uintptr_t)USART6_IRQHandler,
    [16 + 72] = (uint32_t)(uintptr_t)I2C3_EV_IRQHandler,
    [16 + 73] = (uint32_t)(uintptr_t)I2C3_ER_IRQHandler,
    [16 + 81] = (uint32_t)(uintptr_t)FPU_IRQHandler,
    [16 + 84] = (uint32_t)(uintptr_t)SPI4_IRQHandler,
};

/* Default handler for unexpected exceptions and interrupts. */
void Default_Handler(void) {
    for (;;) {
        /* Stay here; attach a debugger to inspect the stacked frame. */
    }
}

/*
 * Reset handler. Runs from flash after reset with interrupts masked.
 * FPU enable sequence for Cortex-M4F/M7: set CPACR/CPACR.CP10..11 = 0b11
 * (PM0214: CPACR register), then DSB/ISB (CMSIS __DSB/__ISB).
 */
void Reset_Handler(void) {
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;

    board_early_init();

    while (dst < &_edata) {
        *dst = *src;
        dst++;
        src++;
    }
    dst = &_sbss;
    while (dst < &_ebss) {
        *dst = 0U;
        dst++;
    }

    SCB->CPACR |= ((3UL << (10U * 2U)) | (3UL << (11U * 2U))); /* CP10, CP11 full access */
    __DSB();
    __ISB();

    SCB->VTOR = 0x08000000UL; /* vector table at flash base */
    __DSB();
    __ISB();

    board_init();

    (void)main();
    for (;;) {
    }
}
