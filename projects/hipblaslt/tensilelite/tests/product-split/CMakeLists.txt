# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.25)
project(TensileLiteProductSplitHost LANGUAGES C CXX)
include(CTest)

set(TL22_NATIVE_BUILD "" CACHE PATH "Completed native gfx950 device library build from this checkout")
set(TL22_NATIVE_LOG "" CACHE FILEPATH "Log from the initial build of the native device library target")

function(add_host)
    set(BUILD_TESTING OFF)
    set(GPU_TARGETS gfx950)
    set(HIPBLASLT_ENABLE_HOST OFF)
    set(HIPBLASLT_ENABLE_DEVICE OFF)
    set(HIPBLASLT_ENABLE_CLIENT OFF)
    set(HIPBLASLT_ENABLE_MXDATAGENERATOR OFF)
    set(HIPBLASLT_ENABLE_YAML OFF)
    set(HIPBLASLT_ENABLE_ROCROLLER OFF)
    set(TENSILELITE_ENABLE_HOST ON)
    set(TENSILELITE_ENABLE_CLIENT OFF)
    set(TENSILELITE_BUILD_SHARED_LIBS OFF)
    set(TENSILELITE_BUILD_TESTING OFF)
    add_subdirectory("../../.." hipblaslt EXCLUDE_FROM_ALL)
endfunction()
add_host()

add_executable(codegen-k0-split-host-fixture host-invocations.cpp hip-guard.cpp)
target_compile_features(codegen-k0-split-host-fixture PRIVATE cxx_std_20)
target_link_libraries(codegen-k0-split-host-fixture PRIVATE roc::tensilelite-host)
# The ROCm headers require HIP language mode; this fixture emits only host code.
set_source_files_properties(host-invocations.cpp PROPERTIES
    COMPILE_OPTIONS "-x;hip;--offload-arch=gfx950;--cuda-host-only")

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/hip-guard-symbols.inc" guard_lines REGEX "^TL_GUARD")
foreach(guard IN LISTS guard_lines)
    string(REGEX REPLACE "^TL_GUARD\\(([^)]+)\\)$" "\\1" guard "${guard}")
    target_link_options(codegen-k0-split-host-fixture PRIVATE "LINKER:--wrap=${guard}")
endforeach()
target_link_options(codegen-k0-split-host-fixture PRIVATE
    "LINKER:--wrap=_ZN11TensileLite3hip16GetCurrentDeviceEv")

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_program(TL22_READELF NAMES llvm-readelf HINTS "${ROCM_PATH}/lib/llvm/bin" REQUIRED)
    if(NOT TL22_NATIVE_BUILD OR NOT TL22_NATIVE_LOG)
        message(FATAL_ERROR "Set TL22_NATIVE_BUILD and TL22_NATIVE_LOG to the native gfx950 device build and its build log")
    endif()
    add_test(NAME codegen-k0-split-host
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
            --fixture "$<TARGET_FILE:codegen-k0-split-host-fixture>"
            --build "${TL22_NATIVE_BUILD}" --log "${TL22_NATIVE_LOG}"
            --readelf "${TL22_READELF}"
            --expected "${CMAKE_CURRENT_SOURCE_DIR}/expected-invocations.jsonl"
            --report "${CMAKE_CURRENT_BINARY_DIR}/codegen-k0-split-host.json")
    set_tests_properties(codegen-k0-split-host PROPERTIES LABELS "cpu;product"
        ENVIRONMENT "TENSILE_DB=0")
endif()
