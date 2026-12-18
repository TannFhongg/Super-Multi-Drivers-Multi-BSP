# tests/unit/core/CMakeLists.txt — Owned by Agent 3 (Quality)
# Registers deterministic C11 and C++17 host unit tests for portable core modules.

set(_mdrv_core_target "")
if(TARGET mdrv::core)
    set(_mdrv_core_target mdrv::core)
elseif(TARGET mdrv_core)
    set(_mdrv_core_target mdrv_core)
else()
    message(FATAL_ERROR "tests/unit/core requires target mdrv::core or mdrv_core")
endif()

function(_mdrv_add_core_unit_test target_name source_file)
    set(_extra_includes "")
    if(MDRV_CORE_SRC_DIR)
        get_filename_component(_mdrv_core_src_parent "${MDRV_CORE_SRC_DIR}" DIRECTORY)
        list(APPEND _extra_includes "${_mdrv_core_src_parent}")
    elseif(EXISTS "${MDRV_REPO_ROOT}/src/core/ringbuf.h")
        list(APPEND _extra_includes "${MDRV_REPO_ROOT}/src")
    endif()
    if(MDRV_PUBLIC_INCLUDE_DIR)
        list(APPEND _extra_includes "${MDRV_PUBLIC_INCLUDE_DIR}")
    elseif(EXISTS "${MDRV_REPO_ROOT}/include/mdrv/status.h")
        list(APPEND _extra_includes "${MDRV_REPO_ROOT}/include")
    endif()

    mdrv_add_host_test(${target_name}
        SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/${source_file}"
        LIBS ${_mdrv_core_target}
        INCLUDES ${_extra_includes}
    )
    set_target_properties(${target_name} PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )
endfunction()

_mdrv_add_core_unit_test(test_core_ringbuf_c11 test_core_ringbuf.c)
_mdrv_add_core_unit_test(test_core_timeout_c11 test_core_timeout.c)
_mdrv_add_core_unit_test(test_core_crit_tick_c11 test_core_crit_tick.c)
_mdrv_add_core_unit_test(test_core_status_str_c11 test_core_status_str.c)

if(CMAKE_CXX_COMPILER_LOADED)
    set(_cpp_extra_includes "")
    if(MDRV_CORE_SRC_DIR)
        get_filename_component(_mdrv_cpp_core_parent "${MDRV_CORE_SRC_DIR}" DIRECTORY)
        list(APPEND _cpp_extra_includes "${_mdrv_cpp_core_parent}")
    elseif(EXISTS "${MDRV_REPO_ROOT}/src/core/ringbuf.h")
        list(APPEND _cpp_extra_includes "${MDRV_REPO_ROOT}/src")
    endif()
    if(MDRV_PUBLIC_INCLUDE_DIR)
        list(APPEND _cpp_extra_includes "${MDRV_PUBLIC_INCLUDE_DIR}")
    elseif(EXISTS "${MDRV_REPO_ROOT}/include/mdrv/status.h")
        list(APPEND _cpp_extra_includes "${MDRV_REPO_ROOT}/include")
    endif()

    mdrv_add_host_test(test_core_cpp17
        SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_core_cpp17.cpp"
        LIBS ${_mdrv_core_target}
        INCLUDES ${_cpp_extra_includes}
    )
    set_target_properties(test_core_cpp17 PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
endif()
