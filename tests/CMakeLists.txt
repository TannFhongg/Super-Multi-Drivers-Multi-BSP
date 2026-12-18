# tests/CMakeLists.txt — Owned by Agent 3 (Quality)
# Supports both integrated inclusion via A1's root CMakeLists.txt
# (`if(MDRV_BUILD_TESTS) add_subdirectory(tests) endif()`) and standalone
# host verification (`cmake -S tests -B build-tests -G Ninja`).

cmake_minimum_required(VERSION 3.25)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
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
    set(MDRV_REPO_ROOT "${CMAKE_SOURCE_DIR}")
endif()

if(CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "tests/CMakeLists.txt is host-only and must not be cross-compiled")
endif()

set(MDRV_GENERATED_INCLUDE_DIR "" CACHE PATH
    "Optional generated include directory for host tests")
set(MDRV_CAPS_F1_INCLUDE_DIR "" CACHE PATH
    "Per-family generated include dir providing F1 mdrv/caps.h")
set(MDRV_CAPS_F4_INCLUDE_DIR "" CACHE PATH
    "Per-family generated include dir providing F4 (BlackPill) mdrv/caps.h")
set(MDRV_CAPS_H7_INCLUDE_DIR "" CACHE PATH
    "Per-family generated include dir providing H7 mdrv/caps.h")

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
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/port/fake_port_common.c"
)
target_include_directories(mdrv_reg_shim PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/regs"
    "${CMAKE_CURRENT_SOURCE_DIR}/mocks/port"
)
target_compile_definitions(mdrv_reg_shim PUBLIC MDRV_HOST_TEST=1)
target_link_libraries(mdrv_reg_shim PUBLIC mdrv_warnings)

function(mdrv_add_host_test target_name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    add_executable(${target_name} ${ARG_SOURCES})
    target_compile_definitions(${target_name} PRIVATE MDRV_HOST_TEST=1)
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

# Register static negative-compile check suite wired to CMake's compilers and per-family caps
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    set(_neg_args
        "${MDRV_REPO_ROOT}/tools/check_negative_compile.py"
        "--root" "${MDRV_REPO_ROOT}"
        "--cc" "${CMAKE_C_COMPILER}"
    )
    if(CMAKE_CXX_COMPILER_LOADED AND CMAKE_CXX_COMPILER)
        list(APPEND _neg_args "--cxx" "${CMAKE_CXX_COMPILER}")
    endif()
    if(MDRV_GENERATED_INCLUDE_DIR)
        list(APPEND _neg_args "-I" "${MDRV_GENERATED_INCLUDE_DIR}")
    endif()

    foreach(_fam IN ITEMS f1 f4 h7)
        string(TOUPPER "${_fam}" _fam_up)
        set(_fam_dir "${MDRV_CAPS_${_fam_up}_INCLUDE_DIR}")
        if(NOT _fam_dir AND EXISTS "${CMAKE_BINARY_DIR}/generated/${_fam}/include")
            set(_fam_dir "${CMAKE_BINARY_DIR}/generated/${_fam}/include")
        endif()
        if(_fam_dir)
            list(APPEND _neg_args "--family-include" "${_fam}=${_fam_dir}")
        endif()
    endforeach()

    if(NOT EXISTS "${MDRV_REPO_ROOT}/include/mdrv")
        list(APPEND _neg_args "--pre-skeleton")
    endif()

    add_test(
        NAME static_negative_compile
        COMMAND "${Python3_EXECUTABLE}" ${_neg_args}
    )
    set_tests_properties(static_negative_compile PROPERTIES TIMEOUT 60)
endif()

# Integrated P1+ hook: core tests (A3) and driver unit tests (A2)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit/core/CMakeLists.txt" AND TARGET mdrv::core)
    add_subdirectory(unit/core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit/drivers/CMakeLists.txt")
    add_subdirectory(unit/drivers)
endif()
