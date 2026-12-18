/*
 * @file startup.c
 * @brief Vector table, Reset_Handler and default handlers for h743vit6.
 *
 * Vector table layout follows the Armv7-M architecture (PM0214) and the
 * IRQn_Type list of the CMSIS device header stm32h743xx.h.
 * Reset sequence: board_early_init() (H7 supply config) -> copy .data from
 * flash -> zero .bss -> enable FPU (M4/M7) -> set VTOR -> board_init() -> main().
 * Interrupt handlers are weak aliases of Default_Handler; drivers and the BSP
 * override the ones they use. Reserved vector slots are 0.
 */

#include <stdint.h>

#include "mdrv/board.h"
#include "stm32h7xx.h"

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
void PVD_AVD_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 1 */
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
void FDCAN1_IT0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 19 */
void FDCAN2_IT0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 20 */
void FDCAN1_IT1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 21 */
void FDCAN2_IT1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 22 */
void EXTI9_5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 23 */
void TIM1_BRK_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 24 */
void TIM1_UP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 25 */
void TIM1_TRG_COM_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 26 */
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
void USART3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 39 */
void EXTI15_10_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 40 */
void RTC_Alarm_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 41 */
void TIM8_BRK_TIM12_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 43 */
void TIM8_UP_TIM13_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 44 */
void TIM8_TRG_COM_TIM14_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 45 */
void TIM8_CC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 46 */
void DMA1_Stream7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 47 */
void FMC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 48 */
void SDMMC1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 49 */
void TIM5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 50 */
void SPI3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 51 */
void UART4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 52 */
void UART5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 53 */
void TIM6_DAC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 54 */
void TIM7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 55 */
void DMA2_Stream0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 56 */
void DMA2_Stream1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 57 */
void DMA2_Stream2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 58 */
void DMA2_Stream3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 59 */
void DMA2_Stream4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 60 */
void ETH_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 61 */
void ETH_WKUP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 62 */
void FDCAN_CAL_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 63 */
void DMA2_Stream5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 68 */
void DMA2_Stream6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 69 */
void DMA2_Stream7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 70 */
void USART6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 71 */
void I2C3_EV_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 72 */
void I2C3_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 73 */
void OTG_HS_EP1_OUT_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 74 */
void OTG_HS_EP1_IN_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 75 */
void OTG_HS_WKUP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 76 */
void OTG_HS_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 77 */
void DCMI_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 78 */
void RNG_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 80 */
void FPU_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 81 */
void UART7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 82 */
void UART8_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 83 */
void SPI4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 84 */
void SPI5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 85 */
void SPI6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 86 */
void SAI1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 87 */
void LTDC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 88 */
void LTDC_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 89 */
void DMA2D_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 90 */
void SAI2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 91 */
void QUADSPI_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 92 */
void LPTIM1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 93 */
void CEC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 94 */
void I2C4_EV_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 95 */
void I2C4_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 96 */
void SPDIF_RX_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 97 */
void OTG_FS_EP1_OUT_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 98 */
void OTG_FS_EP1_IN_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 99 */
void OTG_FS_WKUP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 100 */
void OTG_FS_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 101 */
void DMAMUX1_OVR_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 102 */
void HRTIM1_Master_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 103 */
void HRTIM1_TIMA_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 104 */
void HRTIM1_TIMB_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 105 */
void HRTIM1_TIMC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 106 */
void HRTIM1_TIMD_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 107 */
void HRTIM1_TIME_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 108 */
void HRTIM1_FLT_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 109 */
void DFSDM1_FLT0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 110 */
void DFSDM1_FLT1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 111 */
void DFSDM1_FLT2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 112 */
void DFSDM1_FLT3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 113 */
void SAI3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 114 */
void SWPMI1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 115 */
void TIM15_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 116 */
void TIM16_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 117 */
void TIM17_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 118 */
void MDIOS_WKUP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 119 */
void MDIOS_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 120 */
void JPEG_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 121 */
void MDMA_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 122 */
void SDMMC2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 124 */
void HSEM1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 125 */
void ADC3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 127 */
void DMAMUX2_OVR_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 128 */
void BDMA_Channel0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 129 */
void BDMA_Channel1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 130 */
void BDMA_Channel2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 131 */
void BDMA_Channel3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 132 */
void BDMA_Channel4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 133 */
void BDMA_Channel5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 134 */
void BDMA_Channel6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 135 */
void BDMA_Channel7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 136 */
void COMP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 137 */
void LPTIM2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 138 */
void LPTIM3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 139 */
void LPTIM4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 140 */
void LPTIM5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 141 */
void LPUART1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 142 */
void CRS_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 144 */
void ECC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 145 */
void SAI4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 146 */
void WAKEUP_PIN_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 149 */

