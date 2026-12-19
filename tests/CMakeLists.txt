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

set(_mdrv_default_port_common_dir "")
if(EXISTS "${MDRV_REPO_ROOT}/src/port/common/reg.h")
    set(_mdrv_default_port_common_dir "${MDRV_REPO_ROOT}/src/port/common")
endif()
set(MDRV_PORT_COMMON_DIR "${_mdrv_default_port_common_dir}" CACHE PATH
    "Optional path to A2 src/port/common headers for host register/port tests")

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

add_library(mdrv_test_support STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/support/mdrv_test.c"
)
target_include_directories(mdrv_test_support PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/support"
)
target_compile_definitions(mdrv_test_support PUBLIC MDRV_HOST_TEST=1)
target_link_libraries(mdrv_test_support PUBLIC mdrv_warnings)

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
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS;INCLUDES;DEFINES" ${ARGN})
    string(TOUPPER "${family}" _fam_up)
    if(NOT _fam_up MATCHES "^(F1|F4|H7)$")
        message(FATAL_ERROR
            "mdrv_add_port_test(${target_name}): unsupported family '${family}'; "
            "expected F1, F4, or H7.")
    endif()
    if(NOT ARG_SOURCES)
        message(FATAL_ERROR
            "mdrv_add_port_test(${target_name}): SOURCES is required.")
    endif()

    set(_port_includes ${ARG_INCLUDES})
    if(MDRV_PORT_COMMON_DIR AND IS_DIRECTORY "${MDRV_PORT_COMMON_DIR}")
        list(APPEND _port_includes "${MDRV_PORT_COMMON_DIR}")
    endif()

    mdrv_add_host_test(${target_name}
        SOURCES ${ARG_SOURCES}
        LIBS ${ARG_LIBS}
        INCLUDES ${_port_includes}
        DEFINES "MDRV_FAMILY_${_fam_up}=1" "MDRV_HOST_TEST=1" ${ARG_DEFINES}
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

if(MDRV_PORT_COMMON_DIR)
    if(NOT EXISTS "${MDRV_PORT_COMMON_DIR}/reg.h")
        message(FATAL_ERROR
            "MDRV_PORT_COMMON_DIR does not contain reg.h: ${MDRV_PORT_COMMON_DIR}")
    endif()

    mdrv_add_port_test(test_port_common_reg_c11 F1
        SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_port_common_reg.c"
    )
    set_target_properties(test_port_common_reg_c11 PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )

    if(CMAKE_CXX_COMPILER_LOADED)
        mdrv_add_port_test(test_port_common_reg_cpp17 F1
            SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs/test_port_common_reg_cpp17.cpp"
        )
        set_target_properties(test_port_common_reg_cpp17 PROPERTIES
            CXX_STANDARD 17
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
        )
    endif()
endif()

# Register static negative-compile and independent per-family header checks wired to
# CMake's selected compilers and per-family generated caps include paths.
find_package(Python3 COMPONENTS Interpreter REQUIRED)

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
        list(APPEND _neg_args "--family-include" "${_fam}=${_fam_dir}")
        set(_mdrv_resolved_caps_${_fam} "${_fam_dir}")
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
    endforeach()
endif()

# Integrated P1+ hook: core tests (A3) and driver unit tests (A2)
if(MDRV_CORE_SRC_DIR AND NOT EXISTS "${MDRV_CORE_SRC_DIR}/ringbuf.h")
    message(FATAL_ERROR "MDRV_CORE_SRC_DIR does not contain ringbuf.h: ${MDRV_CORE_SRC_DIR}")
endif()
if(MDRV_PUBLIC_INCLUDE_DIR AND NOT EXISTS "${MDRV_PUBLIC_INCLUDE_DIR}/mdrv/status.h")
    message(FATAL_ERROR
        "MDRV_PUBLIC_INCLUDE_DIR does not contain mdrv/status.h: ${MDRV_PUBLIC_INCLUDE_DIR}")
endif()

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
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit/core/CMakeLists.txt" AND TARGET mdrv::core)
    add_subdirectory(unit/core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit/drivers/CMakeLists.txt")
    add_subdirectory(unit/drivers)
endif()
