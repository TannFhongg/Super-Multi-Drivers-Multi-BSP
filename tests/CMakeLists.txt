# tests/CMakeLists.txt — Owned by Agent 3 (Quality)
# Supports both integrated inclusion via A1's root CMakeLists.txt
# (`if(MDRV_BUILD_TESTS) add_subdirectory(tests) endif()`) and standalone
# host verification (`cmake -S tests -B build-tests -G Ninja`).

cmake_minimum_required(VERSION 3.25)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(MDRV_TESTS_STANDALONE ON)
    project(mdrv_tests LANGUAGES C CXX)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(CMAKE_C_EXTENSIONS OFF)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

    get_filename_component(MDRV_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
    include("${MDRV_REPO_ROOT}/cmake/warnings.cmake")
    include("${MDRV_REPO_ROOT}/cmake/sanitizers.cmake")
    include("${MDRV_REPO_ROOT}/cmake/coverage.cmake")
    enable_testing()
else()
    set(MDRV_TESTS_STANDALONE OFF)
    set(MDRV_REPO_ROOT "${CMAKE_SOURCE_DIR}")
endif()

if(CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "tests/CMakeLists.txt is host-only and must not be cross-compiled")
endif()

set(MDRV_GENERATED_INCLUDE_DIR "" CACHE PATH
    "Optional generated include directory for host tests (must not shadow mdrv/caps.h)")
set(MDRV_CAPS_F1_INCLUDE_DIR "" CACHE PATH
    "Per-family generated include dir providing F1 mdrv/caps.h")
set(MDRV_CAPS_F4_INCLUDE_DIR "" CACHE PATH
    "Per-family generated include dir providing F4 (BlackPill) mdrv/caps.h")
set(MDRV_CAPS_H7_INCLUDE_DIR "" CACHE PATH
    "Per-family generated include dir providing H7 mdrv/caps.h")

set(MDRV_SHADOW_REGS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/shadow")
set(MDRV_SHADOW_CMSIS_F1_DIR "${MDRV_SHADOW_REGS_DIR}/f1")
set(MDRV_SHADOW_CMSIS_F4_DIR "${MDRV_SHADOW_REGS_DIR}/f4")
set(MDRV_SHADOW_CMSIS_H7_DIR "${MDRV_SHADOW_REGS_DIR}/h7")
set(MDRV_FAKE_PORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mocks/port")
set(MDRV_MODELS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/models")

set(_mdrv_default_port_common_dir "")
if(EXISTS "${MDRV_REPO_ROOT}/src/port/common/reg.h")
    set(_mdrv_default_port_common_dir "${MDRV_REPO_ROOT}/src/port/common")
endif()
set(MDRV_PORT_COMMON_DIR "${_mdrv_default_port_common_dir}" CACHE PATH
    "Optional path to A2 src/port/common headers for host register/port tests")

# Keep explicit user overrides separate from per-configure auto-discovery so
# absent -> present -> absent header transitions never leave stale cache entries.
set(MDRV_DMA_PORT_INCLUDE_DIR "" CACHE PATH
    "Optional explicit override path containing dma_port.h (empty = auto-detect src/dma)")
set(MDRV_UART_PORT_INCLUDE_DIR "" CACHE PATH
    "Optional explicit override path containing uart_port.h (empty = auto-detect src/uart)")

set(_mdrv_resolved_dma_port_inc_dir "")
if(MDRV_DMA_PORT_INCLUDE_DIR)
    if(NOT EXISTS "${MDRV_DMA_PORT_INCLUDE_DIR}/dma_port.h")
        message(FATAL_ERROR
            "MDRV_DMA_PORT_INCLUDE_DIR does not contain dma_port.h: ${MDRV_DMA_PORT_INCLUDE_DIR}")
    endif()
    set(_mdrv_resolved_dma_port_inc_dir "${MDRV_DMA_PORT_INCLUDE_DIR}")
elseif(EXISTS "${MDRV_REPO_ROOT}/src/dma/dma_port.h")
    set(_mdrv_resolved_dma_port_inc_dir "${MDRV_REPO_ROOT}/src/dma")
endif()

set(_mdrv_resolved_uart_port_inc_dir "")
if(MDRV_UART_PORT_INCLUDE_DIR)
    if(NOT EXISTS "${MDRV_UART_PORT_INCLUDE_DIR}/uart_port.h")
        message(FATAL_ERROR
            "MDRV_UART_PORT_INCLUDE_DIR does not contain uart_port.h: ${MDRV_UART_PORT_INCLUDE_DIR}")
    endif()
    set(_mdrv_resolved_uart_port_inc_dir "${MDRV_UART_PORT_INCLUDE_DIR}")
elseif(EXISTS "${MDRV_REPO_ROOT}/src/uart/uart_port.h")
    set(_mdrv_resolved_uart_port_inc_dir "${MDRV_REPO_ROOT}/src/uart")
endif()

set(_mdrv_default_core_src_dir "")
if(EXISTS "${MDRV_REPO_ROOT}/src/core/ringbuf.h")
    set(_mdrv_default_core_src_dir "${MDRV_REPO_ROOT}/src/core")
endif()
set(MDRV_CORE_SRC_DIR "${_mdrv_default_core_src_dir}" CACHE PATH
    "Optional path to A1 src/core directory for standalone core unit tests")

set(_mdrv_default_public_include_dir "")
if(EXISTS "${MDRV_REPO_ROOT}/include/mdrv/status.h")
    set(_mdrv_default_public_include_dir "${MDRV_REPO_ROOT}/include")
endif()
set(MDRV_PUBLIC_INCLUDE_DIR "${_mdrv_default_public_include_dir}" CACHE PATH
    "Optional path to public include directory for standalone core tests")

if(MDRV_PORT_COMMON_DIR AND NOT EXISTS "${MDRV_PORT_COMMON_DIR}/reg.h")
    message(FATAL_ERROR
        "MDRV_PORT_COMMON_DIR does not contain reg.h: ${MDRV_PORT_COMMON_DIR}")
endif()
if(MDRV_CORE_SRC_DIR AND NOT EXISTS "${MDRV_CORE_SRC_DIR}/ringbuf.h")
    message(FATAL_ERROR "MDRV_CORE_SRC_DIR does not contain ringbuf.h: ${MDRV_CORE_SRC_DIR}")
endif()
if(MDRV_PUBLIC_INCLUDE_DIR AND NOT EXISTS "${MDRV_PUBLIC_INCLUDE_DIR}/mdrv/status.h")
    message(FATAL_ERROR
        "MDRV_PUBLIC_INCLUDE_DIR does not contain mdrv/status.h: ${MDRV_PUBLIC_INCLUDE_DIR}")
endif()

# Resolve per-family generated caps dirs early so port tests and ABI checks can consume them.
set(_mdrv_has_public_headers OFF)
if(EXISTS "${MDRV_REPO_ROOT}/include/mdrv")
    set(_mdrv_has_public_headers ON)
endif()

set(_mdrv_require_all_families OFF)
if(NOT MDRV_TESTS_STANDALONE OR _mdrv_has_public_headers)
    set(_mdrv_require_all_families ON)
endif()

if(_mdrv_require_all_families)
    if(EXISTS "${MDRV_REPO_ROOT}/include/mdrv/caps.h")
        message(FATAL_ERROR
            "Generic include/mdrv/caps.h shadows per-family generated mdrv/caps.h; "
            "place caps.h only under per-family generated include paths.")
    endif()
    if(MDRV_GENERATED_INCLUDE_DIR AND EXISTS "${MDRV_GENERATED_INCLUDE_DIR}/mdrv/caps.h")
        message(FATAL_ERROR
            "MDRV_GENERATED_INCLUDE_DIR (${MDRV_GENERATED_INCLUDE_DIR}) contains generic "
            "mdrv/caps.h which shadows per-family caps.")
    endif()
endif()

foreach(_fam IN ITEMS f1 f4 h7)
    string(TOUPPER "${_fam}" _fam_up)
    set(_fam_dir "${MDRV_CAPS_${_fam_up}_INCLUDE_DIR}")
    if(NOT _fam_dir AND EXISTS "${CMAKE_BINARY_DIR}/generated/${_fam}/include")
        set(_fam_dir "${CMAKE_BINARY_DIR}/generated/${_fam}/include")
    endif()
    if(_mdrv_require_all_families AND NOT _fam_dir)
        message(FATAL_ERROR
            "Integrated host tests require per-family generated mdrv/caps.h for ${_fam_up} "
            "(set MDRV_CAPS_${_fam_up}_INCLUDE_DIR or generate ${CMAKE_BINARY_DIR}/generated/${_fam}/include/mdrv/caps.h).")
    endif()
    if(_fam_dir)
        if(NOT EXISTS "${_fam_dir}/mdrv/caps.h")
            message(FATAL_ERROR "Family ${_fam_up} caps include path missing mdrv/caps.h: ${_fam_dir}")
        endif()
        set(_mdrv_resolved_caps_${_fam} "${_fam_dir}")
        set(MDRV_CAPS_${_fam_up}_INCLUDE_DIR "${_fam_dir}" CACHE PATH "" FORCE)
    endif()
endforeach()

add_library(mdrv_test_support STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/support/mdrv_test.c"
)
target_include_directories(mdrv_test_support PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/support"
)
target_compile_definitions(mdrv_test_support PUBLIC MDRV_HOST_TEST=1)
target_link_libraries(mdrv_test_support PUBLIC mdrv_warnings)
set_target_properties(mdrv_test_support PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

add_library(mdrv_reg_shim STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/mdrv_reg_shim.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/mdrv_host_hooks.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/port/fake_port_common.c"
)
target_include_directories(mdrv_reg_shim PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs"
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/port"
)
target_compile_definitions(mdrv_reg_shim PUBLIC MDRV_HOST_TEST=1)
target_link_libraries(mdrv_reg_shim PUBLIC mdrv_warnings)
set_target_properties(mdrv_reg_shim PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

add_library(mdrv_uart_model STATIC
    "${MDRV_MODELS_DIR}/mdrv_uart_model.c"
)
target_include_directories(mdrv_uart_model PUBLIC
    "${MDRV_MODELS_DIR}"
)
target_link_libraries(mdrv_uart_model PUBLIC mdrv_warnings)
if(TARGET mdrv_sanitizers)
    target_link_libraries(mdrv_uart_model PRIVATE mdrv_sanitizers)
endif()
if(TARGET mdrv_coverage)
    target_link_libraries(mdrv_uart_model PRIVATE mdrv_coverage)
endif()
set_target_properties(mdrv_uart_model PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

foreach(_fam IN ITEMS f1 f4 h7)
    string(TOUPPER "${_fam}" _fam_up)
    add_library(mdrv_shadow_${_fam} STATIC
        "${MDRV_SHADOW_REGS_DIR}/mdrv_shadow_common.c"
        "${MDRV_SHADOW_REGS_DIR}/mdrv_shadow_${_fam}.c"
    )
    target_include_directories(mdrv_shadow_${_fam} PUBLIC
        "${MDRV_SHADOW_CMSIS_${_fam_up}_DIR}"
        "${MDRV_SHADOW_REGS_DIR}"
    )
    target_compile_definitions(mdrv_shadow_${_fam} PUBLIC
        "MDRV_FAMILY_${_fam_up}=1"
        MDRV_HOST_TEST=1
    )
    target_link_libraries(mdrv_shadow_${_fam} PUBLIC mdrv_reg_shim mdrv_warnings)
    if(TARGET mdrv_sanitizers)
        target_link_libraries(mdrv_shadow_${_fam} PRIVATE mdrv_sanitizers)
    endif()
    if(TARGET mdrv_coverage)
        target_link_libraries(mdrv_shadow_${_fam} PRIVATE mdrv_coverage)
    endif()
    set_target_properties(mdrv_shadow_${_fam} PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
endforeach()

function(mdrv_add_host_test target_name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS;INCLUDES;DEFINES" ${ARGN})
    add_executable(${target_name} ${ARG_SOURCES})
    target_compile_definitions(${target_name} PRIVATE
        MDRV_HOST_TEST=1
        ${ARG_DEFINES}
    )
    if(ARG_INCLUDES)
        target_include_directories(${target_name} PRIVATE ${ARG_INCLUDES})
    endif()
    target_link_libraries(${target_name} PRIVATE
        mdrv_test_support
        mdrv_reg_shim
        mdrv_warnings
        ${ARG_LIBS}
    )
    if(TARGET mdrv_sanitizers)
        target_link_libraries(${target_name} PRIVATE mdrv_sanitizers)
    endif()
    if(TARGET mdrv_coverage)
        target_link_libraries(${target_name} PRIVATE mdrv_coverage)
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
    set_tests_properties(${target_name} PROPERTIES TIMEOUT 30)
endfunction()

function(mdrv_add_port_test target_name family)
    cmake_parse_arguments(ARG "NO_SHADOW_CMSIS" "" "SOURCES;LIBS;INCLUDES;DEFINES" ${ARGN})
    string(TOUPPER "${family}" _fam_up)
    string(TOLOWER "${family}" _fam_low)
    if(NOT _fam_up MATCHES "^(F1|F4|H7)$")
        message(FATAL_ERROR
            "mdrv_add_port_test(${target_name}): unsupported family '${family}'; "
            "expected F1, F4, or H7.")
    endif()
    if(NOT ARG_SOURCES)
        message(FATAL_ERROR
            "mdrv_add_port_test(${target_name}): SOURCES is required.")
    endif()

    set(_port_includes "")
    if(NOT ARG_NO_SHADOW_CMSIS AND IS_DIRECTORY "${MDRV_SHADOW_CMSIS_${_fam_up}_DIR}")
        list(APPEND _port_includes "${MDRV_SHADOW_CMSIS_${_fam_up}_DIR}" "${MDRV_SHADOW_REGS_DIR}")
    endif()
    if(DEFINED _mdrv_resolved_caps_${_fam_low} AND IS_DIRECTORY "${_mdrv_resolved_caps_${_fam_low}}")
        list(APPEND _port_includes "${_mdrv_resolved_caps_${_fam_low}}")
    endif()
    if(MDRV_PUBLIC_INCLUDE_DIR AND IS_DIRECTORY "${MDRV_PUBLIC_INCLUDE_DIR}")
        list(APPEND _port_includes "${MDRV_PUBLIC_INCLUDE_DIR}")
    endif()
    if(MDRV_PORT_COMMON_DIR AND IS_DIRECTORY "${MDRV_PORT_COMMON_DIR}")
        list(APPEND _port_includes "${MDRV_PORT_COMMON_DIR}")
    endif()
    list(APPEND _port_includes ${ARG_INCLUDES})

    mdrv_add_host_test(${target_name}
        SOURCES ${ARG_SOURCES}
        LIBS ${ARG_LIBS}
        INCLUDES ${_port_includes}
        DEFINES "MDRV_FAMILY_${_fam_up}=1" ${ARG_DEFINES}
    )
endfunction()

# Self-tests validating test harness + register shim + fake queue under strict C11 and C++17
mdrv_add_host_test(test_support_selftest_c11
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/support/test_support_selftest.c"
)
set_target_properties(test_support_selftest_c11 PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

if(CMAKE_CXX_COMPILER_LOADED)
    mdrv_add_host_test(test_support_selftest_cpp17
        SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/support/test_support_cpp17.cpp"
    )
    set_target_properties(test_support_selftest_cpp17 PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
endif()

mdrv_add_host_test(test_host_hooks_c11
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_host_hooks.c"
)
set_target_properties(test_host_hooks_c11 PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

if(CMAKE_CXX_COMPILER_LOADED)
    mdrv_add_host_test(test_host_hooks_cpp17
        SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_host_hooks_cpp17.cpp"
    )
    set_target_properties(test_host_hooks_cpp17 PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
endif()

# Independent UART model & RM-derived golden vector tests
mdrv_add_host_test(test_uart_model_c11
    SOURCES "${MDRV_MODELS_DIR}/test_uart_model.c"
    LIBS mdrv_uart_model
)
set_target_properties(test_uart_model_c11 PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
)

if(CMAKE_CXX_COMPILER_LOADED)
    mdrv_add_host_test(test_uart_model_cpp17
        SOURCES "${MDRV_MODELS_DIR}/test_uart_model_cpp17.cpp"
        LIBS mdrv_uart_model
    )
    set_target_properties(test_uart_model_cpp17 PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
endif()

if(MDRV_PORT_COMMON_DIR)
    if(NOT EXISTS "${MDRV_PORT_COMMON_DIR}/reg.h")
        message(FATAL_ERROR
            "MDRV_PORT_COMMON_DIR does not contain reg.h: ${MDRV_PORT_COMMON_DIR}")
    endif()

    mdrv_add_port_test(test_port_common_reg_c11 F1
        NO_SHADOW_CMSIS
        SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_port_common_reg.c"
    )
    set_target_properties(test_port_common_reg_c11 PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )

    if(CMAKE_CXX_COMPILER_LOADED)
        mdrv_add_port_test(test_port_common_reg_cpp17 F1
            NO_SHADOW_CMSIS
            SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_port_common_reg_cpp17.cpp"
        )
        set_target_properties(test_port_common_reg_cpp17 PROPERTIES
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
        )
    endif()

    # Shadow CMSIS register fake tests (F1, F4, H7 + C++17 interop)
    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        mdrv_add_port_test("test_shadow_${_fam}_c11" "${_fam_up}"
            SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_shadow_${_fam}.c"
            LIBS "mdrv_shadow_${_fam}"
        )
        set_target_properties("test_shadow_${_fam}_c11" PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
    endforeach()

    if(CMAKE_CXX_COMPILER_LOADED)
        mdrv_add_port_test(test_shadow_h7_cpp17 H7
            SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_shadow_h7_cpp17.cpp"
            LIBS mdrv_shadow_h7
        )
        set_target_properties(test_shadow_h7_cpp17 PROPERTIES
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
        )
    endif()
endif()

# Fake link-time DMA/UART port libraries and helpers (enabled automatically once
# corrected dma_port.h / uart_port.h exist or override dirs are passed).
function(_mdrv_define_fake_port_libs kind hdr_name inc_dir)
    string(TOUPPER "${kind}" _kind_up)
    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        if(NOT DEFINED _mdrv_resolved_caps_${_fam})
            continue()
        endif()
        set(_lib "mdrv_fake_${kind}_port_${_fam}")
        add_library(${_lib} STATIC
            "${MDRV_FAKE_PORT_DIR}/fake_${kind}_port.c"
        )
        target_include_directories(${_lib} PUBLIC
            "${MDRV_FAKE_PORT_DIR}"
            "${inc_dir}"
            "${_mdrv_resolved_caps_${_fam}}"
            "${MDRV_PUBLIC_INCLUDE_DIR}"
        )
        target_compile_definitions(${_lib} PUBLIC
            "MDRV_FAMILY_${_fam_up}=1"
            MDRV_HOST_TEST=1
        )
        target_link_libraries(${_lib} PUBLIC
            mdrv_reg_shim
            mdrv_test_support
            mdrv_warnings
        )
        if(TARGET mdrv_sanitizers)
            target_link_libraries(${_lib} PRIVATE mdrv_sanitizers)
        endif()
        if(TARGET mdrv_coverage)
            target_link_libraries(${_lib} PRIVATE mdrv_coverage)
        endif()
        set_target_properties(${_lib} PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
    endforeach()
endfunction()

function(mdrv_add_fake_dma_test target_name family)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS;INCLUDES;DEFINES" ${ARGN})
    string(TOLOWER "${family}" _fam_low)
    string(TOUPPER "${family}" _fam_up)
    if(NOT TARGET "mdrv_fake_dma_port_${_fam_low}")
        message(FATAL_ERROR
            "mdrv_add_fake_dma_test(${target_name}): mdrv_fake_dma_port_${_fam_low} unavailable "
            "(requires dma_port.h via src/dma or MDRV_DMA_PORT_INCLUDE_DIR).")
    endif()
    mdrv_add_host_test(${target_name}
        SOURCES ${ARG_SOURCES}
        LIBS "mdrv_fake_dma_port_${_fam_low}" ${ARG_LIBS}
        INCLUDES "${MDRV_FAKE_PORT_DIR}" "${_mdrv_resolved_dma_port_inc_dir}"
                 "${_mdrv_resolved_caps_${_fam_low}}" "${MDRV_PUBLIC_INCLUDE_DIR}" ${ARG_INCLUDES}
        DEFINES "MDRV_FAMILY_${_fam_up}=1" ${ARG_DEFINES}
    )
endfunction()

function(mdrv_add_fake_uart_test target_name family)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS;INCLUDES;DEFINES" ${ARGN})
    string(TOLOWER "${family}" _fam_low)
    string(TOUPPER "${family}" _fam_up)
    if(NOT TARGET "mdrv_fake_uart_port_${_fam_low}")
        message(FATAL_ERROR
            "mdrv_add_fake_uart_test(${target_name}): mdrv_fake_uart_port_${_fam_low} unavailable "
            "(requires uart_port.h via src/uart or MDRV_UART_PORT_INCLUDE_DIR).")
    endif()
    mdrv_add_host_test(${target_name}
        SOURCES ${ARG_SOURCES}
        LIBS "mdrv_fake_uart_port_${_fam_low}" ${ARG_LIBS}
        INCLUDES "${MDRV_FAKE_PORT_DIR}" "${_mdrv_resolved_uart_port_inc_dir}"
                 "${_mdrv_resolved_caps_${_fam_low}}" "${MDRV_PUBLIC_INCLUDE_DIR}" ${ARG_INCLUDES}
        DEFINES "MDRV_FAMILY_${_fam_up}=1" ${ARG_DEFINES}
    )
endfunction()

if(_mdrv_resolved_dma_port_inc_dir AND MDRV_PUBLIC_INCLUDE_DIR AND _mdrv_require_all_families)
    _mdrv_define_fake_port_libs(dma dma_port.h "${_mdrv_resolved_dma_port_inc_dir}")
    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        mdrv_add_fake_dma_test("test_fake_dma_port_${_fam}_c11" "${_fam_up}"
            SOURCES "${MDRV_FAKE_PORT_DIR}/test_fake_dma_port.c"
        )
        set_target_properties("test_fake_dma_port_${_fam}_c11" PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
        if(CMAKE_CXX_COMPILER_LOADED)
            mdrv_add_fake_dma_test("test_fake_dma_port_${_fam}_cpp17" "${_fam_up}"
                SOURCES "${MDRV_FAKE_PORT_DIR}/test_fake_dma_port_cpp17.cpp"
            )
            set_target_properties("test_fake_dma_port_${_fam}_cpp17" PROPERTIES
                CXX_STANDARD 17
                CXX_STANDARD_REQUIRED ON
                CXX_EXTENSIONS OFF
            )
        endif()
    endforeach()
else()
    message(STATUS
        "mdrv tests: fake DMA port targets skipped until dma_port.h is present "
        "(set MDRV_DMA_PORT_INCLUDE_DIR to test against scratch headers)")
endif()

if(_mdrv_resolved_uart_port_inc_dir AND MDRV_PUBLIC_INCLUDE_DIR AND _mdrv_require_all_families)
    _mdrv_define_fake_port_libs(uart uart_port.h "${_mdrv_resolved_uart_port_inc_dir}")
    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        mdrv_add_fake_uart_test("test_fake_uart_port_${_fam}_c11" "${_fam_up}"
            SOURCES "${MDRV_FAKE_PORT_DIR}/test_fake_uart_port.c"
        )
        set_target_properties("test_fake_uart_port_${_fam}_c11" PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )
        if(CMAKE_CXX_COMPILER_LOADED)
            mdrv_add_fake_uart_test("test_fake_uart_port_${_fam}_cpp17" "${_fam_up}"
                SOURCES "${MDRV_FAKE_PORT_DIR}/test_fake_uart_port_cpp17.cpp"
            )
            set_target_properties("test_fake_uart_port_${_fam}_cpp17" PROPERTIES
                CXX_STANDARD 17
                CXX_STANDARD_REQUIRED ON
                CXX_EXTENSIONS OFF
            )
        endif()
    endforeach()
else()
    message(STATUS
        "mdrv tests: fake UART port targets skipped until uart_port.h is present "
        "(set MDRV_UART_PORT_INCLUDE_DIR to test against scratch headers)")
endif()

# Real register-backend tests against the shadow CMSIS bank (no fake ports).
# Compiles A2-owned src/port/<family>/*.c directly when those sources exist;
# skipped cleanly pre-integration so the A3 branch stays buildable.
function(mdrv_add_backend_test target_name family)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS;INCLUDES;DEFINES" ${ARGN})
    string(TOUPPER "${family}" _fam_up)
    string(TOLOWER "${family}" _fam_low)
    if(NOT TARGET "mdrv_shadow_${_fam_low}")
        message(FATAL_ERROR
            "mdrv_add_backend_test(${target_name}): mdrv_shadow_${_fam_low} unavailable")
    endif()
    set(_backend_includes "")
    if(IS_DIRECTORY "${MDRV_REPO_ROOT}/src")
        list(APPEND _backend_includes "${MDRV_REPO_ROOT}/src")
    endif()
    mdrv_add_port_test(${target_name} "${_fam_up}"
        SOURCES ${ARG_SOURCES}
        LIBS "mdrv_shadow_${_fam_low}" ${ARG_LIBS}
        INCLUDES ${_backend_includes} ${ARG_INCLUDES}
        DEFINES ${ARG_DEFINES}
    )
endfunction()

set(_mdrv_any_backend_test OFF)
foreach(_fam IN ITEMS f1 f4 h7)
    string(TOUPPER "${_fam}" _fam_up)
    if(_fam STREQUAL "h7")
        set(_uart_src "uart_v2.c")
    else()
        set(_uart_src "uart_v1.c")
    endif()
    set(_bsrc "${MDRV_REPO_ROOT}/src/port/${_fam}")
    set(_all_backend_sources ON)
    foreach(_f "dma_${_fam}.c" "dma_map_${_fam}.c" "${_uart_src}" "irq_dma.c" "irq_uart.c")
        if(NOT EXISTS "${_bsrc}/${_f}")
            set(_all_backend_sources OFF)
        endif()
    endforeach()
    if(_all_backend_sources AND DEFINED _mdrv_resolved_caps_${_fam} AND
       MDRV_PORT_COMMON_DIR AND MDRV_PUBLIC_INCLUDE_DIR)
        mdrv_add_backend_test("test_port_backend_${_fam}" "${_fam_up}"
            SOURCES
                "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/backends/backend_test_support.c"
                "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/backends/test_port_backend.c"
                "${_bsrc}/dma_${_fam}.c"
                "${_bsrc}/dma_map_${_fam}.c"
                "${_bsrc}/${_uart_src}"
                "${_bsrc}/irq_dma.c"
                "${_bsrc}/irq_uart.c"
            DEFINES
                MDRV_DMA_DEFINE_IRQ_HANDLERS=1
                MDRV_UART_DEFINE_IRQ_HANDLERS=1
        )
        set_target_properties("test_port_backend_${_fam}" PROPERTIES
            C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
        set(_mdrv_any_backend_test ON)
    endif()
endforeach()
if(NOT _mdrv_any_backend_test)
    message(STATUS
        "mdrv tests: real backend shadow tests skipped until src/port/{f1,f4,h7} sources are present")
endif()

# Register static negative-compile and independent per-family header checks wired to
# CMake's selected compilers and per-family generated caps include paths.
find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(_neg_args
    "${MDRV_REPO_ROOT}/tools/check_negative_compile.py"
    "--root" "${MDRV_REPO_ROOT}"
    "--cc" "${CMAKE_C_COMPILER}"
)
if(CMAKE_CXX_COMPILER_LOADED AND CMAKE_CXX_COMPILER)
    list(APPEND _neg_args "--cxx" "${CMAKE_CXX_COMPILER}")
endif()
if(MDRV_GENERATED_INCLUDE_DIR)
    if(NOT IS_DIRECTORY "${MDRV_GENERATED_INCLUDE_DIR}")
        message(FATAL_ERROR "MDRV_GENERATED_INCLUDE_DIR does not exist: ${MDRV_GENERATED_INCLUDE_DIR}")
    endif()
    list(APPEND _neg_args "-I" "${MDRV_GENERATED_INCLUDE_DIR}")
endif()

foreach(_fam IN ITEMS f1 f4 h7)
    if(DEFINED _mdrv_resolved_caps_${_fam})
        list(APPEND _neg_args "--family-include" "${_fam}=${_mdrv_resolved_caps_${_fam}}")
    endif()
endforeach()

if(MDRV_TESTS_STANDALONE AND NOT _mdrv_has_public_headers)
    list(APPEND _neg_args "--pre-skeleton")
endif()

add_test(
    NAME static_negative_compile
    COMMAND "${Python3_EXECUTABLE}" ${_neg_args}
)
set_tests_properties(static_negative_compile PROPERTIES TIMEOUT 60)

if(_mdrv_require_all_families)
    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        set(_fam_dir "${_mdrv_resolved_caps_${_fam}}")
        set(_hdr_args
            "${MDRV_REPO_ROOT}/tools/check_headers.py"
            "--root" "${MDRV_REPO_ROOT}"
            "--include-dir" "${MDRV_REPO_ROOT}/include"
            "--cc" "${CMAKE_C_COMPILER}"
            "-I" "${_fam_dir}"
            "-D" "MDRV_FAMILY_${_fam_up}=1"
        )
        if(CMAKE_CXX_COMPILER_LOADED AND CMAKE_CXX_COMPILER)
            list(APPEND _hdr_args "--cxx" "${CMAKE_CXX_COMPILER}")
        endif()
        if(MDRV_GENERATED_INCLUDE_DIR)
            list(APPEND _hdr_args "-I" "${MDRV_GENERATED_INCLUDE_DIR}")
        endif()
        add_test(
            NAME "static_public_headers_${_fam}"
            COMMAND "${Python3_EXECUTABLE}" ${_hdr_args}
        )
        set_tests_properties("static_public_headers_${_fam}" PROPERTIES TIMEOUT 60)

        # Static ABI & MDRV_*_DEFAULT instantiation checks across all three families
        mdrv_add_host_test("static_abi_defaults_${_fam}_c11"
            SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/static/abi/abi_defaults_check.c"
            INCLUDES "${_fam_dir}" "${MDRV_REPO_ROOT}/include"
            DEFINES "MDRV_FAMILY_${_fam_up}=1"
        )
        set_target_properties("static_abi_defaults_${_fam}_c11" PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
            C_EXTENSIONS OFF
        )

        if(CMAKE_CXX_COMPILER_LOADED)
            mdrv_add_host_test("static_abi_defaults_${_fam}_cpp17"
                SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/static/abi/abi_defaults_check_cpp17.cpp"
                INCLUDES "${_fam_dir}" "${MDRV_REPO_ROOT}/include"
                DEFINES "MDRV_FAMILY_${_fam_up}=1"
            )
            set_target_properties("static_abi_defaults_${_fam}_cpp17" PROPERTIES
                CXX_STANDARD 17
                CXX_STANDARD_REQUIRED ON
                CXX_EXTENSIONS OFF
            )
        endif()
    endforeach()
endif()

# Integrated P1+ hook: core tests (A3) and driver unit tests (A2)
if(NOT TARGET mdrv::core AND MDRV_CORE_SRC_DIR)
    if(NOT MDRV_PUBLIC_INCLUDE_DIR)
        message(FATAL_ERROR
            "MDRV_CORE_SRC_DIR requires MDRV_PUBLIC_INCLUDE_DIR when mdrv::core is not defined.")
    endif()
    get_filename_component(_mdrv_core_src_parent "${MDRV_CORE_SRC_DIR}" DIRECTORY)
    add_library(mdrv_core_standalone STATIC
        "${MDRV_CORE_SRC_DIR}/ringbuf.c"
        "${MDRV_CORE_SRC_DIR}/timeout.c"
        "${MDRV_CORE_SRC_DIR}/crit.c"
        "${MDRV_CORE_SRC_DIR}/status_str.c"
    )
    target_include_directories(mdrv_core_standalone PUBLIC
        "${_mdrv_core_src_parent}"
        "${MDRV_PUBLIC_INCLUDE_DIR}"
    )
    target_link_libraries(mdrv_core_standalone PUBLIC mdrv_warnings)
    if(TARGET mdrv_sanitizers)
        target_link_libraries(mdrv_core_standalone PRIVATE mdrv_sanitizers)
    endif()
    if(TARGET mdrv_coverage)
        target_link_libraries(mdrv_core_standalone PRIVATE mdrv_coverage)
    endif()
    set_target_properties(mdrv_core_standalone PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
    add_library(mdrv::core ALIAS mdrv_core_standalone)
elseif(TARGET mdrv_core AND NOT TARGET mdrv_core_standalone)
    # Ensure root-defined mdrv_core receives host-only sanitizer/coverage instrumentation
    # until A1 wires mdrv_sanitizers/mdrv_coverage directly in root CMakeLists.txt (REQ-QA-ARCH-004).
    if(TARGET mdrv_sanitizers)
        target_link_libraries(mdrv_core PRIVATE mdrv_sanitizers)
    endif()
    if(TARGET mdrv_coverage)
        target_link_libraries(mdrv_core PRIVATE mdrv_coverage)
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit/core/CMakeLists.txt" AND TARGET mdrv::core)
    add_subdirectory(unit/core)
endif()

# A2-owned driver unit tests (preserved under A2 ownership)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit/drivers/CMakeLists.txt")
    add_subdirectory(unit/drivers)
endif()
