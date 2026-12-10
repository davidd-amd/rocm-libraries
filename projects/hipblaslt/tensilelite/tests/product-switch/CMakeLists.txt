# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.25.2)
project(TL22ProductDeviceLibrary LANGUAGES CXX)
set(TL22_HIPBLASLT_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../.."
    CACHE PATH "hipBLASLt tree providing the device library entry")
set(hipblaslt_SOURCE_DIR "${TL22_HIPBLASLT_SOURCE}")
set(hipblaslt_BINARY_DIR "${CMAKE_BINARY_DIR}")
list(APPEND CMAKE_MODULE_PATH "${hipblaslt_SOURCE_DIR}/tensilelite/cmake")
set(HIPBLASLT_ENABLE_LAZY_LOAD ON)
set(HIPBLASLT_ENABLE_YAML OFF)
set(HIPBLASLT_ENABLE_EXTOPS OFF)
set(HIPBLASLT_ENABLE_MATRIX_TRANSFORM OFF)
set(HIPBLASLT_LIBLOGIC_PATH "${TL22_LOGIC_DIR}")
set(TENSILELITE_GPU_TARGETS gfx950)
set(TENSILELITE_BUILD_PARALLEL_LEVEL 1)
set(TENSILELITE_KEEP_BUILD_TMP ON)
set(TENSILELITE_OFFLOADBUNDLER "${TL22_SDK}/lib/llvm/bin/clang-offload-bundler")
add_subdirectory("${hipblaslt_SOURCE_DIR}/device-library" device-library)

if(TL22_SWITCH_COMPARATOR)
    set(TL22_REPLAY_ROOT "${CMAKE_CURRENT_BINARY_DIR}" CACHE PATH "Completed product switch runs")
    set(TL22_SWITCH_MODE "all" CACHE STRING "Product switch evidence mode")
    enable_testing()
    set(switch_check "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_LIST_DIR}/verify-switch.py"
        --root "${TL22_REPLAY_ROOT}"
        --comparator "${TL22_SWITCH_COMPARATOR}"
        --worker-reference "${CMAKE_CURRENT_LIST_DIR}/incumbent-worker.json")
    add_test(NAME codegen-product-switch COMMAND ${switch_check} --mode "${TL22_SWITCH_MODE}"
        --receipt "${CMAKE_CURRENT_BINARY_DIR}/receipt.json")
    if(TL22_SWITCH_MODE STREQUAL "rollback_off")
        add_test(NAME codegen-rollback COMMAND ${switch_check} --mode rollback
            --receipt "${CMAKE_CURRENT_BINARY_DIR}/rollback-receipt.json")
    endif()
endif()
