# cmake/boards.cmake — board metadata and `mdrv_add_board()` helper (owned by A1).
#
# `mdrv_board_info(<board>)` sets:
#   MDRV_BOARD_FAMILY        f1 | f4 | h7
#   MDRV_BOARD_MCU           STM32 part macro used by the CMSIS device header
#   MDRV_BOARD_CPU_FLAGS     -mcpu/-mthumb/-mfpu/-mfloat-abi list
#   MDRV_BOARD_LD_SCRIPT     linker script path
#   MDRV_BOARD_FLASH_KB      default flash size (bluepill overridable via MDRV_FLASH_KB)
#   MDRV_BOARD_RAM_KB        default RAM size
#   MDRV_BOARD_CMSIS_INCLUDE CMSIS device include directory
#   MDRV_BOARD_CMSIS_CORE    CMSIS-Core include directory

set(MDRV_BOARD_BLUEPILL bluepill)
set(MDRV_BOARD_BLACKPILL blackpill)
set(MDRV_BOARD_H743VIT6 h743vit6)
set(MDRV_BOARDS bluepill blackpill h743vit6)

function(mdrv_board_info board)
  # CMAKE_CURRENT_FUNCTION_LIST_DIR is the directory of this file at the time the
  # function was defined (cmake/), independent of the caller's list directory.
  get_filename_component(_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  set(_cmsis_core "${_root}/third_party/cmsis_core/Include")
  if(board STREQUAL "bluepill")
    set(MDRV_BOARD_FAMILY f1 PARENT_SCOPE)
    set(MDRV_BOARD_MCU STM32F103xB PARENT_SCOPE)
    set(MDRV_BOARD_CPU_FLAGS "-mcpu=cortex-m3;-mthumb" PARENT_SCOPE)
    set(MDRV_BOARD_LD_SCRIPT "${_root}/boards/bluepill/bluepill.ld" PARENT_SCOPE)
    set(MDRV_BOARD_FLASH_KB 64 PARENT_SCOPE)
    set(MDRV_BOARD_RAM_KB 20 PARENT_SCOPE)
    set(MDRV_BOARD_CMSIS_INCLUDE "${_root}/third_party/cmsis_device_f1/Include" PARENT_SCOPE)
    set(MDRV_BOARD_CMSIS_CORE "${_cmsis_core}" PARENT_SCOPE)
  elseif(board STREQUAL "blackpill")
    set(MDRV_BOARD_FAMILY f4 PARENT_SCOPE)
    set(MDRV_BOARD_MCU STM32F411xE PARENT_SCOPE)
    set(MDRV_BOARD_CPU_FLAGS "-mcpu=cortex-m4;-mthumb;-mfpu=fpv4-sp-d16;-mfloat-abi=hard" PARENT_SCOPE)
    set(MDRV_BOARD_LD_SCRIPT "${_root}/boards/blackpill/blackpill.ld" PARENT_SCOPE)
    set(MDRV_BOARD_FLASH_KB 512 PARENT_SCOPE)
    set(MDRV_BOARD_RAM_KB 128 PARENT_SCOPE)
    set(MDRV_BOARD_CMSIS_INCLUDE "${_root}/third_party/cmsis_device_f4/Include" PARENT_SCOPE)
    set(MDRV_BOARD_CMSIS_CORE "${_cmsis_core}" PARENT_SCOPE)
  elseif(board STREQUAL "h743vit6")
    set(MDRV_BOARD_FAMILY h7 PARENT_SCOPE)
    set(MDRV_BOARD_MCU STM32H743xx PARENT_SCOPE)
    set(MDRV_BOARD_CPU_FLAGS "-mcpu=cortex-m7;-mthumb;-mfpu=fpv5-d16;-mfloat-abi=hard" PARENT_SCOPE)
    set(MDRV_BOARD_LD_SCRIPT "${_root}/boards/h743vit6/h743vit6.ld" PARENT_SCOPE)
    set(MDRV_BOARD_FLASH_KB 2048 PARENT_SCOPE)
    set(MDRV_BOARD_RAM_KB 1024 PARENT_SCOPE)
    set(MDRV_BOARD_CMSIS_INCLUDE "${_root}/third_party/cmsis_device_h7/Include" PARENT_SCOPE)
    set(MDRV_BOARD_CMSIS_CORE "${_cmsis_core}" PARENT_SCOPE)
  else()
    message(FATAL_ERROR "mdrv_board_info: unknown board '${board}' (expected bluepill, blackpill or h743vit6)")
  endif()
endfunction()

# mdrv_add_board(<board> <target> [EXTRA_LIBS ...] <sources...>)
# Builds a firmware executable for `board` (startup + linker script + BSP)
# and emits <target>.elf, <target>.bin, <target>.hex and <target>.map.
function(mdrv_add_board board target)
  cmake_parse_arguments(ARG "" "" "EXTRA_LIBS" ${ARGN})
  mdrv_board_info(${board})
  if(NOT TARGET mdrv::board)
    message(FATAL_ERROR "mdrv_add_board: target mdrv::board is not defined")
  endif()

  get_filename_component(_mdrv_repo_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  set(_mdrv_irq_bindings_src "${_mdrv_repo_root}/boards/common/irq_bindings.c")
  if(NOT EXISTS "${_mdrv_irq_bindings_src}")
    message(FATAL_ERROR "mdrv_add_board: missing BSP storage ${_mdrv_irq_bindings_src}")
  endif()
  # Zero-initialised IRQ owner storage (ADR-0015) is a direct executable
  # source, not an archive member: libmdrv_board.a precedes the whole-archive
  # mdrv link item, so a driver reference would not extract it from an archive
  # searched earlier. Per-array sections let --gc-sections drop unused tables.
  add_executable(${target} ${ARG_UNPARSED_ARGUMENTS} "${_mdrv_irq_bindings_src}")
  set_source_files_properties("${_mdrv_irq_bindings_src}" PROPERTIES
    COMPILE_OPTIONS "-ffunction-sections;-fdata-sections"
  )
  set_target_properties(${target} PROPERTIES
    SUFFIX ".elf"
    LINK_DEPENDS "${MDRV_BOARD_LD_SCRIPT}"
  )
  target_compile_options(${target} PRIVATE ${MDRV_BOARD_CPU_FLAGS})
  target_link_options(${target} PRIVATE
    ${MDRV_BOARD_CPU_FLAGS}
    "-T${MDRV_BOARD_LD_SCRIPT}"
    "-Wl,--gc-sections"
    "-Wl,--fatal-warnings"
    "-Wl,--print-memory-usage"
    "-Wl,-Map=$<TARGET_FILE_DIR:${target}>/${target}.map"
    "-nostdlib"
    "-Wl,--build-id=none"
  )
  if(board STREQUAL "bluepill" AND MDRV_FLASH_KB)
    target_link_options(${target} PRIVATE "-Wl,--defsym=__flash_kb=${MDRV_FLASH_KB}")
  endif()

  # IRQ glue lives in the static mdrv archive. startup.c already defines weak
  # aliases for every vector, so the linker would never extract archive members
  # holding the strong handlers; link mdrv as a whole archive so strong
  # overrides win (ADR-0012). --gc-sections still drops unreferenced code.
  target_link_libraries(${target} PRIVATE
    mdrv::board
    "-Wl,--whole-archive"
    mdrv::mdrv
    "-Wl,--no-whole-archive"
    mdrv::core
    mdrv_warnings
    ${ARG_EXTRA_LIBS}
    # Freestanding firmware links with -nostdlib and has no newlib. GCC emits
    # calls to libgcc helpers (e.g. __aeabi_uldivmod for uint64_t division);
    # link GNU libgcc last, outside --whole-archive and after mdrv/mdrv_core.
    gcc
  )

  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${target}>" "$<TARGET_FILE_DIR:${target}>/${target}.bin"
    COMMAND "${CMAKE_OBJCOPY}" -O ihex "$<TARGET_FILE:${target}>" "$<TARGET_FILE_DIR:${target}>/${target}.hex"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/${target}.bin" "${CMAKE_CURRENT_BINARY_DIR}/${target}.hex"
    COMMENT "Generating ${target}.bin and ${target}.hex"
  )
endfunction()
