# cmake/warnings.cmake
# Owned by Agent 3 (Quality).
# Provides the `mdrv_warnings` INTERFACE target consumed by all production,
# board, example, and test targets in `mdrv`.
# Applies separate, compiler-probed strict warning flags for C and (when enabled) C++.

include_guard(GLOBAL)
include(CheckCCompilerFlag)

option(MDRV_WERROR "Treat all compiler warnings as errors" ON)
set(MDRV_STACK_USAGE_LIMIT "512" CACHE STRING
    "Stack usage warning threshold in bytes for GCC -Wstack-usage=")
set(MDRV_FRAME_LARGER_THAN_LIMIT "512" CACHE STRING
    "Stack frame warning threshold in bytes for -Wframe-larger-than=")
option(MDRV_ENABLE_STACK_USAGE "Emit .su stack usage files (-fstack-usage)" ON)

add_library(mdrv_warnings INTERFACE)
add_library(mdrv::warnings ALIAS mdrv_warnings)

# Probe with -Werror so compilers (notably Clang) do not accept unknown flags
# with only a warning.
function(_mdrv_add_c_warning_if_supported target flag)
    string(MAKE_C_IDENTIFIER "MDRV_HAS_C_FLAG_${flag}" _var)
    set(_saved_req_flags "${CMAKE_REQUIRED_FLAGS}")
    set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -Werror")
    check_c_compiler_flag("${flag}" "${_var}")
    set(CMAKE_REQUIRED_FLAGS "${_saved_req_flags}")
    if(${_var})
        target_compile_options(${target} INTERFACE
            $<$<COMPILE_LANGUAGE:C>:${flag}>
        )
    endif()
endfunction()

function(_mdrv_add_cxx_warning_if_supported target flag)
    string(MAKE_C_IDENTIFIER "MDRV_HAS_CXX_FLAG_${flag}" _var)
    set(_saved_req_flags "${CMAKE_REQUIRED_FLAGS}")
    set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -Werror")
    check_cxx_compiler_flag("${flag}" "${_var}")
    set(CMAKE_REQUIRED_FLAGS "${_saved_req_flags}")
    if(${_var})
        target_compile_options(${target} INTERFACE
            $<$<COMPILE_LANGUAGE:CXX>:${flag}>
        )
    endif()
endfunction()

set(_mdrv_base_c_warnings
    -Wall
    -Wextra
    -Wpedantic
    -Werror=implicit-function-declaration
    -Werror=incompatible-pointer-types
    -Werror=int-conversion
    -Wshadow
    -Wconversion
    -Wsign-conversion
    -Wcast-qual
    -Wcast-align
    -Wstrict-prototypes
    -Wmissing-prototypes
    -Wmissing-declarations
    -Wundef
    -Wpointer-arith
    -Wvla
    -Wfloat-equal
    -Wdouble-promotion
    -Wformat=2
    -Wswitch-enum
    -Wnull-dereference
    -Wwrite-strings
    -Wshift-overflow=2
    -Wstrict-aliasing=2
)

foreach(_flag IN LISTS _mdrv_base_c_warnings)
    _mdrv_add_c_warning_if_supported(mdrv_warnings "${_flag}")
endforeach()

if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set(_mdrv_gcc_c_warnings
        -Wduplicated-cond
        -Wduplicated-branches
        -Wlogical-op
        -Wjump-misses-init
    )
    foreach(_flag IN LISTS _mdrv_gcc_c_warnings)
        _mdrv_add_c_warning_if_supported(mdrv_warnings "${_flag}")
    endforeach()

    if(MDRV_STACK_USAGE_LIMIT GREATER 0)
        _mdrv_add_c_warning_if_supported(
            mdrv_warnings "-Wstack-usage=${MDRV_STACK_USAGE_LIMIT}"
        )
    endif()

    if(MDRV_ENABLE_STACK_USAGE)
        _mdrv_add_c_warning_if_supported(mdrv_warnings "-fstack-usage")
    endif()
endif()

if(MDRV_FRAME_LARGER_THAN_LIMIT GREATER 0)
    _mdrv_add_c_warning_if_supported(
        mdrv_warnings "-Wframe-larger-than=${MDRV_FRAME_LARGER_THAN_LIMIT}"
    )
endif()

get_property(_mdrv_enabled_langs GLOBAL PROPERTY ENABLED_LANGUAGES)
if("CXX" IN_LIST _mdrv_enabled_langs)
    include(CheckCXXCompilerFlag)
    set(_mdrv_base_cxx_warnings
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
        -Wsign-conversion
        -Wcast-qual
        -Wcast-align
        -Wundef
        -Wpointer-arith
        -Wvla
        -Wfloat-equal
        -Wdouble-promotion
        -Wformat=2
        -Wswitch-enum
        -Wnull-dereference
        -Wstrict-aliasing=2
        -Woverloaded-virtual
        -Wnon-virtual-dtor
    )
    foreach(_flag IN LISTS _mdrv_base_cxx_warnings)
        _mdrv_add_cxx_warning_if_supported(mdrv_warnings "${_flag}")
    endforeach()

    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        foreach(_flag IN ITEMS -Wduplicated-cond -Wduplicated-branches -Wlogical-op)
            _mdrv_add_cxx_warning_if_supported(mdrv_warnings "${_flag}")
        endforeach()
    endif()
endif()

if(MDRV_WERROR)
    target_compile_options(mdrv_warnings INTERFACE
        $<$<COMPILE_LANGUAGE:C>:-Werror>
        $<$<COMPILE_LANGUAGE:CXX>:-Werror>
    )
endif()
