/* mdrv_cmsis.h — single include point for the CMSIS device header of the build family.
 *
 * Private to src/port/ and boards/; never included by portable drivers.
 * Exactly one of MDRV_FAMILY_F1, MDRV_FAMILY_F4, MDRV_FAMILY_H7 must be defined
 * to 1 (CMake sets it).  Selecting none or more than one is a compile-time error.
 * Under MDRV_HOST_TEST the host build places shadow CMSIS headers earlier on the
 * include path with the same file names, so register base pointers resolve to
 * host RAM blocks; the shadow headers must still define the selected family's
 * device header name and the register type/bit-position macros used by
 * src/port/common.
 */
#ifndef MDRV_PORT_COMMON_MDRV_CMSIS_H
#define MDRV_PORT_COMMON_MDRV_CMSIS_H

#if (((defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1) ? 1 : 0) + \
     ((defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4) ? 1 : 0) + \
     ((defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7) ? 1 : 0)) != 1
#error "mdrv: define exactly one of MDRV_FAMILY_F1, MDRV_FAMILY_F4, MDRV_FAMILY_H7 to 1"
#endif

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#ifndef STM32F103xB
#define STM32F103xB 1
#endif
#include "stm32f1xx.h"
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
#ifndef STM32F411xE
#define STM32F411xE 1
#endif
#include "stm32f4xx.h"
#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
#ifndef STM32H743xx
#define STM32H743xx 1
#endif
#include "stm32h7xx.h"
#endif

#endif /* MDRV_PORT_COMMON_MDRV_CMSIS_H */
