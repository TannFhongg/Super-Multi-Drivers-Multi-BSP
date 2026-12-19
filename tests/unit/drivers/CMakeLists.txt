# tests/unit/drivers/CMakeLists.txt — owned by A2 (Drivers)
# Portable DMA/UART driver tests against A3's link-time fake ports
# (mdrv_add_fake_dma_test / mdrv_add_fake_uart_test) and register-level
# backend tests against the shadow CMSIS shim (mdrv_add_port_test).
#
# Linked once per driver host test: boards/common/irq_bindings.c (A1 BSP-owned
# owner storage, ADR-0015). No duplicate definitions.

set(_mdrv_drv_src_dir "${MDRV_REPO_ROOT}/src")
set(_mdrv_irq_bindings_src "${MDRV_REPO_ROOT}/boards/common/irq_bindings.c")
set(_mdrv_driver_incs
    "${_mdrv_drv_src_dir}"
    "${MDRV_REPO_ROOT}/include"
)

set(_mdrv_driver_sources_ok OFF)
if(EXISTS "${_mdrv_drv_src_dir}/dma/dma.c" AND EXISTS "${_mdrv_drv_src_dir}/uart/uart.c" AND
   EXISTS "${_mdrv_drv_src_dir}/core/irq_bindings.h" AND EXISTS "${_mdrv_irq_bindings_src}" AND
   EXISTS "${_mdrv_drv_src_dir}/core/dma_transfer.h")
    set(_mdrv_driver_sources_ok ON)
endif()

if(NOT _mdrv_driver_sources_ok)
    message(STATUS
        "mdrv driver tests: skipped until src/dma, src/uart and core/irq_bindings.h are present")
    return()
endif()

