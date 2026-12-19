# cmake/sanitizers.cmake
# Owned by Agent 3 (Quality).
# Provides `mdrv_sanitizers` INTERFACE target for host test and fuzz builds.
# Never permitted in cross-compiled ARM firmware builds.

include_guard(GLOBAL)
include(CheckCSourceCompiles)

option(MDRV_ENABLE_SANITIZERS "Enable ASan + UBSan on host test/fuzz builds" OFF)
set(MDRV_SANITIZERS "address,undefined" CACHE STRING
    "Comma-separated -fsanitize= list for host builds")

add_library(mdrv_sanitizers INTERFACE)
add_library(mdrv::sanitizers ALIAS mdrv_sanitizers)

if(MDRV_ENABLE_SANITIZERS)
    if(CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR
            "MDRV_ENABLE_SANITIZERS=ON is forbidden in cross-compiled firmware builds")
    endif()

    if(NOT MDRV_SANITIZERS)
        message(FATAL_ERROR "MDRV_SANITIZERS cannot be empty when MDRV_ENABLE_SANITIZERS=ON")
    endif()

    set(_mdrv_san_flags
        "-fsanitize=${MDRV_SANITIZERS}"
        "-fno-sanitize-recover=all"
        "-fno-omit-frame-pointer"
        "-g"
    )

    set(_saved_flags "${CMAKE_REQUIRED_FLAGS}")
    set(CMAKE_REQUIRED_FLAGS "-fsanitize=${MDRV_SANITIZERS} -fno-sanitize-recover=all")
    check_c_source_compiles(
        "int main(void) { return 0; }"
        MDRV_SANITIZERS_SUPPORTED
    )
    set(CMAKE_REQUIRED_FLAGS "${_saved_flags}")

    if(NOT MDRV_SANITIZERS_SUPPORTED)
        message(FATAL_ERROR
            "Requested host sanitizers (${MDRV_SANITIZERS}) failed compile/link check "
            "with compiler ${CMAKE_C_COMPILER_ID} (${CMAKE_C_COMPILER}). "
            "Note: Windows MSYS2 UCRT64 GCC does not ship libasan/libubsan; "
            "use a Linux Clang/GCC toolchain or the pinned CI container.")
    endif()

    target_compile_options(mdrv_sanitizers INTERFACE ${_mdrv_san_flags})
    target_link_options(mdrv_sanitizers INTERFACE
        "-fsanitize=${MDRV_SANITIZERS}"
        "-fno-sanitize-recover=all"
    )
endif()