/* Vector table placed at the start of flash (.isr_vector in the linker script). */
__attribute__((section(".isr_vector"), used))
const uint32_t g_mdrv_vectors[16 + 150U] = {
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
    [16 + 1] = (uint32_t)(uintptr_t)PVD_AVD_IRQHandler,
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
    [16 + 19] = (uint32_t)(uintptr_t)FDCAN1_IT0_IRQHandler,
    [16 + 20] = (uint32_t)(uintptr_t)FDCAN2_IT0_IRQHandler,
    [16 + 21] = (uint32_t)(uintptr_t)FDCAN1_IT1_IRQHandler,
    [16 + 22] = (uint32_t)(uintptr_t)FDCAN2_IT1_IRQHandler,
    [16 + 23] = (uint32_t)(uintptr_t)EXTI9_5_IRQHandler,
    [16 + 24] = (uint32_t)(uintptr_t)TIM1_BRK_IRQHandler,
    [16 + 25] = (uint32_t)(uintptr_t)TIM1_UP_IRQHandler,
    [16 + 26] = (uint32_t)(uintptr_t)TIM1_TRG_COM_IRQHandler,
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
    [16 + 39] = (uint32_t)(uintptr_t)USART3_IRQHandler,
    [16 + 40] = (uint32_t)(uintptr_t)EXTI15_10_IRQHandler,
    [16 + 41] = (uint32_t)(uintptr_t)RTC_Alarm_IRQHandler,
    [16 + 43] = (uint32_t)(uintptr_t)TIM8_BRK_TIM12_IRQHandler,
    [16 + 44] = (uint32_t)(uintptr_t)TIM8_UP_TIM13_IRQHandler,
    [16 + 45] = (uint32_t)(uintptr_t)TIM8_TRG_COM_TIM14_IRQHandler,
    [16 + 46] = (uint32_t)(uintptr_t)TIM8_CC_IRQHandler,
    [16 + 47] = (uint32_t)(uintptr_t)DMA1_Stream7_IRQHandler,
    [16 + 48] = (uint32_t)(uintptr_t)FMC_IRQHandler,
    [16 + 49] = (uint32_t)(uintptr_t)SDMMC1_IRQHandler,
    [16 + 50] = (uint32_t)(uintptr_t)TIM5_IRQHandler,
    [16 + 51] = (uint32_t)(uintptr_t)SPI3_IRQHandler,
    [16 + 52] = (uint32_t)(uintptr_t)UART4_IRQHandler,
    [16 + 53] = (uint32_t)(uintptr_t)UART5_IRQHandler,
    [16 + 54] = (uint32_t)(uintptr_t)TIM6_DAC_IRQHandler,
    [16 + 55] = (uint32_t)(uintptr_t)TIM7_IRQHandler,
    [16 + 56] = (uint32_t)(uintptr_t)DMA2_Stream0_IRQHandler,
    [16 + 57] = (uint32_t)(uintptr_t)DMA2_Stream1_IRQHandler,
    [16 + 58] = (uint32_t)(uintptr_t)DMA2_Stream2_IRQHandler,
    [16 + 59] = (uint32_t)(uintptr_t)DMA2_Stream3_IRQHandler,
    [16 + 60] = (uint32_t)(uintptr_t)DMA2_Stream4_IRQHandler,
    [16 + 61] = (uint32_t)(uintptr_t)ETH_IRQHandler,
    [16 + 62] = (uint32_t)(uintptr_t)ETH_WKUP_IRQHandler,
    [16 + 63] = (uint32_t)(uintptr_t)FDCAN_CAL_IRQHandler,
    [16 + 68] = (uint32_t)(uintptr_t)DMA2_Stream5_IRQHandler,
    [16 + 69] = (uint32_t)(uintptr_t)DMA2_Stream6_IRQHandler,
    [16 + 70] = (uint32_t)(uintptr_t)DMA2_Stream7_IRQHandler,
    [16 + 71] = (uint32_t)(uintptr_t)USART6_IRQHandler,
    [16 + 72] = (uint32_t)(uintptr_t)I2C3_EV_IRQHandler,
    [16 + 73] = (uint32_t)(uintptr_t)I2C3_ER_IRQHandler,
    [16 + 74] = (uint32_t)(uintptr_t)OTG_HS_EP1_OUT_IRQHandler,
    [16 + 75] = (uint32_t)(uintptr_t)OTG_HS_EP1_IN_IRQHandler,
    [16 + 76] = (uint32_t)(uintptr_t)OTG_HS_WKUP_IRQHandler,
    [16 + 77] = (uint32_t)(uintptr_t)OTG_HS_IRQHandler,
    [16 + 78] = (uint32_t)(uintptr_t)DCMI_IRQHandler,
    [16 + 80] = (uint32_t)(uintptr_t)RNG_IRQHandler,
    [16 + 81] = (uint32_t)(uintptr_t)FPU_IRQHandler,
    [16 + 82] = (uint32_t)(uintptr_t)UART7_IRQHandler,
    [16 + 83] = (uint32_t)(uintptr_t)UART8_IRQHandler,
    [16 + 84] = (uint32_t)(uintptr_t)SPI4_IRQHandler,
    [16 + 85] = (uint32_t)(uintptr_t)SPI5_IRQHandler,
    [16 + 86] = (uint32_t)(uintptr_t)SPI6_IRQHandler,
    [16 + 87] = (uint32_t)(uintptr_t)SAI1_IRQHandler,
    [16 + 88] = (uint32_t)(uintptr_t)LTDC_IRQHandler,
    [16 + 89] = (uint32_t)(uintptr_t)LTDC_ER_IRQHandler,
    [16 + 90] = (uint32_t)(uintptr_t)DMA2D_IRQHandler,
    [16 + 91] = (uint32_t)(uintptr_t)SAI2_IRQHandler,
    [16 + 92] = (uint32_t)(uintptr_t)QUADSPI_IRQHandler,
    [16 + 93] = (uint32_t)(uintptr_t)LPTIM1_IRQHandler,
    [16 + 94] = (uint32_t)(uintptr_t)CEC_IRQHandler,
    [16 + 95] = (uint32_t)(uintptr_t)I2C4_EV_IRQHandler,
    [16 + 96] = (uint32_t)(uintptr_t)I2C4_ER_IRQHandler,
    [16 + 97] = (uint32_t)(uintptr_t)SPDIF_RX_IRQHandler,
    [16 + 98] = (uint32_t)(uintptr_t)OTG_FS_EP1_OUT_IRQHandler,
    [16 + 99] = (uint32_t)(uintptr_t)OTG_FS_EP1_IN_IRQHandler,
    [16 + 100] = (uint32_t)(uintptr_t)OTG_FS_WKUP_IRQHandler,
    [16 + 101] = (uint32_t)(uintptr_t)OTG_FS_IRQHandler,
    [16 + 102] = (uint32_t)(uintptr_t)DMAMUX1_OVR_IRQHandler,
    [16 + 103] = (uint32_t)(uintptr_t)HRTIM1_Master_IRQHandler,
    [16 + 104] = (uint32_t)(uintptr_t)HRTIM1_TIMA_IRQHandler,
    [16 + 105] = (uint32_t)(uintptr_t)HRTIM1_TIMB_IRQHandler,
    [16 + 106] = (uint32_t)(uintptr_t)HRTIM1_TIMC_IRQHandler,
    [16 + 107] = (uint32_t)(uintptr_t)HRTIM1_TIMD_IRQHandler,
    [16 + 108] = (uint32_t)(uintptr_t)HRTIM1_TIME_IRQHandler,
    [16 + 109] = (uint32_t)(uintptr_t)HRTIM1_FLT_IRQHandler,
    [16 + 110] = (uint32_t)(uintptr_t)DFSDM1_FLT0_IRQHandler,
    [16 + 111] = (uint32_t)(uintptr_t)DFSDM1_FLT1_IRQHandler,
    [16 + 112] = (uint32_t)(uintptr_t)DFSDM1_FLT2_IRQHandler,
    [16 + 113] = (uint32_t)(uintptr_t)DFSDM1_FLT3_IRQHandler,
    [16 + 114] = (uint32_t)(uintptr_t)SAI3_IRQHandler,
    [16 + 115] = (uint32_t)(uintptr_t)SWPMI1_IRQHandler,
    [16 + 116] = (uint32_t)(uintptr_t)TIM15_IRQHandler,
    [16 + 117] = (uint32_t)(uintptr_t)TIM16_IRQHandler,
    [16 + 118] = (uint32_t)(uintptr_t)TIM17_IRQHandler,
    [16 + 119] = (uint32_t)(uintptr_t)MDIOS_WKUP_IRQHandler,
    [16 + 120] = (uint32_t)(uintptr_t)MDIOS_IRQHandler,
    [16 + 121] = (uint32_t)(uintptr_t)JPEG_IRQHandler,
    [16 + 122] = (uint32_t)(uintptr_t)MDMA_IRQHandler,
    [16 + 124] = (uint32_t)(uintptr_t)SDMMC2_IRQHandler,
    [16 + 125] = (uint32_t)(uintptr_t)HSEM1_IRQHandler,
    [16 + 127] = (uint32_t)(uintptr_t)ADC3_IRQHandler,
    [16 + 128] = (uint32_t)(uintptr_t)DMAMUX2_OVR_IRQHandler,
    [16 + 129] = (uint32_t)(uintptr_t)BDMA_Channel0_IRQHandler,
    [16 + 130] = (uint32_t)(uintptr_t)BDMA_Channel1_IRQHandler,
    [16 + 131] = (uint32_t)(uintptr_t)BDMA_Channel2_IRQHandler,
    [16 + 132] = (uint32_t)(uintptr_t)BDMA_Channel3_IRQHandler,
    [16 + 133] = (uint32_t)(uintptr_t)BDMA_Channel4_IRQHandler,
    [16 + 134] = (uint32_t)(uintptr_t)BDMA_Channel5_IRQHandler,
    [16 + 135] = (uint32_t)(uintptr_t)BDMA_Channel6_IRQHandler,
    [16 + 136] = (uint32_t)(uintptr_t)BDMA_Channel7_IRQHandler,
    [16 + 137] = (uint32_t)(uintptr_t)COMP_IRQHandler,
    [16 + 138] = (uint32_t)(uintptr_t)LPTIM2_IRQHandler,
    [16 + 139] = (uint32_t)(uintptr_t)LPTIM3_IRQHandler,
    [16 + 140] = (uint32_t)(uintptr_t)LPTIM4_IRQHandler,
    [16 + 141] = (uint32_t)(uintptr_t)LPTIM5_IRQHandler,
    [16 + 142] = (uint32_t)(uintptr_t)LPUART1_IRQHandler,
    [16 + 144] = (uint32_t)(uintptr_t)CRS_IRQHandler,
    [16 + 145] = (uint32_t)(uintptr_t)ECC_IRQHandler,
    [16 + 146] = (uint32_t)(uintptr_t)SAI4_IRQHandler,
    [16 + 149] = (uint32_t)(uintptr_t)WAKEUP_PIN_IRQHandler,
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