# Real register-backend regression tests against A3's shadow CMSIS bank via
# mdrv_add_backend_test() (tests/CMakeLists.txt). Registered independently of
# the fake-port targets; skipped cleanly when A3's backend-test helper or the
# backend sources are absent.
set(_mdrv_backend_inc "${CMAKE_CURRENT_SOURCE_DIR}/../../mocks/regs/backends")
set(_mdrv_backend_support "${_mdrv_backend_inc}/backend_test_support.c")
if(COMMAND mdrv_add_backend_test AND EXISTS "${_mdrv_backend_support}")
    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        if(NOT TARGET "mdrv_shadow_${_fam}")
            continue()
        endif()
        set(_bsrc "${_mdrv_drv_src_dir}/port/${_fam}")
        if(_fam STREQUAL "h7")
            set(_uart_src "${_bsrc}/uart_v2.c")
        else()
            set(_uart_src "${_bsrc}/uart_v1.c")
        endif()

        if(EXISTS "${_bsrc}/dma_${_fam}.c" AND EXISTS "${_bsrc}/dma_map_${_fam}.c" AND
           EXISTS "${_bsrc}/irq_dma.c")
            mdrv_add_backend_test("test_driver_backend_dma_${_fam}" "${_fam_up}"
                SOURCES
                    "${_mdrv_backend_support}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_driver_backend_dma.c"
                    "${_bsrc}/dma_${_fam}.c"
                    "${_bsrc}/dma_map_${_fam}.c"
                    "${_bsrc}/irq_dma.c"
                DEFINES
                    MDRV_DMA_DEFINE_IRQ_HANDLERS=1
                INCLUDES
                    "${_mdrv_backend_inc}"
            )
            set_target_properties("test_driver_backend_dma_${_fam}" PROPERTIES
                C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
        endif()

        if(EXISTS "${_uart_src}" AND EXISTS "${_bsrc}/irq_uart.c")
            mdrv_add_backend_test("test_driver_backend_uart_${_fam}" "${_fam_up}"
                SOURCES
                    "${_mdrv_backend_support}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_driver_backend_uart.c"
                    "${_uart_src}"
                    "${_bsrc}/irq_uart.c"
                DEFINES
                    MDRV_UART_DEFINE_IRQ_HANDLERS=1
                INCLUDES
                    "${_mdrv_backend_inc}"
            )
            set_target_properties("test_driver_backend_uart_${_fam}" PROPERTIES
                C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
        endif()
    endforeach()
else()
    message(STATUS
        "mdrv driver tests: real-backend regression tests skipped "
        "(mdrv_add_backend_test or backend_test_support.c unavailable)")
endif()

# Deferred DMA completion regression tests: real portable core (dma.c), real
# register backend + route map, and the BSP owner tables linked together so
# mdrv_dma_irq_handler() / mdrv_dma_deferred_tick() run end-to-end against the
# shadow CMSIS bank. No backend_test_support.c stub IRQ here; the test file
# provides only the board_dma_addr_ok()/board_tick_ms() host stubs.
if(COMMAND mdrv_add_backend_test AND EXISTS "${_mdrv_irq_bindings_src}")
    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        if(NOT TARGET "mdrv_shadow_${_fam}")
            continue()
        endif()
        set(_bsrc "${_mdrv_drv_src_dir}/port/${_fam}")
        set(_core_src "${_mdrv_drv_src_dir}/dma/dma.c")
        if(EXISTS "${_core_src}" AND EXISTS "${_bsrc}/dma_${_fam}.c" AND
           EXISTS "${_bsrc}/dma_map_${_fam}.c" AND EXISTS "${_bsrc}/irq_dma.c")
            mdrv_add_backend_test("test_driver_dma_deferred_${_fam}" "${_fam_up}"
                SOURCES
                    "${_mdrv_irq_bindings_src}"
                    "${_core_src}"
                    "${_bsrc}/dma_${_fam}.c"
                    "${_bsrc}/dma_map_${_fam}.c"
                    "${_bsrc}/irq_dma.c"
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_driver_dma_deferred.c"
                DEFINES
                    MDRV_ENABLE_DMA=1
                    MDRV_DMA_DEFINE_IRQ_HANDLERS=1
            )
            set_target_properties("test_driver_dma_deferred_${_fam}" PROPERTIES
                C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
        endif()
    endforeach()
endif()

if(NOT TARGET mdrv_fake_dma_port_f1 OR NOT TARGET mdrv_fake_uart_port_f1)
    message(STATUS "mdrv driver tests: fake port targets unavailable; skipped")
    return()
endif()

foreach(_fam IN ITEMS f1 f4 h7)
    string(TOUPPER "${_fam}" _fam_up)
    set(_caps_dir "${MDRV_CAPS_${_fam_up}_INCLUDE_DIR}")
    set(_common_incs ${_mdrv_driver_incs} "${_caps_dir}")
    if(_fam STREQUAL "f1")
        set(_port_src
            "${_mdrv_drv_src_dir}/port/f1/dma_f1.c"
            "${_mdrv_drv_src_dir}/port/f1/dma_map_f1.c"
            "${_mdrv_drv_src_dir}/port/f1/uart_v1.c"
        )
    elseif(_fam STREQUAL "f4")
        set(_port_src
            "${_mdrv_drv_src_dir}/port/f4/dma_f4.c"
            "${_mdrv_drv_src_dir}/port/f4/dma_map_f4.c"
            "${_mdrv_drv_src_dir}/port/f4/uart_v1.c"
        )
    else()
        set(_port_src
            "${_mdrv_drv_src_dir}/port/h7/dma_h7.c"
            "${_mdrv_drv_src_dir}/port/h7/dma_map_h7.c"
            "${_mdrv_drv_src_dir}/port/h7/uart_v2.c"
        )
    endif()

    # Portable DMA core against the link-time fake DMA port.
    mdrv_add_fake_dma_test(test_driver_dma_core_${_fam} "${_fam_up}"
        SOURCES
            "${_mdrv_drv_src_dir}/dma/dma.c"
            "${_mdrv_irq_bindings_src}"
            "${CMAKE_CURRENT_SOURCE_DIR}/test_dma_core.c"
        INCLUDES ${_common_incs}
    )
    set_target_properties(test_driver_dma_core_${_fam} PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_compile_definitions(test_driver_dma_core_${_fam} PRIVATE MDRV_ENABLE_DMA=1)

    # Portable UART driver against the link-time fake UART + DMA ports.
    mdrv_add_fake_uart_test(test_driver_uart_core_${_fam} "${_fam_up}"
        SOURCES
            "${_mdrv_drv_src_dir}/uart/uart.c"
            "${_mdrv_drv_src_dir}/dma/dma.c"
            "${_mdrv_irq_bindings_src}"
            "${CMAKE_CURRENT_SOURCE_DIR}/test_uart_core.c"
        LIBS
            "mdrv_fake_dma_port_${_fam}"
        INCLUDES ${_common_incs}
    )
    set_target_properties(test_driver_uart_core_${_fam} PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_compile_definitions(test_driver_uart_core_${_fam} PRIVATE MDRV_ENABLE_DMA=1)

endforeach()
