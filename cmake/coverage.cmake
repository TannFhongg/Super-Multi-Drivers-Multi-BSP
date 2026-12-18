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
    else()
        message(FATAL_ERROR
            "Unsupported compiler '${CMAKE_C_COMPILER_ID}' for MDRV_ENABLE_COVERAGE")
    endif()
endif()
