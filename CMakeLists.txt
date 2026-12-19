# CMakeLists.txt — mdrv root build (owned by A1 Architect).
#
# Two build modes:
#   * Cross firmware: arm-none-eabi-gcc, one board per build directory, selected by
#     MDRV_BOARD=bluepill|blackpill|h743vit6 (set by CMakePresets.json).
#   * Host test/analysis: native compiler, MDRV_BUILD_TESTS=ON (host-test presets).
#
# Targets:
#   mdrv::core   portable core (src/core) — host and firmware
#   mdrv::mdrv   public library (P0: version anchor; P1+ adds driver sources)
#   mdrv::board  board support package (boards/<board>/) — firmware only
#   mdrv_<board> firmware executable built by mdrv_add_board() (.elf/.bin/.hex/.map)

cmake_minimum_required(VERSION 3.25)
project(mdrv VERSION 0.1.0 LANGUAGES C ASM)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

# ---------------------------------------------------------------------------
# Options (00_SHARED_CONTEXT §4, 01_AGENT_ARCHITECT §4)
# ---------------------------------------------------------------------------
set(MDRV_BOARD "" CACHE STRING "Board: bluepill | blackpill | h743vit6")
set_property(CACHE MDRV_BOARD PROPERTY STRINGS bluepill blackpill h743vit6)

option(MDRV_ENABLE_I2C "Enable I2C driver" ON)
option(MDRV_ENABLE_SPI "Enable SPI driver" ON)
option(MDRV_ENABLE_UART "Enable UART driver" ON)
option(MDRV_ENABLE_DMA "Enable DMA core" ON)
option(MDRV_ENABLE_CAN "Enable CAN driver" ON)
option(MDRV_ENABLE_IRQ_HANDLERS "Define peripheral IRQ handlers in port backends" ON)
option(MDRV_BUILD_TESTS "Build host test suite" OFF)
option(MDRV_BUILD_EXAMPLES "Build examples" ON)
option(MDRV_BUILD_SKELETON "Build the per-board LED blink skeleton" ON)
option(MDRV_WERROR "Treat warnings as errors" ON)
set(MDRV_FLASH_KB "" CACHE STRING "Override BluePill flash size in KB (64 or 128)")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)

include(caps)
include(boards)

# ---------------------------------------------------------------------------
# Mode detection
# ---------------------------------------------------------------------------
set(MDRV_CROSS_BUILD OFF)
if(CMAKE_CROSSCOMPILING OR (MDRV_BOARD AND NOT MDRV_BOARD STREQUAL "host"))
  set(MDRV_CROSS_BUILD ON)
endif()

if(MDRV_BUILD_TESTS AND MDRV_CROSS_BUILD)
  message(FATAL_ERROR "MDRV_BUILD_TESTS=ON is host-only and cannot be combined with a board cross build")
endif()

if(MDRV_CROSS_BUILD)
  if(NOT MDRV_BOARD)
    message(FATAL_ERROR "Cross build requires -DMDRV_BOARD=bluepill|blackpill|h743vit6 (use a preset)")
  endif()
  mdrv_board_info(${MDRV_BOARD})
  set(MDRV_FAMILY ${MDRV_BOARD_FAMILY})
  set(_mdrv_board_label "${MDRV_BOARD}")
else()
  if(MDRV_BOARD STREQUAL "host")
    set(MDRV_BOARD "" CACHE STRING "Board: bluepill | blackpill | h743vit6" FORCE)
  endif()
  set(_mdrv_board_label "host")
  set(MDRV_FAMILY "host")
  if(NOT MDRV_BUILD_TESTS)
    message(STATUS "mdrv: host configuration without MDRV_BUILD_TESTS=ON builds only portable targets")
  endif()
endif()
string(TOUPPER "${MDRV_FAMILY}" MDRV_FAMILY_UP)

