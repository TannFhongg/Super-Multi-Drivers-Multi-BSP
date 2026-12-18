# cmake/toolchain-arm-none-eabi.cmake — Arm GNU Toolchain (arm-none-eabi-gcc) toolchain file.
# Owned by A1. CPU/FPU flags are selected per board in cmake/boards.cmake.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(NOT DEFINED MDRV_ARM_GCC)
  find_program(MDRV_ARM_GCC arm-none-eabi-gcc REQUIRED)
endif()
find_program(MDRV_ARM_OBJCOPY arm-none-eabi-objcopy REQUIRED)
find_program(MDRV_ARM_SIZE arm-none-eabi-size REQUIRED)
find_program(MDRV_ARM_NM arm-none-eabi-nm REQUIRED)

set(CMAKE_C_COMPILER "${MDRV_ARM_GCC}")
set(CMAKE_ASM_COMPILER "${MDRV_ARM_GCC}")
set(CMAKE_C_COMPILER_TARGET arm-none-eabi)
set(CMAKE_ASM_COMPILER_TARGET arm-none-eabi)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Firmware links with -nostdlib and its own startup/linker script.
set(CMAKE_C_LINK_EXECUTABLE
    "<CMAKE_C_COMPILER> <FLAGS> <CMAKE_C_LINK_FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> <LINK_LIBRARIES>")
