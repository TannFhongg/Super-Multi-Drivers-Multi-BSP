# cmake/coverage.cmake
# Owned by Agent 3 (Quality).
# Provides `mdrv_coverage` INTERFACE target for host coverage builds and
# optional gcovr report target generation.

include_guard(GLOBAL)

option(MDRV_ENABLE_COVERAGE "Enable gcov coverage instrumentation on host builds" OFF)

add_library(mdrv_coverage INTERFACE)
add_library(mdrv::coverage ALIAS mdrv_coverage)

if(MDRV_ENABLE_COVERAGE)
    if(CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR
            "MDRV_ENABLE_COVERAGE=ON is forbidden in cross-compiled firmware builds")
    endif()

    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(mdrv_coverage INTERFACE
            --coverage
            -O0
            -g
        )
        target_link_options(mdrv_coverage INTERFACE
            --coverage
        )
        find_program(MDRV_GCOVR_BIN gcovr)
        find_program(MDRV_GCOV_BIN gcov)
        if(MDRV_GCOVR_BIN)
            message(STATUS "mdrv_coverage: using gcovr (${MDRV_GCOVR_BIN})")
        elseif(MDRV_GCOV_BIN)
            message(STATUS "mdrv_coverage: gcovr not found; use tools/collect_gcov.py with ${MDRV_GCOV_BIN}")
        else()
            message(STATUS "mdrv_coverage: neither gcovr nor gcov found on PATH")
        endif()
    else()
        message(FATAL_ERROR
            "Unsupported compiler '${CMAKE_C_COMPILER_ID}' for MDRV_ENABLE_COVERAGE")
    endif()
endif()