# ---------------------------------------------------------------------------
# Host C++17 setup (must precede warnings/sanitizers/coverage so CXX probes run)
# ---------------------------------------------------------------------------
if(MDRV_BUILD_TESTS)
  # C++17 is needed for the public-header compatibility checks and the C++17
  # harness tests owned by A3 (tests/CMakeLists.txt only adds them when CXX is loaded).
  enable_language(CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
endif()

# ---------------------------------------------------------------------------
# Quality modules owned by A3 (consumed here; optional until they land)
# ---------------------------------------------------------------------------
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/cmake/warnings.cmake")
  include(warnings)
else()
  # Fallback until A3's cmake/warnings.cmake is present (P0 bootstrap only).
  message(STATUS "mdrv: cmake/warnings.cmake not found; using internal minimal warning flags")
  add_library(mdrv_warnings INTERFACE)
  add_library(mdrv::warnings ALIAS mdrv_warnings)
  target_compile_options(mdrv_warnings INTERFACE
    $<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wsign-conversion;-Wshadow;-Wstrict-prototypes;-Wmissing-prototypes;-Wundef;-Wvla;-Wfloat-equal;-Wswitch-enum>
  )
  if(MDRV_BUILD_TESTS)
    target_compile_options(mdrv_warnings INTERFACE
      $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wsign-conversion;-Wshadow;-Wundef;-Wvla;-Wfloat-equal;-Wswitch-enum>
    )
  endif()
  if(MDRV_WERROR)
    target_compile_options(mdrv_warnings INTERFACE
      $<$<COMPILE_LANGUAGE:C>:-Werror>
      $<$<COMPILE_LANGUAGE:CXX>:-Werror>
    )
  endif()
endif()
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/cmake/sanitizers.cmake")
  include(sanitizers)
endif()
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/cmake/coverage.cmake")
  include(coverage)
endif()

# ---------------------------------------------------------------------------
# Generated per-family mdrv/caps.h (REQ-QA-ARCH-003: no generic include/mdrv/caps.h)
# ---------------------------------------------------------------------------
if(MDRV_CROSS_BUILD)
  set(MDRV_GENERATED_INCLUDE_DIR "${CMAKE_BINARY_DIR}/generated/${MDRV_FAMILY}/include")
  mdrv_generate_caps(${MDRV_FAMILY} "${MDRV_GENERATED_INCLUDE_DIR}")
  set(MDRV_CAPS_F1_INCLUDE_DIR "${CMAKE_BINARY_DIR}/generated/f1/include" CACHE PATH "")
  set(MDRV_CAPS_F4_INCLUDE_DIR "${CMAKE_BINARY_DIR}/generated/f4/include" CACHE PATH "")
  set(MDRV_CAPS_H7_INCLUDE_DIR "${CMAKE_BINARY_DIR}/generated/h7/include" CACHE PATH "")
else()
  # Host builds generate all three family headers so tests/CMakeLists.txt can
  # run the per-family header and negative-compile checks.
  foreach(_fam IN ITEMS f1 f4 h7)
    string(TOUPPER "${_fam}" _fam_up)
    set(_inc "${CMAKE_BINARY_DIR}/generated/${_fam}/include")
    mdrv_generate_caps(${_fam} "${_inc}")
    set(MDRV_CAPS_${_fam_up}_INCLUDE_DIR "${_inc}" CACHE PATH "" FORCE)
  endforeach()
  # No generic caps.h in host mode: each test target selects its family directory.
  set(MDRV_GENERATED_INCLUDE_DIR "")
  message(STATUS "mdrv: generated per-family caps.h under ${CMAKE_BINARY_DIR}/generated/<family>/include")
endif()

# CAN availability: BlackPill (F4) has no CAN controller.
if(MDRV_CROSS_BUILD AND MDRV_FAMILY STREQUAL "f4" AND MDRV_ENABLE_CAN)
  message(STATUS "mdrv: MDRV_ENABLE_CAN forced OFF for BlackPill (STM32F411 has no CAN peripheral)")
  set(MDRV_ENABLE_CAN OFF CACHE BOOL "Enable CAN driver" FORCE)
endif()
if(NOT MDRV_CROSS_BUILD AND MDRV_ENABLE_CAN)
  message(STATUS "mdrv: MDRV_ENABLE_CAN forced OFF for host build (no CAN instance selected)")
  set(MDRV_ENABLE_CAN OFF)
endif()

# ---------------------------------------------------------------------------
# Feature summary
# ---------------------------------------------------------------------------
message(STATUS "mdrv: board=${_mdrv_board_label} family=${MDRV_FAMILY} cross=${MDRV_CROSS_BUILD}")
message(STATUS "mdrv: features I2C=${MDRV_ENABLE_I2C} SPI=${MDRV_ENABLE_SPI} UART=${MDRV_ENABLE_UART} DMA=${MDRV_ENABLE_DMA} CAN=${MDRV_ENABLE_CAN}")

# ---------------------------------------------------------------------------
# P1 driver sources: portable logic + family backend + request map + IRQ glue
# (REQ-DRV-ARCH-002). A source group is added only when its portable driver
# exists so a pre-merge tree still builds the P0 skeleton. Once the portable
# driver is present, every required family file must exist: a missing IRQ item
# would silently leave vectors pointing at Default_Handler.
# ---------------------------------------------------------------------------
function(mdrv_add_p1_driver out_var periph)
  set(_repo "${CMAKE_CURRENT_SOURCE_DIR}")
  set(_portable "${_repo}/src/${periph}/${periph}.c")
  if(NOT EXISTS "${_portable}")
    message(STATUS "mdrv: ${periph} driver sources not present; skipped")
    return()
  endif()

  set(_family_sources "")
  set(_irq_sources "")
  if(periph STREQUAL "dma")
    list(APPEND _family_sources
      "src/port/${MDRV_FAMILY}/dma_${MDRV_FAMILY}.c"
      "src/port/${MDRV_FAMILY}/dma_map_${MDRV_FAMILY}.c"
    )
    set(_irq_sources "src/port/${MDRV_FAMILY}/irq_dma.c")
  elseif(periph STREQUAL "uart")
    if(MDRV_FAMILY STREQUAL "h7")
      set(_uart_backend "uart_v2.c")
    else()
      set(_uart_backend "uart_v1.c")
    endif()
    list(APPEND _family_sources
      "src/port/${MDRV_FAMILY}/${_uart_backend}"
    )
    set(_irq_sources "src/port/${MDRV_FAMILY}/irq_uart.c")
  else()
    message(FATAL_ERROR "mdrv_add_p1_driver: unsupported peripheral '${periph}'")
  endif()

  if(MDRV_ENABLE_IRQ_HANDLERS)
    # Omitted entirely when handlers are disabled, so an irq_*.c whose only
    # content is #if MDRV_<P>_DEFINE_IRQ_HANDLERS never becomes an empty TU.
    list(APPEND _family_sources ${_irq_sources})
  endif()

  foreach(_rel IN LISTS _family_sources)
    if(NOT EXISTS "${_repo}/${_rel}")
      message(FATAL_ERROR
        "mdrv: ${periph} portable source exists but required source is missing: ${_rel} "
        "(see REQ-DRV-ARCH-002)")
    endif()
  endforeach()

  set(_collected ${${out_var}} "${_portable}")
  foreach(_rel IN LISTS _family_sources)
    list(APPEND _collected "${_repo}/${_rel}")
  endforeach()
  set(${out_var} ${_collected} PARENT_SCOPE)
endfunction()

set(MDRV_DRIVER_SOURCES "")
if(MDRV_CROSS_BUILD)
  if(MDRV_ENABLE_DMA)
    mdrv_add_p1_driver(MDRV_DRIVER_SOURCES dma)
  endif()
  if(MDRV_ENABLE_UART)
    mdrv_add_p1_driver(MDRV_DRIVER_SOURCES uart)
  endif()
endif()
if(MDRV_DRIVER_SOURCES)
  list(LENGTH MDRV_DRIVER_SOURCES _mdrv_driver_source_count)
  message(STATUS "mdrv: ${_mdrv_driver_source_count} P1 driver source file(s) selected")
endif()

# ---------------------------------------------------------------------------
# Portable core: mdrv::core (host + firmware)
# ---------------------------------------------------------------------------
add_library(mdrv_core STATIC
  src/core/ringbuf.c
  src/core/timeout.c
  src/core/crit.c
  src/core/status_str.c
)
if(MDRV_CROSS_BUILD)
  # Freestanding firmware has no newlib; GCC may emit mem* calls (struct copy/zero).
  target_sources(mdrv_core PRIVATE src/core/libc_min.c)
endif()
add_library(mdrv::core ALIAS mdrv_core)
target_include_directories(mdrv_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
if(MDRV_GENERATED_INCLUDE_DIR)
  target_include_directories(mdrv_core PUBLIC "${MDRV_GENERATED_INCLUDE_DIR}")
endif()
if(MDRV_CROSS_BUILD)
  target_compile_definitions(mdrv_core PUBLIC
    MDRV_FAMILY_${MDRV_FAMILY_UP}=1
    ${MDRV_BOARD_MCU}=1
  )
  target_compile_options(mdrv_core PUBLIC ${MDRV_BOARD_CPU_FLAGS})
  target_include_directories(mdrv_core SYSTEM PUBLIC
    "${MDRV_BOARD_CMSIS_CORE}"
    "${MDRV_BOARD_CMSIS_INCLUDE}"
  )
else()
  target_compile_definitions(mdrv_core PUBLIC MDRV_HOST_TEST=1)
  # Host instrumentation/analysis interface targets (REQ-QA-ARCH-004): attach
  # them to the core library as well so src/core objects receive coverage and
  # sanitizer compile flags, not only the test executables. Host only.
  if(TARGET mdrv_coverage)
    target_link_libraries(mdrv_core PRIVATE mdrv_coverage)
  endif()
  if(TARGET mdrv_sanitizers)
    target_link_libraries(mdrv_core PRIVATE mdrv_sanitizers)
  endif()
endif()
target_link_libraries(mdrv_core PUBLIC mdrv_warnings)

# ---------------------------------------------------------------------------
# Public library: mdrv::mdrv (P0: version anchor; P1+ adds src/<periph>/*.c)
# ---------------------------------------------------------------------------
add_library(mdrv STATIC
  src/core/lib_anchor.c
  ${MDRV_DRIVER_SOURCES}
)
add_library(mdrv::mdrv ALIAS mdrv)
target_include_directories(mdrv PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
if(MDRV_GENERATED_INCLUDE_DIR)
  target_include_directories(mdrv PUBLIC "${MDRV_GENERATED_INCLUDE_DIR}")
endif()
if(MDRV_CROSS_BUILD)
  # Whole-archive linking of mdrv (ADR-0012) pulls every driver object; give
  # each function/data item its own section so --gc-sections drops unused code.
  target_compile_options(mdrv PRIVATE -ffunction-sections -fdata-sections)
  target_include_directories(mdrv PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/port/common"
  )
  target_compile_definitions(mdrv PUBLIC
    MDRV_FAMILY_${MDRV_FAMILY_UP}=1
    ${MDRV_BOARD_MCU}=1
    MDRV_ENABLE_I2C=$<BOOL:${MDRV_ENABLE_I2C}>
    MDRV_ENABLE_SPI=$<BOOL:${MDRV_ENABLE_SPI}>
    MDRV_ENABLE_UART=$<BOOL:${MDRV_ENABLE_UART}>
    MDRV_ENABLE_DMA=$<BOOL:${MDRV_ENABLE_DMA}>
    MDRV_ENABLE_CAN=$<BOOL:${MDRV_ENABLE_CAN}>
    MDRV_USE_I2C=$<BOOL:${MDRV_ENABLE_I2C}>
    MDRV_USE_SPI=$<BOOL:${MDRV_ENABLE_SPI}>
    MDRV_USE_UART=$<BOOL:${MDRV_ENABLE_UART}>
    MDRV_USE_DMA=$<BOOL:${MDRV_ENABLE_DMA}>
    MDRV_USE_CAN=$<BOOL:${MDRV_ENABLE_CAN}>
    MDRV_I2C_DEFINE_IRQ_HANDLERS=$<BOOL:${MDRV_ENABLE_IRQ_HANDLERS}>
    MDRV_SPI_DEFINE_IRQ_HANDLERS=$<BOOL:${MDRV_ENABLE_IRQ_HANDLERS}>
    MDRV_UART_DEFINE_IRQ_HANDLERS=$<BOOL:${MDRV_ENABLE_IRQ_HANDLERS}>
    MDRV_DMA_DEFINE_IRQ_HANDLERS=$<BOOL:${MDRV_ENABLE_IRQ_HANDLERS}>
    MDRV_CAN_DEFINE_IRQ_HANDLERS=$<BOOL:${MDRV_ENABLE_IRQ_HANDLERS}>
  )
  target_compile_options(mdrv PUBLIC ${MDRV_BOARD_CPU_FLAGS})
  target_include_directories(mdrv SYSTEM PUBLIC
    "${MDRV_BOARD_CMSIS_CORE}"
    "${MDRV_BOARD_CMSIS_INCLUDE}"
  )
endif()
target_link_libraries(mdrv PUBLIC mdrv_core mdrv_warnings)

# ---------------------------------------------------------------------------
# Firmware-only targets
# ---------------------------------------------------------------------------
if(MDRV_CROSS_BUILD)
  # Board support package: boards/<board>/{startup.c,board.c,main.c}
  add_library(mdrv_board STATIC
    "boards/${MDRV_BOARD}/startup.c"
    "boards/${MDRV_BOARD}/board.c"
  )
  add_library(mdrv::board ALIAS mdrv_board)
  target_include_directories(mdrv_board PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/boards/${MDRV_BOARD}"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${MDRV_GENERATED_INCLUDE_DIR}"
  )
  target_include_directories(mdrv_board SYSTEM PUBLIC
    "${MDRV_BOARD_CMSIS_CORE}"
    "${MDRV_BOARD_CMSIS_INCLUDE}"
  )
  target_include_directories(mdrv_board PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/port/common"
  )
  target_compile_definitions(mdrv_board PUBLIC
    MDRV_FAMILY_${MDRV_FAMILY_UP}=1
    ${MDRV_BOARD_MCU}=1
    # Lets board.c gate its SysTick deferred-DMA tick hook on the DMA option.
    MDRV_ENABLE_DMA=$<BOOL:${MDRV_ENABLE_DMA}>
  )
  target_compile_options(mdrv_board PUBLIC ${MDRV_BOARD_CPU_FLAGS})
  # The board archive contains only startup/board code; firmware executables
  # link mdrv::mdrv themselves (as a whole archive, see mdrv_add_board).
  target_link_libraries(mdrv_board PUBLIC mdrv_warnings)

  # Skeleton firmware: boot + LED blink (P0 deliverable).
  if(MDRV_BUILD_SKELETON)
    mdrv_add_board(${MDRV_BOARD} mdrv_${MDRV_BOARD}_blink
      "boards/${MDRV_BOARD}/main.c"
    )
  endif()

  # P1 examples: wired directly when no A2-owned examples/CMakeLists.txt exists.
  if(MDRV_BUILD_EXAMPLES)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/CMakeLists.txt")
      add_subdirectory(examples)
    else()
      set(_mdrv_p1_examples "")
      if(MDRV_ENABLE_DMA AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/dma_mem2mem/main.c")
        list(APPEND _mdrv_p1_examples dma_mem2mem)
      endif()
      if(MDRV_ENABLE_UART AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/uart_echo/main.c")
        list(APPEND _mdrv_p1_examples uart_echo)
      endif()
      foreach(_example IN LISTS _mdrv_p1_examples)
        mdrv_add_board(${MDRV_BOARD} mdrv_${MDRV_BOARD}_${_example}
          "examples/${_example}/main.c"
        )
      endforeach()
    endif()
  endif()
endif()

# ---------------------------------------------------------------------------
# Host tests (A3 owns tests/CMakeLists.txt)
# ---------------------------------------------------------------------------
if(MDRV_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Doxygen docs target (Doxyfile owned by A3 under docs/quality/)
# ---------------------------------------------------------------------------
find_program(MDRV_DOXYGEN doxygen)
if(MDRV_DOXYGEN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/docs/quality/Doxyfile")
  add_custom_target(mdrv_docs
    COMMAND "${MDRV_DOXYGEN}" "${CMAKE_CURRENT_SOURCE_DIR}/docs/quality/Doxyfile"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Generating API documentation with Doxygen"
    VERBATIM
  )
endif()
