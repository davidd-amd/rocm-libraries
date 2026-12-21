# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)
project(TensileLiteKernelEmission LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
option(TL_ENABLE_LLVM_LDS_PILOT "Use the experimental LDS reduction in the LLVM generator" OFF)
option(TL_ENABLE_ASSEMBLY_CHECKS "Assemble the gfx950 probes with LLVM tools" ON)
option(TL_ENABLE_LLVM_CODEGEN "Generate the K0 full-tile split count with LLVM 20.1.2" OFF)
option(TL_ENABLE_LLVM_ORDINARY "Build the whole-function ordinary gfx950 LLVM generator" OFF)
option(TL_ENABLE_LLVM_LTO "Use full device LTO in the standalone LLVM generator" OFF)
set(TL_ROCJITSU_GFX90A_RUNNER "" CACHE FILEPATH "Optional shared GEMM rocJitsu runner for gfx90a")
set(TL_ROCJITSU_GFX90A_CONFIG "" CACHE FILEPATH "Functional rocJitsu configuration for gfx90a")
if(TL_ROCJITSU_GFX90A_RUNNER OR TL_ROCJITSU_GFX90A_CONFIG)
    if(NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS AND TL_ENABLE_LLVM_ORDINARY
            AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG
            AND EXISTS "${TL_ROCJITSU_GFX90A_RUNNER}" AND EXISTS "${TL_ROCJITSU_GFX90A_CONFIG}"))
        message(FATAL_ERROR "gfx90a rocJitsu tests require assembly checks, the LLVM SDK and LDS pilot, a runner, and a simulator configuration")
    endif()
endif()
set(TL_ROCJITSU_GFX942_RUNNER "" CACHE FILEPATH "Shared GEMM rocJitsu runner with the gfx942 grouped FP8 fixture")
set(TL_ROCJITSU_GFX942_CONFIG "" CACHE FILEPATH "Functional rocJitsu configuration for gfx942")
set(TL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR "" CACHE PATH "Optional pinned gfx942 FP8 row35-a/b and row258-a/b HSACOs")
if(TL_ROCJITSU_GFX942_RUNNER OR TL_ROCJITSU_GFX942_CONFIG OR TL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR)
    if(NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS AND TL_ENABLE_LLVM_ORDINARY
            AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG
            AND EXISTS "${TL_ROCJITSU_GFX942_RUNNER}" AND EXISTS "${TL_ROCJITSU_GFX942_CONFIG}"))
        message(FATAL_ERROR "gfx942 grouped FP8 replay requires assembly checks, the LLVM SDK and LDS pilot, a runner, and a simulator configuration")
    endif()
    if(TL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR AND NOT IS_DIRECTORY "${TL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR}")
        message(FATAL_ERROR "gfx942 grouped FP8 reference directory does not exist")
    endif()
endif()
set(TL_ROCJITSU_GFX950_RUNNER "" CACHE FILEPATH "Optional shared GEMM rocJitsu runner for gfx950")
set(TL_ROCJITSU_GFX950_CONFIG "" CACHE FILEPATH "Functional rocJitsu configuration for gfx950")
set(TL_ROCJITSU_GFX950_K1_RELEASE_V2_IMAGE "" CACHE FILEPATH "Optional pinned ROCm 7.2.4 gfx950 K1 solution 478706 image")
if(TL_ROCJITSU_GFX950_K1_RELEASE_V2_IMAGE AND
        (NOT TL_ROCJITSU_GFX950_RUNNER OR NOT EXISTS "${TL_ROCJITSU_GFX950_K1_RELEASE_V2_IMAGE}"))
    message(FATAL_ERROR "The gfx950 K1 v2 reference requires its code object and the gfx950 rocJitsu runner")
endif()
if(TL_ROCJITSU_GFX950_RUNNER OR TL_ROCJITSU_GFX950_CONFIG)
    if(NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS AND TL_ENABLE_LLVM_ORDINARY
            AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG
            AND EXISTS "${TL_ROCJITSU_GFX950_RUNNER}" AND EXISTS "${TL_ROCJITSU_GFX950_CONFIG}"))
        message(FATAL_ERROR "gfx950 rocJitsu tests require assembly checks, the LLVM SDK and LDS pilot, a runner, and a simulator configuration")
    endif()
endif()
set(TL_ROCJITSU_GFX950_K1_RELEASE_V2_HHS_IMAGE "" CACHE FILEPATH "Optional pinned ROCm 7.2.4 gfx950 K1 HHS solution 475760 image")
if(TL_ROCJITSU_GFX950_K1_RELEASE_V2_HHS_IMAGE AND
        (NOT TL_ROCJITSU_GFX950_RUNNER OR NOT EXISTS "${TL_ROCJITSU_GFX950_K1_RELEASE_V2_HHS_IMAGE}"))
    message(FATAL_ERROR "The gfx950 K1 HHS v2 reference requires its code object and the gfx950 rocJitsu runner")
endif()
set(TL_ROCJITSU_GFX950_K1_RELEASE_V2_LAYOUT_REFERENCE_DIR "" CACHE PATH "Optional directory of pinned gfx950 alternate-layout v2 code objects")
if(TL_ROCJITSU_GFX950_K1_RELEASE_V2_LAYOUT_REFERENCE_DIR)
    if(NOT TL_ROCJITSU_GFX950_RUNNER OR NOT IS_DIRECTORY "${TL_ROCJITSU_GFX950_K1_RELEASE_V2_LAYOUT_REFERENCE_DIR}")
        message(FATAL_ERROR "The gfx950 K1 v2 layout references require their directory and the gfx950 rocJitsu runner")
    endif()
endif()
set(TL_GFX1250_EQUALITY_CATALOG "" CACHE FILEPATH "Optional pinned gfx1250 96-CU HHS Equality YAML for StaticGrid tests")
if(TL_GFX1250_EQUALITY_CATALOG AND NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS
        AND TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG
        AND EXISTS "${TL_GFX1250_EQUALITY_CATALOG}"))
    message(FATAL_ERROR "The gfx1250 Equality test requires the catalog, LLVM SDK and LDS pilot")
endif()
set(TL_ROCJITSU_GFX1250_RUNNER "" CACHE FILEPATH "Optional gfx1250_gemm_replay executable")
set(TL_ROCJITSU_GFX1250_CONFIG "" CACHE FILEPATH "Functional rocJitsu configuration for gfx1250")
foreach(layout IN ITEMS KN MN MK KK)
    set(native_variable "TL_GFX1250_K0_${layout}_HSS_ROW0_NATIVE")
    set(${native_variable} "" CACHE FILEPATH "Optional pinned gfx1250 ordinary ${layout} HSS row-0 image")
    if(${native_variable} AND NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS
            AND TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG
            AND EXISTS "${${native_variable}}"))
        message(FATAL_ERROR "${native_variable} requires the image, assembly checks, the LLVM SDK and LDS pilot")
    endif()
endforeach()
set(TL_GFX1250_K1_KN_HHS_ROW0_NATIVE "" CACHE FILEPATH "Pinned gfx1250 K/N HHS row-0 native image")
set(TL_GFX1250_K1_MK_HHS_ROW0_NATIVE "" CACHE FILEPATH "Pinned gfx1250 M/K HHS row-0 native image")
set(TL_GFX1250_K1_MN_HHS_ROW0_NATIVE "" CACHE FILEPATH "Pinned gfx1250 M/N HHS row-0 native image")
set(TL_GFX1250_K1_KK_HHS_ROW0_NATIVE "" CACHE FILEPATH "Pinned gfx1250 K/K HHS row-0 native image")
set(TL_ROCJITSU_GFX1250_CONVERTER "" CACHE FILEPATH "Optional original gfx1250 split-K converter")
set(TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER "" CACHE FILEPATH "Optional pinned gfx1250 row 246 converter")
set(TL_ROCJITSU_GFX1250_ROW30_MAIN "" CACHE FILEPATH "Optional pinned gfx1250 row 30 main code object")
set(TL_ROCJITSU_GFX1250_ROW39_MAIN "" CACHE FILEPATH "Optional pinned gfx1250 row 39 main code object")
set(TL_ROCJITSU_GFX1250_ROW641_MAIN "" CACHE FILEPATH "Optional pinned gfx1250 row 641 main code object")
if(TL_ROCJITSU_GFX1250_RUNNER OR TL_ROCJITSU_GFX1250_CONFIG OR TL_ROCJITSU_GFX1250_CONVERTER
        OR TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER OR TL_ROCJITSU_GFX1250_ROW39_MAIN
        OR TL_ROCJITSU_GFX1250_ROW641_MAIN OR TL_ROCJITSU_GFX1250_ROW30_MAIN)
    if(NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS AND TL_ENABLE_LLVM_ORDINARY
            AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG
            AND EXISTS "${TL_ROCJITSU_GFX1250_RUNNER}" AND EXISTS "${TL_ROCJITSU_GFX1250_CONFIG}"))
        message(FATAL_ERROR "gfx1250 rocJitsu tests require assembly checks, the LLVM SDK and LDS pilot, a runner, and a simulator configuration")
    endif()
    if(TL_ROCJITSU_GFX1250_CONVERTER AND NOT EXISTS "${TL_ROCJITSU_GFX1250_CONVERTER}")
        message(FATAL_ERROR "The gfx1250 conversion code object does not exist")
    endif()
    if(TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER AND NOT EXISTS "${TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER}")
        message(FATAL_ERROR "The gfx1250 row 246 conversion code object does not exist")
    endif()
    if(TL_ROCJITSU_GFX1250_ROW30_MAIN AND NOT EXISTS "${TL_ROCJITSU_GFX1250_ROW30_MAIN}")
        message(FATAL_ERROR "The gfx1250 row 30 main code object does not exist")
    endif()
    if(TL_ROCJITSU_GFX1250_ROW39_MAIN AND NOT EXISTS "${TL_ROCJITSU_GFX1250_ROW39_MAIN}")
        message(FATAL_ERROR "The gfx1250 row 39 main code object does not exist")
    endif()
    if(TL_ROCJITSU_GFX1250_ROW641_MAIN AND
            (NOT EXISTS "${TL_ROCJITSU_GFX1250_ROW641_MAIN}" OR NOT TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER))
        message(FATAL_ERROR "The pinned gfx1250 row 641 main requires its code object and TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER")
    endif()
endif()
option(TL_VERIFY_LLVM_WAIT_PASS_ADAPTER "Verify wait pass substitution with the pinned static ROCm SDK" OFF)
option(TL_ENABLE_HOST_BOLT "Enable the AMDGPU host BOLT benchmarks" OFF)
set(TL_LLVM_REGISTER_SOURCE "" CACHE PATH "Pinned ROCm LLVM source tree for register-analysis overlays")
option(TL_LLVM_REGISTER_TABLES "Benchmark register-table patches together with liveness and intervals" OFF)
option(TL_LLVM_SPARSE_ALIASES "Benchmark sparse alias words alongside the combined register patches" OFF)
option(TL_LLVM_REBUILD_LIVE_INTERVAL "Benchmark locally compiled LLVM LiveInterval.cpp" OFF)
option(TL_LLVM_REBUILD_VALUE_TRACKING "Benchmark locally compiled LLVM ValueTracking.cpp on the live-interval rebuild" OFF)
if(TL_LLVM_REBUILD_VALUE_TRACKING AND NOT TL_LLVM_REBUILD_LIVE_INTERVAL)
    message(FATAL_ERROR "TL_LLVM_REBUILD_VALUE_TRACKING requires TL_LLVM_REBUILD_LIVE_INTERVAL")
endif()
if(TL_LLVM_REBUILD_LIVE_INTERVAL AND NOT TL_LLVM_REGISTER_TABLES)
    message(FATAL_ERROR "TL_LLVM_REBUILD_LIVE_INTERVAL requires TL_LLVM_REGISTER_TABLES")
endif()
if(TL_LLVM_SPARSE_ALIASES AND NOT TL_LLVM_REGISTER_TABLES)
    message(FATAL_ERROR "TL_LLVM_SPARSE_ALIASES requires TL_LLVM_REGISTER_TABLES")
endif()
if(TL_LLVM_REGISTER_TABLES AND NOT TL_LLVM_REGISTER_SOURCE)
    message(FATAL_ERROR "TL_LLVM_REGISTER_TABLES requires TL_LLVM_REGISTER_SOURCE")
endif()
if(TL_LLVM_REGISTER_SOURCE AND NOT TL_ENABLE_HOST_BOLT)
    message(FATAL_ERROR "TL_LLVM_REGISTER_SOURCE requires TL_ENABLE_HOST_BOLT")
endif()
set(TL_STINKYTOFU_WAIT_CHECKER "" CACHE FILEPATH "StinkyTofu waitcnt_check.py for the K0 wide-loop wait audit")
option(TL_ENABLE_LLVM_K0_WIDE_STAGING "Try aligned 64-bit operand staging for LLVM K0" OFF)
if(TL_ENABLE_HOST_BOLT AND
        NOT (TL_VERIFY_LLVM_WAIT_PASS_ADAPTER AND TL_ENABLE_LLVM_K0_WIDE_STAGING
             AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux"
             AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$" AND NOT CMAKE_CROSSCOMPILING))
    message(FATAL_ERROR "Host BOLT requires a native Linux x86-64 build with the wait adapter and wide K0 staging")
endif()
option(TL_LLVM_K0_EARLY_LDS_PUBLISH "Publish the next gfx90a K0 wide tile before computing the current tile" OFF)
option(TL_LLVM_K0_ALTERNATE_LOAD_REGISTERS "Alternate two early-publish loop bodies for gfx90a K0" OFF)
option(TL_LLVM_K0_COMPACT_LDS "Compare K0 with unpadded LDS operands and two compact banks" OFF)
option(TL_LLVM_K0_WIDE_K_TAIL "Use wide loads for complete K blocks before a scalar tail on gfx90a K0" OFF)
if(TL_VERIFY_LLVM_WAIT_PASS_ADAPTER AND
        NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS AND TL_ENABLE_LLVM_ORDINARY
             AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG AND CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    message(FATAL_ERROR "Wait pass verification requires Linux, the static ROCm SDK, and LLVM LDS assembly tests")
endif()
if(TL_STINKYTOFU_WAIT_CHECKER AND
        NOT (TL_VERIFY_LLVM_WAIT_PASS_ADAPTER AND TL_ENABLE_LLVM_K0_WIDE_STAGING
             AND EXISTS "${TL_STINKYTOFU_WAIT_CHECKER}"))
    message(FATAL_ERROR "The StinkyTofu audit requires the wait adapter, wide staging and waitcnt_check.py")
endif()
set(TL_LLVM_BACKEND_OPT_LEVEL 2 CACHE STRING "AMDGPU backend optimization level (1 or 2)")
set_property(CACHE TL_LLVM_BACKEND_OPT_LEVEL PROPERTY STRINGS 1 2)
if(NOT TL_LLVM_BACKEND_OPT_LEVEL MATCHES "^[12]$")
    message(FATAL_ERROR "TL_LLVM_BACKEND_OPT_LEVEL must be 1 or 2")
endif()
set(TL_LLVM_K0_WIDE_OPERAND both CACHE STRING "K0 wide staging operand (both, a, or b)")
set_property(CACHE TL_LLVM_K0_WIDE_OPERAND PROPERTY STRINGS both a b)
if(NOT TL_LLVM_K0_WIDE_OPERAND MATCHES "^(both|a|b)$")
    message(FATAL_ERROR "TL_LLVM_K0_WIDE_OPERAND must be both, a, or b")
endif()
option(TL_LLVM_GFX1250_MASKED_A "Use LLVM masked loads for gfx1250 A edges" OFF)
if(TL_LLVM_GFX1250_MASKED_A AND NOT TL_ENABLE_LLVM_LDS_PILOT)
    message(FATAL_ERROR "gfx1250 masked A requires the LLVM LDS pilot")
endif()
option(TL_LLVM_GFX1250_K0_TRANSPOSE_B "Use LLVM transposing global loads for gfx1250 K0 B" OFF)
if(TL_LLVM_GFX1250_K0_TRANSPOSE_B AND NOT
        (TL_ENABLE_LLVM_K0_WIDE_STAGING AND TL_LLVM_K0_WIDE_OPERAND STREQUAL "both"))
    message(FATAL_ERROR "gfx1250 K0 transposing B loads require both-wide staging")
endif()
option(TL_LLVM_K1_64BIT_TILE_ROUNDING
    "Round grouped K1 extents by adding in 64 bits before dividing by tile size" OFF)
option(TL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING
    "Use full K-block addresses in gfx1250 K0's aligned wide prefetch-2 loop" OFF)
option(TL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B "Read gfx1250 K0 B fragments with transposing LDS loads" OFF)
if(TL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B AND NOT
        (TL_ENABLE_LLVM_K0_WIDE_STAGING AND TL_LLVM_K0_WIDE_OPERAND STREQUAL "both" AND
         NOT TL_LLVM_GFX1250_K0_TRANSPOSE_B))
    message(FATAL_ERROR "gfx1250 K0 LDS transposing reads require both-wide staging and LDS publication")
endif()
if(TL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING AND NOT
        (TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT AND TL_ENABLE_LLVM_K0_WIDE_STAGING
         AND TL_LLVM_K0_WIDE_OPERAND STREQUAL "both" AND NOT TL_LLVM_GFX1250_K0_TRANSPOSE_B
         AND NOT TL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B))
    message(FATAL_ERROR "gfx1250 full-block addressing requires the ordinary LLVM LDS pilot with both-wide staging and scalar LDS reads")
endif()
set(TL_LLVM_GFX1250_K1_STAGING scalar CACHE STRING "Operand staging for gfx1250 K1 with prefetch enabled")
set_property(CACHE TL_LLVM_GFX1250_K1_STAGING PROPERTY STRINGS scalar wide-a wide-b wide wide-transpose wide-lds-transpose)
if(NOT TL_LLVM_GFX1250_K1_STAGING MATCHES "^(scalar|wide-a|wide-b|wide|wide-transpose|wide-lds-transpose)$")
    message(FATAL_ERROR "Unsupported TL_LLVM_GFX1250_K1_STAGING mode")
endif()
if(NOT TL_LLVM_GFX1250_K1_STAGING STREQUAL "scalar" AND
        NOT (TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT))
    message(FATAL_ERROR "gfx1250 K1 staging requires TL_ENABLE_LLVM_ORDINARY and TL_ENABLE_LLVM_LDS_PILOT")
endif()
option(TL_LLVM_GFX1250_K1_COOPERATIVE_A "Share the A panel with the existing B LDS publication for grouped gfx1250" OFF)
if(TL_LLVM_GFX1250_K1_COOPERATIVE_A AND NOT TL_LLVM_GFX1250_K1_STAGING STREQUAL "wide-lds-transpose")
    message(FATAL_ERROR "Cooperative gfx1250 K1 A requires wide-lds-transpose to share B publication")
endif()
set(TL_LLVM_GFX1250_K1_TENSOR_DMA off CACHE STRING "Tensor DMA for the gfx1250 grouped K/N HSS request")
set_property(CACHE TL_LLVM_GFX1250_K1_TENSOR_DMA PROPERTY STRINGS off b-step b-depth ab-depth ab-depth-loop ab-depth-overlap)
if(NOT TL_LLVM_GFX1250_K1_TENSOR_DMA MATCHES "^(off|b-step|b-depth|ab-depth|ab-depth-loop|ab-depth-overlap)$")
    message(FATAL_ERROR "Unsupported TL_LLVM_GFX1250_K1_TENSOR_DMA mode")
endif()
set(TL_LLVM_GFX1250_K1_KK_TENSOR_DMA off CACHE STRING "Tensor DMA for the gfx1250 four-wave grouped K/K HSS request")
set_property(CACHE TL_LLVM_GFX1250_K1_KK_TENSOR_DMA PROPERTY STRINGS off ab-depth-loop ab-depth-overlap)
if(NOT TL_LLVM_GFX1250_K1_KK_TENSOR_DMA MATCHES "^(off|ab-depth-loop|ab-depth-overlap)$")
    message(FATAL_ERROR "Unsupported TL_LLVM_GFX1250_K1_KK_TENSOR_DMA mode")
endif()
option(TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA "Use a single-bank A+B Tensor DMA loop for the pinned gfx1250 K/N and K/K HHS requests" OFF)
option(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K "Zero-fill partial K panels for the pinned gfx1250 K/N HHS Tensor DMA request" OFF)
if(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K AND NOT TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA)
    message(FATAL_ERROR "TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K requires TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA")
endif()
option(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL "Zero-fill partial M/N panels for the pinned gfx1250 K/N HHS Tensor DMA request" OFF)
if(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL AND NOT TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K)
    message(FATAL_ERROR "TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL requires TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K")
endif()
option(TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL "Zero-fill partial M/N/K panels for the pinned gfx1250 K/K HHS Tensor DMA request" OFF)
if(TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL AND NOT TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA)
    message(FATAL_ERROR "TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL requires TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA")
endif()
option(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA
    "Use a single-bank A+B Tensor DMA loop for the pinned gfx1250 M/K and M/N HSS and HHS requests" OFF)
option(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL
    "Zero-fill partial M/N/K panels for the pinned gfx1250 M/K and M/N HHS Tensor DMA requests" OFF)
if(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL AND NOT TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA)
    message(FATAL_ERROR "TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL requires TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA")
endif()
option(TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL
    "Zero-fill partial M/N/K panels for the four pinned gfx1250 32x32 HSS paired Tensor DMA requests" OFF)
if(TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL AND NOT (TL_LLVM_GFX1250_K1_TENSOR_DMA STREQUAL "ab-depth-loop"
    OR TL_LLVM_GFX1250_K1_KK_TENSOR_DMA STREQUAL "ab-depth-loop" OR TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA))
    message(FATAL_ERROR "TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL requires an existing single-bank paired Tensor DMA mode")
endif()
option(TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA
    "Enable single-bank paired Tensor DMA for named gfx1250 ordinary K/N and M/N HSS 256x128 DepthU64 requests" OFF)
if(TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA AND NOT (TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG))
    message(FATAL_ERROR "The gfx1250 ordinary Tensor DMA requests require the LLVM LDS pilot and a pinned LLVM SDK")
endif()
option(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA
    "Use a single-bank A+B Tensor DMA loop for the pinned gfx1250 K/N HSS 256x128 request" OFF)
option(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL
    "Zero-fill partial M/N/K panels for the pinned gfx1250 256x128 K/N HSS paired Tensor DMA request" OFF)
if(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL AND NOT TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA)
    message(FATAL_ERROR "TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL requires TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA")
endif()
option(TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT
    "Use native WMMA output orientation and guarded 128-bit C/D for the pinned gfx1250 K/N HSS 256x128 request" OFF)
if(TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT AND NOT (TL_ENABLE_LLVM_ORDINARY AND TL_LLVM_CONFIG))
    message(FATAL_ERROR "gfx1250 K1 vector output requires the LLVM ordinary generator and pinned LLVM SDK")
endif()
option(TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA
    "Enable the named gfx1250 K/K HSS 256x128 device-alpha comparison" OFF)
if(TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA AND NOT (TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA
        AND TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL AND TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT))
    message(FATAL_ERROR "gfx1250 256x128 K/K device alpha requires paired Tensor DMA, spatial clipping and vector C/D")
endif()
if(NOT TL_LLVM_GFX1250_K1_TENSOR_DMA STREQUAL "off" OR NOT TL_LLVM_GFX1250_K1_KK_TENSOR_DMA STREQUAL "off"
        OR TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA OR TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA
        OR TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA)
    set(tl_gfx1250_k1_tensor_dma ON)
endif()
set(tl_gfx1250_hhs_row0_kn ${TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA})
set(tl_gfx1250_hhs_row0_mk ${TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA})
set(tl_gfx1250_hhs_row0_mn ${TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA})
set(tl_gfx1250_hhs_row0_kk ${TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA})
foreach(layout kn mk mn kk)
    string(TOUPPER "${layout}" upper)
    set(native "${TL_GFX1250_K1_${upper}_HHS_ROW0_NATIVE}")
    if(native AND NOT (BUILD_TESTING AND TL_ENABLE_ASSEMBLY_CHECKS AND tl_gfx1250_hhs_row0_${layout}
            AND TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA AND TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL
            AND EXISTS "${native}"))
        message(FATAL_ERROR "${upper} HHS row-0 native verification requires its DMA and clipping options, assembly checks and existing image")
    endif()
endforeach()
if(tl_gfx1250_k1_tensor_dma AND
        NOT (TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT AND TL_LLVM_CONFIG
             AND TL_LLVM_GFX1250_K1_STAGING STREQUAL "scalar"))
    message(FATAL_ERROR "gfx1250 K1 Tensor DMA requires the LLVM LDS pilot, a pinned LLVM SDK and scalar staging")
endif()
if(TL_ENABLE_LLVM_K0_WIDE_STAGING AND NOT (TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT))
    message(FATAL_ERROR "K0 wide staging requires TL_ENABLE_LLVM_ORDINARY and TL_ENABLE_LLVM_LDS_PILOT")
endif()
if(TL_LLVM_K0_EARLY_LDS_PUBLISH)
    if(NOT TL_ENABLE_LLVM_K0_WIDE_STAGING OR NOT TL_LLVM_K0_WIDE_OPERAND STREQUAL "both")
        message(FATAL_ERROR "Early LDS publication requires both-wide LLVM K0 staging")
    endif()
    set(k0_early_publish_check_args --early-lds-publish)
endif()
if(TL_LLVM_K0_ALTERNATE_LOAD_REGISTERS)
    if(NOT TL_LLVM_K0_EARLY_LDS_PUBLISH)
        message(FATAL_ERROR "Alternating load registers requires early LDS publication")
    endif()
    list(APPEND k0_early_publish_check_args --alternate-load-registers)
endif()
if(TL_LLVM_K0_WIDE_K_TAIL)
    if(NOT TL_ENABLE_LLVM_K0_WIDE_STAGING OR NOT TL_LLVM_K0_WIDE_OPERAND STREQUAL "both")
        message(FATAL_ERROR "Wide K-tail staging requires both-wide LLVM K0 staging")
    endif()
    set(k0_wide_k_tail_check_args --wide-k-tail)
endif()
if(TL_ENABLE_LLVM_LTO AND NOT TL_ENABLE_LLVM_ORDINARY)
    message(FATAL_ERROR "TL_ENABLE_LLVM_LTO requires TL_ENABLE_LLVM_ORDINARY")
endif()

function(add_prototype_executable name source)
    add_executable(${name} ${source})
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
endfunction()

add_library(register-allocation OBJECT register-allocation.cpp)
target_compile_options(register-allocation PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_library(gemm-register-policy SHARED gemm-register-policy.cpp)
target_compile_options(gemm-register-policy PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
configure_file(gfx1100_writer.py gfx1100_writer.py COPYONLY)
add_library(compute-probe-builder OBJECT probe.cpp)
target_compile_options(compute-probe-builder PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_library(ordinary-composition OBJECT ordinary-composition.cpp)
target_compile_options(ordinary-composition PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_library(kernel-generation OBJECT generation.cpp k1-composition.cpp)
target_compile_options(kernel-generation PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
add_prototype_executable(generator main.cpp)
target_link_libraries(generator PRIVATE kernel-generation ordinary-composition compute-probe-builder register-allocation)

if(TL_ENABLE_LLVM_CODEGEN OR TL_ENABLE_LLVM_ORDINARY)
    set(TL_LLVM_CONFIG "" CACHE FILEPATH "llvm-config from the selected LLVM development SDK")
    if(TL_ENABLE_LLVM_LTO AND NOT TL_LLVM_CONFIG)
        message(FATAL_ERROR "Device LTO requires TL_LLVM_CONFIG from the ROCm LLVM SDK")
    endif()
    if(TL_LLVM_CONFIG)
        function(tl_llvm_config output)
            execute_process(COMMAND "${TL_LLVM_CONFIG}" ${ARGN}
                OUTPUT_VARIABLE result OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
            set(${output} "${result}" PARENT_SCOPE)
        endfunction()
        tl_llvm_config(tl_llvm_version --version)
        if(TL_ENABLE_LLVM_ORDINARY AND TL_ENABLE_LLVM_LDS_PILOT)
            tl_llvm_config(tl_llvm_rtti --has-rtti)
        endif()
        if((TL_ROCJITSU_GFX1250_RUNNER OR TL_GFX1250_K0_KN_HSS_ROW0_NATIVE
                OR TL_GFX1250_K0_MN_HSS_ROW0_NATIVE OR TL_GFX1250_K0_MK_HSS_ROW0_NATIVE
                OR TL_GFX1250_K0_KK_HSS_ROW0_NATIVE)
                AND tl_llvm_version VERSION_LESS 22)
            message(FATAL_ERROR "gfx1250 rocJitsu and ordinary row-0 native tests require the ROCm LLVM 22 SDK")
        endif()
        if(TL_GFX1250_EQUALITY_CATALOG AND tl_llvm_version VERSION_LESS 22)
            message(FATAL_ERROR "The gfx1250 Equality test requires the ROCm LLVM 22 SDK")
        endif()
        tl_llvm_config(TL_LLVM_INCLUDE_DIR --includedir)
        if(tl_gfx1250_k1_tensor_dma OR TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA)
            file(STRINGS "${TL_LLVM_INCLUDE_DIR}/llvm/IR/IntrinsicsAMDGPU.h" tl_tensor_load
                 REGEX "amdgcn_tensor_load_to_lds_d2,")
            file(STRINGS "${TL_LLVM_INCLUDE_DIR}/llvm/IR/IntrinsicsAMDGPU.h" tl_tensor_wait
                 REGEX "amdgcn_s_wait_tensorcnt,")
            if(tl_llvm_version VERSION_LESS 22 OR NOT tl_tensor_load OR NOT tl_tensor_wait)
                message(FATAL_ERROR "gfx1250 Tensor DMA requires the ROCm LLVM 22 Tensor DMA intrinsics")
            endif()
        endif()
        tl_llvm_config(tl_llvm_library_dir --libdir)
        set(tl_llvm_components_to_link amdgpu passes)
        if(TL_ENABLE_LLVM_LTO)
            if(tl_llvm_version VERSION_LESS 22)
                message(FATAL_ERROR "Device LTO requires the ROCm LLVM 22 or newer SDK")
            endif()
            tl_llvm_config(tl_llvm_bindir --bindir)
            find_program(TL_LLVM_DEVICE_CLANG NAMES amdclang++ clang++
                PATHS "${tl_llvm_bindir}" NO_DEFAULT_PATH)
            find_program(TL_LLVM_DEVICE_CLANG NAMES amdclang++ clang++
                REQUIRED)
            execute_process(COMMAND "${TL_LLVM_DEVICE_CLANG}" --version
                OUTPUT_VARIABLE tl_device_clang_version COMMAND_ERROR_IS_FATAL ANY)
            string(REGEX MATCH "[0-9]+\.[0-9]+\.[0-9]+" tl_sdk_number "${tl_llvm_version}")
            string(REGEX MATCH "clang version ([0-9]+\.[0-9]+\.[0-9]+)" ignored "${tl_device_clang_version}")
            if(NOT CMAKE_MATCH_1 STREQUAL tl_sdk_number)
                message(FATAL_ERROR "TL_LLVM_DEVICE_CLANG must match the LLVM SDK version ${tl_sdk_number}")
            endif()
            list(APPEND tl_llvm_components_to_link lto)
        endif()
        tl_llvm_config(tl_llvm_components --link-static --libnames ${tl_llvm_components_to_link})
        separate_arguments(tl_llvm_libraries NATIVE_COMMAND "${tl_llvm_components}")
        list(TRANSFORM tl_llvm_libraries PREPEND "${tl_llvm_library_dir}/")
        tl_llvm_config(tl_llvm_dependencies --link-static --system-libs ${tl_llvm_components_to_link})
        separate_arguments(tl_llvm_system_libraries NATIVE_COMMAND "${tl_llvm_dependencies}")
        list(APPEND tl_llvm_libraries ${tl_llvm_system_libraries})
    else()
        find_path(TL_LLVM_INCLUDE_DIR llvm/Target/TargetMachine.h HINTS /usr/lib/llvm-20/include REQUIRED)
        find_library(TL_LLVM_LIBRARY NAMES LLVM-20 LLVM HINTS /usr/lib/llvm-20/lib REQUIRED)
        set(tl_llvm_libraries "${TL_LLVM_LIBRARY}")
    endif()
    add_library(llvm-amdgpu STATIC llvm-amdgpu.cpp)
    target_include_directories(llvm-amdgpu SYSTEM PUBLIC "${TL_LLVM_INCLUDE_DIR}")
    target_compile_options(llvm-amdgpu PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
    target_link_libraries(llvm-amdgpu PUBLIC ${tl_llvm_libraries})
endif()

if(TL_ENABLE_LLVM_CODEGEN)
    add_library(llvm-split-count STATIC llvm-split-count.cpp)
    target_compile_options(llvm-split-count PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
    target_link_libraries(llvm-split-count PRIVATE llvm-amdgpu)
    target_compile_definitions(kernel-generation PRIVATE TL_ENABLE_LLVM_CODEGEN)
    target_link_libraries(kernel-generation PUBLIC llvm-split-count)
endif()

if(TL_ENABLE_LLVM_ORDINARY)
    add_library(llvm-ordinary STATIC generation.cpp llvm-ordinary.cpp llvm-ordinary-abi.cpp
        llvm-ordinary-traversal.cpp llvm-ordinary-reduction.cpp llvm-ordinary-output.cpp
        llvm-output-conversion.cpp
        llvm-k0-routing.cpp llvm-k0-workspace.cpp)
    set(llvm_backend_opt Default)
    if(TL_LLVM_BACKEND_OPT_LEVEL STREQUAL "1")
        set(llvm_backend_opt Less)
    endif()
    target_compile_definitions(llvm-ordinary PRIVATE TL_ENABLE_LLVM_ORDINARY
        "TL_LLVM_BACKEND_OPT=${llvm_backend_opt}")
    if(TL_ENABLE_LLVM_LDS_PILOT)
        target_sources(llvm-ordinary PRIVATE llvm-lds-reduction.cpp)
        target_compile_definitions(llvm-ordinary PRIVATE TL_ENABLE_LLVM_LDS_PILOT)
        if(TL_LLVM_K0_EARLY_LDS_PUBLISH)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_K0_EARLY_LDS_PUBLISH)
        endif()
        if(TL_LLVM_K0_COMPACT_LDS)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_K0_COMPACT_LDS)
        endif()
        if(TL_LLVM_K0_WIDE_K_TAIL)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_K0_WIDE_K_TAIL)
        endif()
        if(TL_LLVM_K0_ALTERNATE_LOAD_REGISTERS)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_K0_ALTERNATE_LOAD_REGISTERS)
        endif()
        if(NOT tl_llvm_rtti STREQUAL "YES")
            # LLVM's cloning map uses CallbackVH. Match the no-RTTI SDK ABI when needed.
            set_property(SOURCE llvm-lds-reduction.cpp APPEND PROPERTY COMPILE_OPTIONS -fno-rtti)
        endif()
        if(TL_LLVM_GFX1250_MASKED_A)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_MASKED_A)
        endif()
        if(TL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING)
        endif()
        if(TL_LLVM_GFX1250_K0_TRANSPOSE_B)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K0_TRANSPOSE_B)
        endif()
        if(TL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B)
        endif()
        set(k0_staging_mode scalar)
        if(TL_ENABLE_LLVM_K0_WIDE_STAGING)
            set(k0_staging_mode wide)
            if(NOT TL_LLVM_K0_WIDE_OPERAND STREQUAL "both")
                set(k0_staging_mode "wide_${TL_LLVM_K0_WIDE_OPERAND}")
            endif()
        endif()
        string(REPLACE "-" "_" k1_staging_mode "${TL_LLVM_GFX1250_K1_STAGING}")
        target_compile_definitions(llvm-ordinary PRIVATE "TL_LLVM_K0_STAGING_MODE=${k0_staging_mode}"
            "TL_LLVM_GFX1250_K1_STAGING_MODE=${k1_staging_mode}")
        if(TL_LLVM_GFX1250_K1_COOPERATIVE_A)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_COOPERATIVE_A)
        endif()
        if(NOT TL_LLVM_GFX1250_K1_TENSOR_DMA STREQUAL "off")
            string(REPLACE "-" "_" k1_tensor_dma_mode "${TL_LLVM_GFX1250_K1_TENSOR_DMA}")
            target_compile_definitions(llvm-ordinary PRIVATE "TL_LLVM_GFX1250_K1_TENSOR_DMA_MODE=${k1_tensor_dma_mode}")
        endif()
        if(NOT TL_LLVM_GFX1250_K1_KK_TENSOR_DMA STREQUAL "off")
            string(REPLACE "-" "_" k1_kk_tensor_dma_mode "${TL_LLVM_GFX1250_K1_KK_TENSOR_DMA}")
            target_compile_definitions(llvm-ordinary PRIVATE "TL_LLVM_GFX1250_K1_KK_TENSOR_DMA_MODE=${k1_kk_tensor_dma_mode}")
        endif()
        if(TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA)
        endif()
        if(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K)
        endif()
        if(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL)
        endif()
        if(TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL)
        endif()
        if(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA)
        endif()
        if(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL)
        endif()
        if(TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL)
        endif()
        if(TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA)
        endif()
        if(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA)
        endif()
        if(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL)
        endif()
        if(TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT)
        endif()
        if(TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA)
            target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA)
        endif()
    endif()
    if(TL_LLVM_K1_64BIT_TILE_ROUNDING)
        target_compile_definitions(llvm-ordinary PRIVATE TL_LLVM_K1_64BIT_TILE_ROUNDING)
    endif()
    target_compile_options(llvm-ordinary PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
    target_link_libraries(llvm-ordinary PUBLIC llvm-amdgpu)
    add_prototype_executable(generator-llvm-ordinary main.cpp)
    target_compile_definitions(generator-llvm-ordinary PRIVATE TL_ENABLE_LLVM_ORDINARY)
    target_link_libraries(generator-llvm-ordinary PRIVATE llvm-ordinary)
    if(TL_ENABLE_LLVM_LTO)
        set(tile_count_cpp "${CMAKE_CURRENT_SOURCE_DIR}/app/device-tile-count.cpp")
        set(embed_bitcode "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-bitcode.cmake")
        set(tile_count_targets gfx950)
        if(TL_ENABLE_LLVM_LDS_PILOT)
            list(APPEND tile_count_targets gfx90a gfx942 gfx1250)
        endif()
        foreach(processor IN LISTS tile_count_targets)
            set(tile_count_bc "${CMAKE_CURRENT_BINARY_DIR}/tile-count-${processor}.bc")
            set(tile_count_header "${CMAKE_CURRENT_BINARY_DIR}/tile-count-${processor}-bitcode.hpp")
            add_custom_command(OUTPUT "${tile_count_header}"
                BYPRODUCTS "${tile_count_bc}"
                COMMAND "${TL_LLVM_DEVICE_CLANG}" --target=amdgcn-amd-amdhsa "-mcpu=${processor}"
                    -nogpulib -O2 -flto=full -fvisibility=hidden -c "${tile_count_cpp}" -o "${tile_count_bc}"
                COMMAND "${CMAKE_COMMAND}" "-DINPUT=${tile_count_bc}" "-DOUTPUT=${tile_count_header}"
                    "-DBITCODE_NAME=tile_count_${processor}_bitcode" -P "${embed_bitcode}"
                DEPENDS "${tile_count_cpp}" "${embed_bitcode}" "${TL_LLVM_DEVICE_CLANG}"
                VERBATIM)
            target_sources(llvm-ordinary PRIVATE "${tile_count_header}")
        endforeach()
        target_sources(llvm-ordinary PRIVATE llvm-amdgpu-lto.cpp)
        target_include_directories(llvm-ordinary PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_compile_definitions(llvm-ordinary PRIVATE TL_ENABLE_LLVM_LTO)
    endif()
    if(TL_ENABLE_LLVM_LDS_PILOT)
        add_library(llvm-k0-yaml STATIC app/k0-yaml.cpp)
        target_compile_options(llvm-k0-yaml PRIVATE -Wall -Wextra -Werror -O1 -UNDEBUG)
        target_link_libraries(llvm-k0-yaml PUBLIC llvm-ordinary)
        target_compile_definitions(generator-llvm-ordinary PRIVATE TL_ENABLE_LLVM_LDS_PILOT)
        target_link_libraries(generator-llvm-ordinary PRIVATE llvm-k0-yaml)
    endif()
endif()

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(fixture_dir "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    set(llvm_split_count_check_args)
    if(TL_ENABLE_LLVM_CODEGEN)
        set(llvm_split_count_check_args --llvm-split-count)
        add_test(NAME llvm-split-count COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_split_count.py"
            --program "$<TARGET_FILE:generator>" --reference "${fixture_dir}/k0.s")
        set_tests_properties(llvm-split-count PROPERTIES LABELS "integration;cpu")
    endif()
    add_test(NAME k0-span-map COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check-k0-span-map.py"
        "${fixture_dir}/k0-span-map.json" "${fixture_dir}/k0-owner-checks.json")
    set_tests_properties(k0-span-map PROPERTIES LABELS integration)

    foreach(test IN ITEMS argument-test compute-test output-test routing-test host-argument-test)
        set(source "${test}.cpp")
        if(test STREQUAL "argument-test")
            set(source test.cpp)
        endif()
        add_prototype_executable(${test} "${source}")
        add_test(NAME ${test} COMMAND ${test})
        set_tests_properties(${test} PROPERTIES LABELS unit)
    endforeach()

    add_prototype_executable(k0-pointer-array-input-test bench/k0-pointer-array-input-test.cpp)
    add_test(NAME k0-pointer-array-inputs COMMAND k0-pointer-array-input-test)
    set_tests_properties(k0-pointer-array-inputs PROPERTIES LABELS unit)

    add_prototype_executable(k0-split-workspace-test bench/k0-split-workspace-test.cpp)
    add_test(NAME k0-split-workspace-fixtures COMMAND k0-split-workspace-test)
    set_tests_properties(k0-split-workspace-fixtures PROPERTIES LABELS unit)

    add_prototype_executable(k1-bench-input-test bench/k1-bench-input-test.cpp)
    add_test(NAME k1-bench-inputs COMMAND k1-bench-input-test)
    set_tests_properties(k1-bench-inputs PROPERTIES LABELS unit)

    add_prototype_executable(probe-branch-test probe-branch-test.cpp)
    target_link_libraries(probe-branch-test PRIVATE compute-probe-builder register-allocation)
    add_test(NAME probe-branch-test COMMAND probe-branch-test)
    set_tests_properties(probe-branch-test PROPERTIES LABELS unit)

    add_prototype_executable(register-allocation-test register-allocation-test.cpp)
    target_link_libraries(register-allocation-test PRIVATE compute-probe-builder register-allocation)
    add_test(NAME register-allocation-test COMMAND register-allocation-test)
    set_tests_properties(register-allocation-test PROPERTIES LABELS unit)

    add_prototype_executable(gemm-register-budget-test gemm-register-budget-test.cpp)
    target_link_libraries(gemm-register-budget-test PRIVATE register-allocation)
    add_test(NAME gemm-register-budget-test COMMAND gemm-register-budget-test)
    set_tests_properties(gemm-register-budget-test PROPERTIES LABELS unit)

    set(TL_K0_REFERENCE_ASSEMBLY "${fixture_dir}/k0.s")
    add_prototype_executable(external-record-fixture external-record-fixture.cpp)
    add_test(NAME k0-argument-reference COMMAND external-record-fixture "${TL_K0_REFERENCE_ASSEMBLY}")
    set_tests_properties(k0-argument-reference PROPERTIES LABELS integration)

    foreach(probe IN ITEMS descriptor-test batch-test mfma activations fragments)
        add_prototype_executable(${probe} "${probe}.cpp")
    endforeach()

    function(add_probe_check name target mode)
        set(output_dir "${CMAKE_CURRENT_BINARY_DIR}/probes/${name}")
        set(probe_args
            "-DPROGRAM=$<TARGET_FILE:${target}>"
            "-DMODE=${mode}"
            "-DOUTPUT_DIR=${output_dir}"
            "-DFIXTURE_DIR=${fixture_dir}")
        add_test(NAME ${name}-generate COMMAND "${CMAKE_COMMAND}"
            ${probe_args} -P "${CMAKE_CURRENT_SOURCE_DIR}/check-probe.cmake")
        set_tests_properties(${name}-generate PROPERTIES LABELS "integration;generation"
            FIXTURES_SETUP ${name}-assembly-source)

        add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}"
            ${probe_args} -DASSEMBLE=ON "-DLLVM_MC=${TL_LLVM_MC}" "-DLLVM_READOBJ=${TL_LLVM_READOBJ}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/check-probe.cmake")
        set_tests_properties(${name} PROPERTIES LABELS "integration;cpu-assembly"
            FIXTURES_REQUIRED ${name}-assembly-source
            FIXTURES_SETUP sibling-probe-objects
            SKIP_REGULAR_EXPRESSION "CPU assembly disabled by configuration")
    endfunction()

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        find_program(TL_LLVM_MC NAMES llvm-mc HINTS /opt/rocm/lib/llvm/bin REQUIRED)
        find_program(TL_LLVM_READOBJ NAMES llvm-readobj HINTS /opt/rocm/lib/llvm/bin REQUIRED)
        if(NOT EXISTS "${TL_LLVM_MC}" OR NOT EXISTS "${TL_LLVM_READOBJ}")
            message(FATAL_ERROR "CPU assembly checks require existing llvm-mc and llvm-readobj paths")
        endif()
    else()
        set(TL_LLVM_MC "")
        set(TL_LLVM_READOBJ "")
    endif()
    if(TL_ENABLE_LLVM_ORDINARY)
        if(TL_ENABLE_LLVM_K0_WIDE_STAGING)
            set(k0_wide_staging_check_args --k0-wide-staging --k0-wide-operand "${TL_LLVM_K0_WIDE_OPERAND}")
        endif()
        set(TL_LLVM_ORDINARY_MC "" CACHE FILEPATH "llvm-mc for the LLVM candidate's object checks")
        set(TL_LLVM_ORDINARY_READOBJ "" CACHE FILEPATH "llvm-readobj for the LLVM candidate's object checks")
        if(NOT TL_LLVM_ORDINARY_MC)
            set(TL_LLVM_ORDINARY_MC "${TL_LLVM_MC}")
        endif()
        if(NOT TL_LLVM_ORDINARY_READOBJ)
            set(TL_LLVM_ORDINARY_READOBJ "${TL_LLVM_READOBJ}")
        endif()
        add_prototype_executable(llvm-ordinary-model llvm-ordinary-model.cpp)
        target_link_libraries(llvm-ordinary-model PRIVATE llvm-ordinary)
        if(TL_ENABLE_LLVM_LDS_PILOT)
            target_compile_definitions(llvm-ordinary-model PRIVATE TL_ENABLE_LLVM_LDS_PILOT)
            add_prototype_executable(llvm-k0-yaml-probe app/k0-yaml-probe.cpp)
            target_link_libraries(llvm-k0-yaml-probe PRIVATE llvm-ordinary llvm-k0-yaml)
            set(lds_pilot_check_args --lds-pilot)
        endif()
        get_filename_component(llvm_tool_dir "${TL_LLVM_ORDINARY_MC}" DIRECTORY)
        find_program(TL_LLVM_LLC NAMES llc HINTS "${llvm_tool_dir}" /usr/lib/llvm-20/bin REQUIRED)
        find_program(TL_HOST_LINKER NAMES ld REQUIRED)
        add_prototype_executable(llvm-k0-routing-test llvm-k0-routing-test.cpp)
        target_link_libraries(llvm-k0-routing-test PRIVATE llvm-ordinary)
        add_test(NAME llvm-k0-routing COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_routing.py"
            --program "$<TARGET_FILE:llvm-k0-routing-test>" --llc "${TL_LLVM_LLC}"
            --linker "${TL_HOST_LINKER}")
        set_tests_properties(llvm-k0-routing PROPERTIES LABELS "integration;cpu")
        add_test(NAME llvm-ordinary-model COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_ordinary_model.py" ${lds_pilot_check_args}
            ${k0_wide_staging_check_args}
            --program "$<TARGET_FILE:llvm-ordinary-model>" --llc "${TL_LLVM_LLC}"
            --linker "${TL_HOST_LINKER}")
        set_tests_properties(llvm-ordinary-model PROPERTIES LABELS "integration;cpu")
        if(TL_ENABLE_LLVM_LDS_PILOT)
            if(NOT TL_ENABLE_LLVM_LTO)
                set(replay_pipeline_args --per-module)
            endif()
            find_package(Threads REQUIRED)
            add_library(llvm-k0-replay-runtime OBJECT tests/llvm-k0-replay-runtime.cpp)
            set_target_properties(llvm-k0-replay-runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)
            target_compile_options(llvm-k0-replay-runtime PRIVATE -Wall -Wextra -Werror -O2)
            target_link_libraries(llvm-k0-replay-runtime PRIVATE Threads::Threads)
            add_test(NAME llvm-k0-linked-replay COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py"
                ${replay_pipeline_args} ${k0_wide_staging_check_args}
                --program "$<TARGET_FILE:llvm-ordinary-model>"
                --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
            add_test(NAME llvm-k1-linked-replay COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py" --k1
                ${replay_pipeline_args}
                --program "$<TARGET_FILE:llvm-ordinary-model>"
                --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
            add_test(NAME llvm-k0-gfx90a-linked-replay COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py" --target gfx90a
                ${replay_pipeline_args} ${k0_wide_staging_check_args} ${k0_early_publish_check_args}
                ${k0_wide_k_tail_check_args}
                --program "$<TARGET_FILE:llvm-ordinary-model>"
                --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
            foreach(target gfx90a gfx942)
                add_test(NAME llvm-k1-${target}-linked-replay COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py" --k1 --target ${target}
                    ${replay_pipeline_args}
                    --program "$<TARGET_FILE:llvm-ordinary-model>"
                    --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                    --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
            endforeach()
            foreach(target gfx950 gfx90a)
                foreach(kernel k0 k1)
                    set(grouped_replay_arg)
                    if(kernel STREQUAL "k1")
                        set(grouped_replay_arg --k1)
                    endif()
                    foreach(epilogue bf16-bias f16-cd f16-cd-bf16-bias bf16-ab
                            f16-cd-bf16-bias-bf16-ab bf16-cd-bf16-ab)
                        set(epilogue_args --${epilogue})
                        if(epilogue STREQUAL "f16-cd-bf16-bias")
                            set(epilogue_args --f16-cd --bf16-bias)
                        elseif(epilogue STREQUAL "f16-cd-bf16-bias-bf16-ab")
                            set(epilogue_args --f16-cd --bf16-bias --bf16-ab)
                        elseif(epilogue STREQUAL "bf16-cd-bf16-ab")
                            set(epilogue_args --bf16-cd --bf16-ab)
                        endif()
                        set(replay_name llvm-${kernel}-${target}-${epilogue}-linked-replay)
                        add_test(NAME ${replay_name} COMMAND "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py"
                            --target ${target} ${epilogue_args} ${grouped_replay_arg} ${replay_pipeline_args}
                            --program "$<TARGET_FILE:llvm-ordinary-model>"
                            --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                            --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
                        set_tests_properties(${replay_name} PROPERTIES LABELS "integration;cpu"
                            RUN_SERIAL TRUE TIMEOUT 180)
                    endforeach()
                endforeach()
            endforeach()
            add_test(NAME llvm-k0-gfx942-bbs-prefetch2-linked-replay COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py"
                --target gfx942 --bf16-ab --bf16-cd --prefetch 2 ${replay_pipeline_args}
                --program "$<TARGET_FILE:llvm-ordinary-model>"
                --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
            set_tests_properties(llvm-k0-gfx942-bbs-prefetch2-linked-replay PROPERTIES
                LABELS "integration;cpu" RUN_SERIAL TRUE TIMEOUT 180)
            foreach(matrix_k 16 32)
                foreach(prefetch RANGE 0 2)
                    set(replay_name llvm-k0-gfx950-mfma${matrix_k}-depth64-pgr${prefetch}-linked-replay)
                    add_test(NAME ${replay_name} COMMAND "${Python3_EXECUTABLE}" -B
                        "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py"
                        --depth64 --prefetch ${prefetch} --matrix-k ${matrix_k} ${replay_pipeline_args}
                        --program "$<TARGET_FILE:llvm-ordinary-model>"
                        --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                        --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
                    set_tests_properties(${replay_name} PROPERTIES LABELS "integration;cpu"
                        RUN_SERIAL TRUE TIMEOUT 180)
                endforeach()
            endforeach()
            foreach(depth 32 64)
                set(depth_args)
                if(depth EQUAL 64)
                    set(depth_args --depth64)
                endif()
                foreach(prefetch RANGE 0 2)
                    foreach(cd_format f32 bf16)
                        set(cd_args)
                        if(cd_format STREQUAL "bf16")
                            set(cd_args --bf16-cd)
                        endif()
                        set(replay_name llvm-k0-gfx950-bf16-mfma32-depth${depth}-pgr${prefetch}-${cd_format}-linked-replay)
                        add_test(NAME ${replay_name} COMMAND "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py"
                            --bf16-ab --matrix-k 32 --prefetch ${prefetch}
                            ${depth_args} ${cd_args} ${replay_pipeline_args}
                            --program "$<TARGET_FILE:llvm-ordinary-model>"
                            --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                            --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
                        set_tests_properties(${replay_name} PROPERTIES LABELS "integration;cpu"
                            RUN_SERIAL TRUE TIMEOUT 180)
                    endforeach()
                endforeach()
            endforeach()
            add_test(NAME llvm-k0-gfx950-bbs-catalog-depth64-linked-replay COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py"
                --bf16-ab --bf16-cd --bf16-bias --b-k --matrix-k 32 --depth64 --prefetch 2 ${replay_pipeline_args}
                --program "$<TARGET_FILE:llvm-ordinary-model>"
                --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
            set_tests_properties(llvm-k0-gfx950-bbs-catalog-depth64-linked-replay PROPERTIES
                LABELS "integration;cpu" RUN_SERIAL TRUE TIMEOUT 180)
            set(replay_geometries 32x64 32x64-256 32x64-256-mfma32 32x64-256-mfma32-transpose
                64x32-256-mfma32 64x64-256-mfma32 64x64-256-mfma32-transpose)
            if(TL_ENABLE_LLVM_K0_WIDE_STAGING)
                list(APPEND replay_geometries 32x64-256-mfma32-guarded 32x64-256-mfma32-separate)
            endif()
            if(TL_ENABLE_LLVM_K0_WIDE_STAGING AND TL_LLVM_K0_WIDE_OPERAND STREQUAL "both")
                list(APPEND replay_geometries 64x64-256-mfma32-direct128-p0 64x64-256-mfma32-direct128-p2
                    64x64-256-mfma32-interleaved128-p1 64x64-256-mfma32-interleaved128-p2
                    64x64-256-mfma32-direct128-separate-p1)
            endif()
            foreach(geometry IN LISTS replay_geometries)
                add_test(NAME llvm-k0-${geometry}-linked-replay COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_linked_kernel.py" --k0-${geometry}
                    ${replay_pipeline_args}
                    --program "$<TARGET_FILE:llvm-ordinary-model>"
                    --runtime "$<TARGET_OBJECTS:llvm-k0-replay-runtime>"
                    --llc "${TL_LLVM_LLC}" --linker "${TL_HOST_LINKER}")
                set_tests_properties(llvm-k0-${geometry}-linked-replay PROPERTIES LABELS "integration;cpu"
                    RUN_SERIAL TRUE TIMEOUT 180)
            endforeach()
            set_tests_properties(llvm-k0-linked-replay llvm-k1-linked-replay
                llvm-k0-gfx90a-linked-replay llvm-k1-gfx90a-linked-replay llvm-k1-gfx942-linked-replay
                PROPERTIES LABELS "integration;cpu" RUN_SERIAL TRUE TIMEOUT 180)
        endif()
        if(TL_VERIFY_LLVM_WAIT_PASS_ADAPTER)
            if(TL_ENABLE_LLVM_K0_WIDE_STAGING)
                set(wait_mode_args --native)
            endif()
            if(TL_STINKYTOFU_WAIT_CHECKER)
                set(wait_checker_args --checker "${TL_STINKYTOFU_WAIT_CHECKER}")
            endif()
            set_source_files_properties(tests/llvm-k0-wait-pass-through.cpp
                PROPERTIES COMPILE_OPTIONS -fno-rtti)
            # Compile the normal entry point again and replace the wait-pass factory at link time.
            function(tl_add_wait_adapter name)
                add_prototype_executable(${name} main.cpp)
                target_sources(${name} PRIVATE tests/llvm-k0-wait-pass-through.cpp)
                target_compile_definitions(${name} PRIVATE TL_ENABLE_LLVM_ORDINARY TL_ENABLE_LLVM_LDS_PILOT)
                target_link_libraries(${name} PRIVATE llvm-ordinary llvm-k0-yaml)
                target_link_options(${name} PRIVATE "LINKER:--wrap=_ZN4llvm26createSIInsertWaitcntsPassEv")
                if(TL_ENABLE_HOST_BOLT)
                    target_link_options(${name} PRIVATE "LINKER:--emit-relocs")
                endif()
            endfunction()
            tl_add_wait_adapter(generator-llvm-wait-pass-through)
            add_test(NAME llvm-k0-wait-pass-through COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_wait_pass_through.py"
                --stock "$<TARGET_FILE:generator-llvm-ordinary>"
                --adapter "$<TARGET_FILE:generator-llvm-wait-pass-through>" ${wait_mode_args} ${wait_checker_args}
                --reference "${fixture_dir}/k0.s"
                --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
            add_test(NAME llvm-k1-wait-pass-through COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_wait_pass_through.py" --k1 --native
                --stock "$<TARGET_FILE:generator-llvm-ordinary>"
                --adapter "$<TARGET_FILE:generator-llvm-wait-pass-through>"
                --reference "${fixture_dir}/k1/kernel.s"
                --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
            set_tests_properties(llvm-k0-wait-pass-through llvm-k1-wait-pass-through
                PROPERTIES LABELS "integration;cpu-assembly")
            if(TL_LLVM_REGISTER_SOURCE)
                include(cmake/register-analysis.cmake)
            endif()
            if(TL_ENABLE_HOST_BOLT)
                if(NOT TL_ENABLE_LLVM_LTO)
                    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bolt-lto-off-$<CONFIG>.txt"
                        CONTENT "${CMAKE_CURRENT_SOURCE_DIR}\n$<TARGET_FILE:generator-llvm-ordinary>\n$<TARGET_FILE:generator-llvm-wait-pass-through>\n")
                else()
                    include(cmake/host-bolt.cmake)
                endif()
            endif()
        endif()
        if(TL_ENABLE_ASSEMBLY_CHECKS)
            add_test(NAME llvm-ordinary-kernel COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_ordinary_kernel.py"
                --program "$<TARGET_FILE:generator-llvm-ordinary>"
                --reference "${fixture_dir}/k0.s" --control-reference "${fixture_dir}/k0-16x16.s"
                --k1-reference "${fixture_dir}/k1/kernel.s"
                --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}"
                ${lds_pilot_check_args} ${k0_wide_staging_check_args})
            set_tests_properties(llvm-ordinary-kernel PROPERTIES LABELS "integration;cpu-assembly")
            if(TL_ENABLE_LLVM_LDS_PILOT)
                add_test(NAME llvm-k0-yaml-prefetch COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_yaml_prefetch.py"
                    ${k0_wide_staging_check_args}
                    --backend-opt-level "${TL_LLVM_BACKEND_OPT_LEVEL}"
                    --probe "$<TARGET_FILE:llvm-k0-yaml-probe>"
                    --program "$<TARGET_FILE:generator-llvm-ordinary>"
                    --reference "${fixture_dir}/k0.s"
                    --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                if(TL_ROCJITSU_GFX90A_RUNNER)
                    find_program(TL_LLVM_GFX90A_LLD NAMES ld.lld HINTS "${llvm_tool_dir}"
                        NO_DEFAULT_PATH REQUIRED)
                    set(gfx90a_replay_args
                        --rocjitsu-runner "${TL_ROCJITSU_GFX90A_RUNNER}"
                        --rocjitsu-config "${TL_ROCJITSU_GFX90A_CONFIG}" --ld-lld "${TL_LLVM_GFX90A_LLD}")
                endif()
                add_test(NAME llvm-k0-gfx90a-kernel COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_yaml_prefetch.py" --target gfx90a
                    ${k0_early_publish_check_args} ${k0_wide_staging_check_args} ${gfx90a_replay_args}
                    --program "$<TARGET_FILE:generator-llvm-ordinary>" --reference "${fixture_dir}/k0.s"
                    --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                foreach(target gfx90a gfx942)
                    add_test(NAME llvm-k1-${target}-kernel COMMAND "${Python3_EXECUTABLE}" -B
                        "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k0_yaml_prefetch.py" --k1 --target ${target}
                        --program "$<TARGET_FILE:generator-llvm-ordinary>" --reference "${fixture_dir}/k1/kernel.s"
                        --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                endforeach()
                foreach(target gfx90a gfx942)
                    unset(grouped_replay_args)
                    if(target STREQUAL "gfx90a")
                        set(grouped_replay_args ${gfx90a_replay_args})
                    endif()
                    add_test(NAME llvm-k1-${target}-catalog COMMAND "${Python3_EXECUTABLE}" -B
                        "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k1_yaml.py" --target ${target} ${grouped_replay_args}
                        --program "$<TARGET_FILE:generator-llvm-ordinary>" --reference "${fixture_dir}/k1/kernel.s"
                        --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                endforeach()
                add_test(NAME llvm-k1-grouped-mfma32 COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k1_yaml.py" --grouped-mfma32
                    --program "$<TARGET_FILE:generator-llvm-ordinary>" --reference "${fixture_dir}/k1/kernel.s"
                    --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                set(grouped_fp8_test "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_k1_yaml.py"
                    --program "$<TARGET_FILE:generator-llvm-ordinary>" --reference "${fixture_dir}/k1/kernel.s"
                    --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                add_test(NAME llvm-k1-gfx942-grouped-fp8 COMMAND ${grouped_fp8_test} --grouped-fp8)
                add_test(NAME llvm-k1-gfx942-grouped-fp8-a COMMAND ${grouped_fp8_test} --grouped-fp8-a)
                foreach(side a b)
                    set(fp8_mn_test llvm-k1-gfx942-grouped-fp8-16x16-mn-${side})
                    add_test(NAME ${fp8_mn_test} COMMAND ${grouped_fp8_test} --grouped-fp8-16x16-mn ${side})
                    set_tests_properties(${fp8_mn_test} PROPERTIES LABELS "integration;cpu-assembly")
                    foreach(depth 64 128)
                        set(fp8_test ${fp8_mn_test}-depth${depth})
                        add_test(NAME ${fp8_test} COMMAND ${grouped_fp8_test}
                            --grouped-fp8-16x16-mn ${side} --fp8-depth ${depth})
                        set_tests_properties(${fp8_test} PROPERTIES LABELS "integration;cpu-assembly")
                    endforeach()
                    set(fp8_16x64_test llvm-k1-gfx942-grouped-fp8-16x64-${side})
                    add_test(NAME ${fp8_16x64_test} COMMAND ${grouped_fp8_test} --grouped-fp8-16x64 ${side})
                    set_tests_properties(${fp8_16x64_test} PROPERTIES LABELS "integration;cpu-assembly")
                    add_test(NAME ${fp8_16x64_test}-depth32 COMMAND ${grouped_fp8_test}
                        --grouped-fp8-16x64 ${side} --fp8-depth 32)
                    set_tests_properties(${fp8_16x64_test}-depth32 PROPERTIES LABELS "integration;cpu-assembly")
                    add_test(NAME llvm-k1-gfx942-grouped-fp8-64x16-${side}
                        COMMAND ${grouped_fp8_test} --grouped-fp8-64x16 ${side})
                    foreach(depth 32 128)
                        set(fp8_test llvm-k1-gfx942-grouped-fp8-64x16-${side}-depth${depth})
                        add_test(NAME ${fp8_test} COMMAND ${grouped_fp8_test}
                            --grouped-fp8-64x16 ${side} --fp8-depth ${depth})
                        set_tests_properties(${fp8_test} PROPERTIES LABELS "integration;cpu-assembly")
                    endforeach()
                endforeach()
                if(TL_ROCJITSU_GFX942_RUNNER)
                    find_program(TL_LLVM_GFX942_LLD NAMES ld.lld HINTS "${llvm_tool_dir}"
                        NO_DEFAULT_PATH REQUIRED)
                    set(gfx942_fp8_replay_args
                        --rocjitsu-runner "${TL_ROCJITSU_GFX942_RUNNER}"
                        --rocjitsu-config "${TL_ROCJITSU_GFX942_CONFIG}" --ld-lld "${TL_LLVM_GFX942_LLD}")
                    foreach(side a b)
                        set(fp8_mn_replay_test llvm-k1-gfx942-grouped-fp8-16x16-mn-${side}-replay)
                        add_test(NAME ${fp8_mn_replay_test} COMMAND ${grouped_fp8_test}
                            --grouped-fp8-16x16-mn ${side} ${gfx942_fp8_replay_args})
                        set_tests_properties(${fp8_mn_replay_test} PROPERTIES LABELS "integration;cpu;rocjitsu")
                        set(fp8_16x64_replay_test llvm-k1-gfx942-grouped-fp8-16x64-${side}-replay)
                        add_test(NAME ${fp8_16x64_replay_test} COMMAND ${grouped_fp8_test}
                            --grouped-fp8-16x64 ${side} ${gfx942_fp8_replay_args})
                        set_tests_properties(${fp8_16x64_replay_test} PROPERTIES LABELS "integration;cpu;rocjitsu")
                        set(fp8_16x64_depth32_replay_test llvm-k1-gfx942-grouped-fp8-16x64-${side}-depth32-replay)
                        add_test(NAME ${fp8_16x64_depth32_replay_test} COMMAND ${grouped_fp8_test}
                            --grouped-fp8-16x64 ${side} --fp8-depth 32 ${gfx942_fp8_replay_args})
                        set_tests_properties(${fp8_16x64_depth32_replay_test} PROPERTIES LABELS "integration;cpu;rocjitsu")
                        foreach(depth 64 128)
                            set(fp8_replay_test llvm-k1-gfx942-grouped-fp8-16x16-mn-${side}-depth${depth}-replay)
                            add_test(NAME ${fp8_replay_test} COMMAND ${grouped_fp8_test}
                                --grouped-fp8-16x16-mn ${side} --fp8-depth ${depth} ${gfx942_fp8_replay_args})
                            set_tests_properties(${fp8_replay_test} PROPERTIES LABELS "integration;cpu;rocjitsu")
                        endforeach()
                        foreach(depth 32 128)
                            set(fp8_replay_test llvm-k1-gfx942-grouped-fp8-64x16-${side}-depth${depth}-replay)
                            add_test(NAME ${fp8_replay_test} COMMAND ${grouped_fp8_test}
                                --grouped-fp8-64x16 ${side} --fp8-depth ${depth} ${gfx942_fp8_replay_args})
                            set_tests_properties(${fp8_replay_test} PROPERTIES LABELS "integration;cpu;rocjitsu")
                        endforeach()
                    endforeach()
                    if(TL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR)
                        list(APPEND gfx942_fp8_replay_args
                            --fp8-native-dir "${TL_ROCJITSU_GFX942_K1_FP8_REFERENCE_DIR}")
                    endif()
                    add_test(NAME llvm-k1-gfx942-grouped-fp8-replay-a
                        COMMAND ${grouped_fp8_test} --grouped-fp8-a ${gfx942_fp8_replay_args})
                    add_test(NAME llvm-k1-gfx942-grouped-fp8-replay-b
                        COMMAND ${grouped_fp8_test} --grouped-fp8 ${gfx942_fp8_replay_args})
                    set_tests_properties(llvm-k1-gfx942-grouped-fp8-replay-a llvm-k1-gfx942-grouped-fp8-replay-b
                        PROPERTIES LABELS "integration;cpu;rocjitsu")
                endif()
                set_tests_properties(llvm-k0-yaml-prefetch llvm-k0-gfx90a-kernel
                    llvm-k1-gfx90a-kernel llvm-k1-gfx942-kernel
                    llvm-k1-gfx90a-catalog llvm-k1-gfx942-catalog llvm-k1-grouped-mfma32
                    llvm-k1-gfx942-grouped-fp8 llvm-k1-gfx942-grouped-fp8-a
                    llvm-k1-gfx942-grouped-fp8-64x16-a llvm-k1-gfx942-grouped-fp8-64x16-b
                    PROPERTIES LABELS "integration;cpu-assembly")
                if(TL_ROCJITSU_GFX90A_RUNNER)
                    set_property(TEST llvm-k0-gfx90a-kernel llvm-k1-gfx90a-catalog APPEND
                        PROPERTY LABELS "cpu;rocjitsu")
                    add_test(NAME llvm-k0-gfx90a-scratch COMMAND "${Python3_EXECUTABLE}" -B
                        "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_gfx90a_scratch.py"
                        --witness "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/gfx90a-scratch-witness.s"
                        ${gfx90a_replay_args}
                        --program "$<TARGET_FILE:generator-llvm-ordinary>"
                        --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                    set_tests_properties(llvm-k0-gfx90a-scratch
                        PROPERTIES LABELS "integration;cpu;rocjitsu")
                endif()
                set(stream_k_test "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_stream_k.py"
                    --program "$<TARGET_FILE:generator-llvm-ordinary>"
                    --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                if(TL_LLVM_K0_COMPACT_LDS)
                    list(APPEND stream_k_test --compact-lds)
                endif()
                add_test(NAME llvm-k0-gfx950-stream-k COMMAND ${stream_k_test})
                set_tests_properties(llvm-k0-gfx950-stream-k PROPERTIES LABELS "integration;cpu-assembly")
                set(gfx950_k1_release_v2_test "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_gfx950_k1_release_v2.py"
                    --program "$<TARGET_FILE:generator-llvm-ordinary>"
                    --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                add_test(NAME llvm-k1-gfx950-release-v2 COMMAND ${gfx950_k1_release_v2_test})
                add_test(NAME llvm-k1-gfx950-release-v2-hhs COMMAND ${gfx950_k1_release_v2_test} --hhs)
                set_tests_properties(llvm-k1-gfx950-release-v2 llvm-k1-gfx950-release-v2-hhs
                    PROPERTIES LABELS "integration;cpu-assembly")
                if(TL_ROCJITSU_GFX950_RUNNER)
                    find_program(TL_LLVM_GFX950_LLD NAMES ld.lld HINTS "${llvm_tool_dir}"
                        NO_DEFAULT_PATH REQUIRED)
                    set(gfx950_k1_release_v2_native)
                    if(TL_ROCJITSU_GFX950_K1_RELEASE_V2_IMAGE)
                        list(APPEND gfx950_k1_release_v2_native --native "${TL_ROCJITSU_GFX950_K1_RELEASE_V2_IMAGE}")
                    endif()
                    set(gfx950_k1_release_v2_hhs_native)
                    if(TL_ROCJITSU_GFX950_K1_RELEASE_V2_HHS_IMAGE)
                        list(APPEND gfx950_k1_release_v2_hhs_native --native "${TL_ROCJITSU_GFX950_K1_RELEASE_V2_HHS_IMAGE}")
                    endif()
                    set(gfx950_k1_release_v2_replay_args --rocjitsu-runner "${TL_ROCJITSU_GFX950_RUNNER}"
                        --rocjitsu-config "${TL_ROCJITSU_GFX950_CONFIG}" --ld-lld "${TL_LLVM_GFX950_LLD}")
                    add_test(NAME llvm-k1-gfx950-release-v2-rocjitsu COMMAND ${gfx950_k1_release_v2_test}
                        ${gfx950_k1_release_v2_replay_args} ${gfx950_k1_release_v2_native})
                    add_test(NAME llvm-k1-gfx950-release-v2-hhs-rocjitsu COMMAND ${gfx950_k1_release_v2_test}
                        --hhs ${gfx950_k1_release_v2_replay_args} ${gfx950_k1_release_v2_hhs_native})
                    set_tests_properties(llvm-k1-gfx950-release-v2-rocjitsu llvm-k1-gfx950-release-v2-hhs-rocjitsu
                        PROPERTIES LABELS "integration;cpu;rocjitsu")
                    add_test(NAME llvm-k0-gfx950-stream-k-rocjitsu COMMAND ${stream_k_test}
                        --rocjitsu-runner "${TL_ROCJITSU_GFX950_RUNNER}"
                        --rocjitsu-config "${TL_ROCJITSU_GFX950_CONFIG}" --ld-lld "${TL_LLVM_GFX950_LLD}")
                    set_tests_properties(llvm-k0-gfx950-stream-k-rocjitsu
                        PROPERTIES LABELS "integration;cpu;rocjitsu")
                endif()
                foreach(profile kk mn mk hhs-kk hhs-mn hhs-mk)
                    string(REGEX REPLACE "^hhs-" "" layout "${profile}")
                    set(layout_args --layout "${layout}")
                    if(profile MATCHES "^hhs-")
                        list(APPEND layout_args --hhs)
                    endif()
                    set(layout_test llvm-k1-gfx950-release-v2-${profile})
                    add_test(NAME ${layout_test} COMMAND ${gfx950_k1_release_v2_test} ${layout_args})
                    set_tests_properties(${layout_test} PROPERTIES LABELS "integration;cpu-assembly")
                    if(TL_ROCJITSU_GFX950_RUNNER)
                        set(layout_reference_args)
                        if(TL_ROCJITSU_GFX950_K1_RELEASE_V2_LAYOUT_REFERENCE_DIR)
                            list(APPEND layout_reference_args --native-dir "${TL_ROCJITSU_GFX950_K1_RELEASE_V2_LAYOUT_REFERENCE_DIR}")
                        endif()
                        add_test(NAME ${layout_test}-rocjitsu COMMAND ${gfx950_k1_release_v2_test}
                            ${layout_args} ${gfx950_k1_release_v2_replay_args} ${layout_reference_args})
                        set_tests_properties(${layout_test}-rocjitsu PROPERTIES LABELS "integration;cpu;rocjitsu")
                    endif()
                endforeach()
                if(NOT TL_ENABLE_LLVM_LTO)
                    foreach(kernel k0 k1)
                        set(gfx1100_reference "${fixture_dir}/k0.s")
                        if(kernel STREQUAL "k1")
                            set(gfx1100_reference "${fixture_dir}/k1/kernel.s")
                        endif()
                        add_test(NAME llvm-${kernel}-gfx1100-kernel COMMAND "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_gfx1250.py" --target gfx1100 --kernel ${kernel}
                            --program "$<TARGET_FILE:generator-llvm-ordinary>" --reference "${gfx1100_reference}"
                            --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                        set_tests_properties(llvm-${kernel}-gfx1100-kernel PROPERTIES LABELS "integration;cpu-assembly")
                    endforeach()
                endif()
                if(tl_llvm_version VERSION_GREATER_EQUAL 22)
                    find_program(TL_LLVM_GFX1250_LLD NAMES ld.lld HINTS "${llvm_tool_dir}" NO_DEFAULT_PATH)
                    if(TL_ROCJITSU_GFX1250_RUNNER AND NOT TL_LLVM_GFX1250_LLD)
                        message(FATAL_ERROR "gfx1250 rocJitsu tests require ld.lld from the selected AMD LLVM SDK")
                    endif()
                    if(TL_LLVM_GFX1250_LLD)
                        set(gfx1250_row641 "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_stream_k.py" --gfx1250-static-row641
                            --program "$<TARGET_FILE:generator-llvm-ordinary>" --ld-lld "${TL_LLVM_GFX1250_LLD}"
                            --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                        add_test(NAME llvm-k0-gfx1250-static-row641 COMMAND ${gfx1250_row641})
                        set_tests_properties(llvm-k0-gfx1250-static-row641 PROPERTIES LABELS "integration;cpu-assembly")
                        if(TL_ROCJITSU_GFX1250_RUNNER)
                            set(row641_native)
                            if(TL_ROCJITSU_GFX1250_ROW641_MAIN)
                                list(APPEND row641_native
                                    --rocjitsu-native-main "${TL_ROCJITSU_GFX1250_ROW641_MAIN}"
                                    --rocjitsu-converter "${TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER}")
                            endif()
                            add_test(NAME llvm-k0-gfx1250-static-row641-rocjitsu COMMAND ${gfx1250_row641}
                                --rocjitsu-runner "${TL_ROCJITSU_GFX1250_RUNNER}"
                                --rocjitsu-config "${TL_ROCJITSU_GFX1250_CONFIG}" ${row641_native})
                            set_tests_properties(llvm-k0-gfx1250-static-row641-rocjitsu
                                PROPERTIES LABELS "integration;cpu;rocjitsu")
                        endif()
                    endif()
                    if(TL_LLVM_GFX1250_LLD)
                        set(gfx1250_row30 "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_gfx1250_row30.py"
                            --program "$<TARGET_FILE:generator-llvm-ordinary>" --ld-lld "${TL_LLVM_GFX1250_LLD}"
                            --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                        add_test(NAME llvm-k0-gfx1250-static-row30 COMMAND ${gfx1250_row30})
                        set_tests_properties(llvm-k0-gfx1250-static-row30 PROPERTIES LABELS "integration;cpu-assembly")
                        if(TL_ROCJITSU_GFX1250_RUNNER)
                            set(row30_native)
                            if(TL_ROCJITSU_GFX1250_ROW30_MAIN)
                                list(APPEND row30_native --native "${TL_ROCJITSU_GFX1250_ROW30_MAIN}")
                            endif()
                            add_test(NAME llvm-k0-gfx1250-static-row30-rocjitsu COMMAND ${gfx1250_row30}
                                --rocjitsu-runner "${TL_ROCJITSU_GFX1250_RUNNER}"
                                --rocjitsu-config "${TL_ROCJITSU_GFX1250_CONFIG}" ${row30_native})
                            set_tests_properties(llvm-k0-gfx1250-static-row30-rocjitsu
                                PROPERTIES LABELS "integration;cpu;rocjitsu")
                        endif()
                    endif()
                    if(TL_GFX1250_EQUALITY_CATALOG)
                        if(NOT TL_LLVM_GFX1250_LLD)
                            message(FATAL_ERROR "The gfx1250 Equality test requires ld.lld from the selected AMD LLVM SDK")
                        endif()
                        add_test(NAME llvm-k0-gfx1250-static-equality-yaml COMMAND "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_gfx1250_equality_yaml.py"
                            --catalog "${TL_GFX1250_EQUALITY_CATALOG}"
                            --program "$<TARGET_FILE:generator-llvm-ordinary>" --ld-lld "${TL_LLVM_GFX1250_LLD}"
                            --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                        set_tests_properties(llvm-k0-gfx1250-static-equality-yaml PROPERTIES LABELS "integration;cpu-assembly")
                    endif()
                    foreach(static_profile pair three cross-tile cross-tile-tails mixed-whole pair-kk cross-tile-kk cross-tile-tails-kk mixed-whole-kk mixed-batched-kk whole-batched-kk grid96-batched-kk grid4096-batched-kk parallel-kk parallel12-kk parallel16-kk parallel64-kk parallel96-kk parallel63-kk parallel63x33-kk parallel-k4097-kk parallel12-k6145-kk parallel16-k8193-kk parallel17-k8641-kk row39-grid85-compact row39-grid128-compact parallel-converter parallel16-converter parallel64-converter parallel96-converter parallel63-converter parallel63x33-converter parallel-k4097-converter parallel12-k6145-converter parallel16-k8193-converter parallel17-k8641-converter)
                        set(gfx1250_static_test "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_stream_k.py" --gfx1250-static-${static_profile}
                            --program "$<TARGET_FILE:generator-llvm-ordinary>"
                            --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                        add_test(NAME llvm-k0-gfx1250-static-${static_profile} COMMAND ${gfx1250_static_test})
                        set_tests_properties(llvm-k0-gfx1250-static-${static_profile} PROPERTIES LABELS "integration;cpu-assembly")
                        if(TL_ROCJITSU_GFX1250_RUNNER)
                            set(gfx1250_static_replay_args)
                            if(static_profile MATCHES "^parallel.*-kk$" AND TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER)
                                list(APPEND gfx1250_static_replay_args
                                    --rocjitsu-converter "${TL_ROCJITSU_GFX1250_PARALLEL_CONVERTER}")
                            endif()
                            if(static_profile MATCHES "^row39-" AND TL_ROCJITSU_GFX1250_ROW39_MAIN)
                                list(APPEND gfx1250_static_replay_args
                                    --rocjitsu-native-main "${TL_ROCJITSU_GFX1250_ROW39_MAIN}")
                            endif()
                            add_test(NAME llvm-k0-gfx1250-static-${static_profile}-rocjitsu COMMAND ${gfx1250_static_test}
                                --rocjitsu-runner "${TL_ROCJITSU_GFX1250_RUNNER}"
                                --rocjitsu-config "${TL_ROCJITSU_GFX1250_CONFIG}" --ld-lld "${TL_LLVM_GFX1250_LLD}"
                                ${gfx1250_static_replay_args})
                            set_tests_properties(llvm-k0-gfx1250-static-${static_profile}-rocjitsu
                                PROPERTIES LABELS "integration;cpu;rocjitsu")
                        endif()
                    endforeach()
                    foreach(kernel k0 k1)
                        set(gfx1250_reference "${fixture_dir}/k0.s")
                        if(kernel STREQUAL "k1")
                            set(gfx1250_reference "${fixture_dir}/k1/kernel.s")
                        endif()
                        set(gfx1250_staging "${TL_LLVM_GFX1250_K1_STAGING}")
                        if(kernel STREQUAL "k0")
                            if(TL_LLVM_GFX1250_K0_TRANSPOSE_B)
                                set(gfx1250_staging wide-transpose)
                            elseif(TL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B)
                                set(gfx1250_staging wide-lds-transpose)
                            else()
                                string(REPLACE "_" "-" gfx1250_staging "${k0_staging_mode}")
                            endif()
                        endif()
                        set(gfx1250_command "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/test_llvm_gfx1250.py" --kernel "${kernel}"
                            --staging "${gfx1250_staging}" --program "$<TARGET_FILE:generator-llvm-ordinary>"
                            --reference "${gfx1250_reference}" --llvm-mc "${TL_LLVM_ORDINARY_MC}"
                            --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}")
                        add_test(NAME llvm-${kernel}-gfx1250-kernel COMMAND ${gfx1250_command})
                        set_tests_properties(llvm-${kernel}-gfx1250-kernel
                            PROPERTIES LABELS "integration;cpu-assembly")
                        if(kernel STREQUAL "k0")
                            set(ordinary_modes kn mn mk kk)
                            if(TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA)
                                list(APPEND ordinary_modes kn-dma mn-dma)
                            endif()
                            foreach(mode IN LISTS ordinary_modes)
                                if(mode MATCHES "^(kn|mn)-dma$")
                                    set(layout "${CMAKE_MATCH_1}")
                                    set(suffix "-dma")
                                else()
                                    set(layout ${mode})
                                    set(suffix "")
                                endif()
                                set(test_name llvm-k0-gfx1250-${layout}-hss-row0${suffix})
                                set(row0_command ${gfx1250_command} --ordinary-row0 ${layout})
                                string(TOUPPER "${layout}" upper_layout)
                                set(native "${TL_GFX1250_K0_${upper_layout}_HSS_ROW0_NATIVE}")
                                if(native)
                                    list(APPEND row0_command --ordinary-row0-native "${native}")
                                endif()
                                if(suffix STREQUAL "-dma")
                                    list(APPEND row0_command --ordinary-row0-dma)
                                endif()
                                add_test(NAME ${test_name} COMMAND ${row0_command})
                                set_tests_properties(${test_name} PROPERTIES LABELS "integration;cpu-assembly")
                                if(TL_ROCJITSU_GFX1250_RUNNER)
                                    add_test(NAME ${test_name}-rocjitsu COMMAND ${row0_command}
                                        --rocjitsu-runner "${TL_ROCJITSU_GFX1250_RUNNER}"
                                        --rocjitsu-config "${TL_ROCJITSU_GFX1250_CONFIG}" --ld-lld "${TL_LLVM_GFX1250_LLD}")
                                    set_tests_properties(${test_name}-rocjitsu
                                        PROPERTIES LABELS "integration;cpu;rocjitsu" ENVIRONMENT "TL_ROCJITSU_CHECK_BUFFERS=1")
                                endif()
                            endforeach()
                        endif()
                        if(kernel STREQUAL "k1")
                            set(gfx1250_grouped_args --gridbased-grouped
                                --tensor-dma "${TL_LLVM_GFX1250_K1_TENSOR_DMA}"
                                --kk-tensor-dma "${TL_LLVM_GFX1250_K1_KK_TENSOR_DMA}")
                            if(TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA)
                                list(APPEND gfx1250_grouped_args --hhs-tensor-dma)
                            endif()
                            if(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K)
                                list(APPEND gfx1250_grouped_args --hhs-clipped-k)
                            endif()
                            if(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL)
                                list(APPEND gfx1250_grouped_args --hhs-clipped-spatial)
                            endif()
                            if(TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL)
                                list(APPEND gfx1250_grouped_args --kk-hhs-clipped-spatial)
                            endif()
                            if(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA)
                                list(APPEND gfx1250_grouped_args --m-contiguous-a-tensor-dma)
                            endif()
                            if(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL)
                                list(APPEND gfx1250_grouped_args --m-contiguous-a-hhs-clipped-spatial)
                            endif()
                            if(TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL)
                                list(APPEND gfx1250_grouped_args --hss-clipped-spatial)
                            endif()
                            if(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA)
                                list(APPEND gfx1250_grouped_args --row0-tensor-dma)
                            endif()
                            if(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL)
                                list(APPEND gfx1250_grouped_args --row0-clipped-spatial)
                            endif()
                            if(TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT)
                                list(APPEND gfx1250_grouped_args --row0-vector-output)
                            endif()
                            if(TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA)
                                list(APPEND gfx1250_grouped_args --row0-kk-device-alpha)
                            endif()
                            foreach(layout kn mk mn kk)
                                if(NOT (tl_gfx1250_hhs_row0_${layout} AND TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA
                                        AND TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL))
                                    continue()
                                endif()
                                string(TOUPPER "${layout}" upper)
                                set(native "${TL_GFX1250_K1_${upper}_HHS_ROW0_NATIVE}")
                                set(hhs_row0_command ${gfx1250_command} ${gfx1250_grouped_args} --hhs-row0 ${layout})
                                if(native)
                                    list(APPEND hhs_row0_command --hhs-row0-native "${native}")
                                endif()
                                set(test_name llvm-k1-gfx1250-${layout}-hhs-row0)
                                add_test(NAME ${test_name} COMMAND ${hhs_row0_command})
                                set_tests_properties(${test_name} PROPERTIES LABELS "integration;cpu-assembly")
                                if(TL_ROCJITSU_GFX1250_RUNNER)
                                    add_test(NAME ${test_name}-rocjitsu COMMAND ${hhs_row0_command}
                                        --rocjitsu-runner "${TL_ROCJITSU_GFX1250_RUNNER}"
                                        --rocjitsu-config "${TL_ROCJITSU_GFX1250_CONFIG}" --ld-lld "${TL_LLVM_GFX1250_LLD}")
                                    set_tests_properties(${test_name}-rocjitsu PROPERTIES LABELS "integration;cpu;rocjitsu")
                                endif()
                            endforeach()
                            add_test(NAME llvm-k1-gfx1250-gridbased COMMAND ${gfx1250_command} ${gfx1250_grouped_args})
                            set_tests_properties(llvm-k1-gfx1250-gridbased PROPERTIES LABELS "integration;cpu-assembly")
                            if(TL_ROCJITSU_GFX1250_RUNNER)
                                add_test(NAME llvm-k1-gfx1250-gridbased-rocjitsu COMMAND ${gfx1250_command}
                                    ${gfx1250_grouped_args} --rocjitsu-runner "${TL_ROCJITSU_GFX1250_RUNNER}"
                                    --rocjitsu-config "${TL_ROCJITSU_GFX1250_CONFIG}" --ld-lld "${TL_LLVM_GFX1250_LLD}")
                                set_tests_properties(llvm-k1-gfx1250-gridbased-rocjitsu
                                    PROPERTIES LABELS "integration;cpu;rocjitsu")
                            endif()
                        endif()
                        if(TL_ROCJITSU_GFX1250_RUNNER)
                            set(conversion_args)
                            if(kernel STREQUAL "k0" AND TL_ROCJITSU_GFX1250_CONVERTER)
                                set(conversion_args --conversion-image "${TL_ROCJITSU_GFX1250_CONVERTER}")
                            endif()
                            add_test(NAME llvm-${kernel}-gfx1250-rocjitsu COMMAND ${gfx1250_command}
                                --rocjitsu-runner "${TL_ROCJITSU_GFX1250_RUNNER}"
                                --rocjitsu-config "${TL_ROCJITSU_GFX1250_CONFIG}"
                                --ld-lld "${TL_LLVM_GFX1250_LLD}" ${conversion_args})
                            set_tests_properties(llvm-${kernel}-gfx1250-rocjitsu
                                PROPERTIES LABELS "integration;cpu;rocjitsu")
                        endif()
                    endforeach()
                endif()
            endif()
        endif()
    endif()

    add_prototype_executable(k0-generation-test k0-generation-test.cpp)
    target_link_libraries(k0-generation-test PRIVATE kernel-generation ordinary-composition compute-probe-builder register-allocation)
    add_test(NAME k0-generation-api COMMAND k0-generation-test)
    set_tests_properties(k0-generation-api PROPERTIES LABELS unit)
    add_prototype_executable(kernel-configuration-test kernel-configuration-test.cpp)
    target_link_libraries(kernel-configuration-test PRIVATE
        kernel-generation ordinary-composition compute-probe-builder register-allocation)
    add_test(NAME kernel-configuration-test COMMAND kernel-configuration-test)
    add_prototype_executable(k1-edge-output-oracle k1-edge-output-oracle.cpp)
    add_test(NAME k1-edge-output-oracle COMMAND k1-edge-output-oracle)
    set_tests_properties(kernel-configuration-test k1-edge-output-oracle PROPERTIES LABELS unit)
    add_prototype_executable(k1-regions-test k1-regions-test.cpp)
    target_link_libraries(k1-regions-test PRIVATE register-allocation)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME k1-region-parity COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/test_k1_regions.py"
            --program "$<TARGET_FILE:k1-regions-test>" --fixture "${fixture_dir}/k1"
            --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/k1-regions"
            --report "${CMAKE_CURRENT_BINARY_DIR}/k1-regions-result.json")
        set_tests_properties(k1-region-parity PROPERTIES LABELS "integration;cpu-assembly")
        foreach(check IN ITEMS k1-exact-parity k0-k1-repeatability k0-16x16-exact-parity)
            if(check STREQUAL "k1-exact-parity")
                set(mode exact)
            elseif(check STREQUAL "k0-16x16-exact-parity")
                set(mode k0-16x16)
            else()
                set(mode repeatability)
            endif()
            add_test(NAME ${check} COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_k1_exact_parity.py" ${llvm_split_count_check_args} --mode "${mode}"
                --program "$<TARGET_FILE:generator>" --fixture "${fixture_dir}"
                --configuration-test "$<TARGET_FILE:kernel-configuration-test>"
                --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
                --output "${CMAKE_CURRENT_BINARY_DIR}/${check}"
                --report "${CMAKE_CURRENT_BINARY_DIR}/${check}-result.json")
            set_tests_properties(${check} PROPERTIES LABELS "integration;cpu-assembly")
        endforeach()
    endif()
    add_prototype_executable(argument-route-audit-test argument-route-audit-test.cpp)
    add_test(NAME argument-route-audit-test COMMAND argument-route-audit-test)
    set_tests_properties(argument-route-audit-test PROPERTIES LABELS unit)
    function(add_coverage_audit stem owner)
        add_prototype_executable(${stem}-test ${stem}-test.cpp)
        target_link_libraries(${stem}-test PRIVATE register-allocation)
        add_test(NAME ${stem}-test COMMAND ${stem}-test)
        set_tests_properties(${stem}-test PROPERTIES LABELS unit)
        if(TL_ENABLE_ASSEMBLY_CHECKS)
            add_test(NAME ${stem}-probe COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_argument_route_audit.py" ${llvm_split_count_check_args} --owner "${owner}"
                --program "$<TARGET_FILE:generator>" --unit-test "$<TARGET_FILE:${stem}-test>"
                --matrix "${fixture_dir}/k0-argument-route-coverage.json" --span-map "${fixture_dir}/k0-span-map.json"
                --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
                --output "${CMAKE_CURRENT_BINARY_DIR}/${stem}"
                --report "${CMAKE_CURRENT_BINARY_DIR}/${stem}-result.json")
            set_tests_properties(${stem}-probe PROPERTIES LABELS "integration;cpu-assembly")
        endif()
    endfunction()
    add_coverage_audit(batch-split-audit TL-12b)
    add_coverage_audit(epilogue-audit TL-12c)
    add_coverage_audit(edge-tail-audit TL-12d)
    add_coverage_audit(combined-feature-audit TL-12e)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        foreach(mode IN ITEMS composition repeatability)
            add_test(NAME k0-${mode} COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_k0_composition.py" ${llvm_split_count_check_args} --mode "${mode}"
                --program "$<TARGET_FILE:generator>" --span-map "${fixture_dir}/k0-span-map.json"
                --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
                --output "${CMAKE_CURRENT_BINARY_DIR}/k0-${mode}"
                --report "${CMAKE_CURRENT_BINARY_DIR}/k0-${mode}-result.json")
            set_tests_properties(k0-${mode} PROPERTIES LABELS "integration;cpu-assembly")
        endforeach()
        if(NOT TL_ENABLE_LLVM_CODEGEN)
            add_test(NAME k0-exact-parity COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/test_k0_exact_parity.py"
                --program "$<TARGET_FILE:generator>" --span-map "${fixture_dir}/k0-span-map.json"
                --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
                --output "${CMAKE_CURRENT_BINARY_DIR}/k0-exact-parity"
                --report "${CMAKE_CURRENT_BINARY_DIR}/k0-exact-parity-result.json")
            set_tests_properties(k0-span-map k0-composition k0-repeatability PROPERTIES
                FIXTURES_SETUP k0-parity-prerequisites)
            set_tests_properties(k0-exact-parity PROPERTIES LABELS "integration;cpu-assembly"
                FIXTURES_REQUIRED k0-parity-prerequisites)
        endif()
        add_test(NAME k0-configuration-preparation COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/test_k0_configuration.py" ${llvm_split_count_check_args}
            --program "$<TARGET_FILE:generator>" --span-map "${fixture_dir}/k0-span-map.json"
            --output "${CMAKE_CURRENT_BINARY_DIR}/k0-configuration-preparation"
            --report "${CMAKE_CURRENT_BINARY_DIR}/k0-configuration-preparation-result.json")
        set_tests_properties(k0-configuration-preparation PROPERTIES LABELS integration)
        add_test(NAME argument-route-audit-probe COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/test_argument_route_audit.py" ${llvm_split_count_check_args}
            --program "$<TARGET_FILE:generator>" --unit-test "$<TARGET_FILE:argument-route-audit-test>"
            --matrix "${fixture_dir}/k0-argument-route-coverage.json" --span-map "${fixture_dir}/k0-span-map.json"
            --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/argument-route-audit"
            --report "${CMAKE_CURRENT_BINARY_DIR}/argument-route-audit-result.json")
        set_tests_properties(argument-route-audit-probe PROPERTIES LABELS "integration;cpu-assembly")
    endif()
    foreach(mode IN ITEMS compute batched-compute)
        add_probe_check(${mode}-probe generator "${mode}")
    endforeach()
    add_probe_check(descriptor-probes descriptor-test descriptor)
    add_probe_check(batch-probe batch-test batch)
    foreach(probe IN ITEMS mfma activations fragments routing-test)
        add_probe_check(${probe}-probe ${probe} stdout)
    endforeach()

    if(TL_ENABLE_ASSEMBLY_CHECKS)
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            set(checkpoint_profile gcc)
        elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
            set(checkpoint_profile clang)
        endif()
        if(DEFINED checkpoint_profile)
            add_test(NAME codegen-sibling-checkpoint COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/check-sibling-checkpoint.py"
                "${checkpoint_profile}" "${CMAKE_CURRENT_BINARY_DIR}/probes")
            set_tests_properties(codegen-sibling-checkpoint PROPERTIES LABELS "integration;cpu-assembly"
                FIXTURES_REQUIRED sibling-probe-objects)
        endif()
    endif()
    include(repeatability.cmake)
    include(entry-reference-tests.cmake)
    include(grouped-arguments.cmake)
    add_prototype_executable(external-arguments-test external-arguments-test.cpp)
    add_test(NAME external-arguments-test COMMAND external-arguments-test)
    set_tests_properties(external-arguments-test PROPERTIES LABELS unit)
    add_prototype_executable(external-arguments-probe external-arguments-probe.cpp)
    target_link_libraries(external-arguments-probe PRIVATE register-allocation)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME external-arguments-probe COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/test_external_arguments.py"
            "$<TARGET_FILE:external-arguments-probe>" "$<TARGET_FILE:external-record-fixture>"
            "${TL_LLVM_MC}" "${TL_LLVM_READOBJ}" "${fixture_dir}/k0-span-map.json"
            "${CMAKE_CURRENT_BINARY_DIR}/external-arguments")
        set_tests_properties(external-arguments-probe PROPERTIES LABELS "integration;cpu-assembly")
    endif()
    include(descriptor-reference-tests.cmake)
    add_prototype_executable(batch-transport-test batch-transport-test.cpp)
    target_link_libraries(batch-transport-test PRIVATE register-allocation)
    add_test(NAME batch-transport-test COMMAND batch-transport-test)
    set_tests_properties(batch-transport-test PROPERTIES LABELS unit)
    configure_file(artifact_compare.py artifact_compare.py COPYONLY)
    configure_file(test_batch_transport.py test_batch_transport.py COPYONLY)
    add_prototype_executable(batch-transport-probe batch-transport-probe.cpp)
    target_link_libraries(batch-transport-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    if(TL_ENABLE_ASSEMBLY_CHECKS)
        add_test(NAME batch-transport-probe COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_BINARY_DIR}/test_batch_transport.py"
            --program "$<TARGET_FILE:batch-transport-probe>" --span-map "${fixture_dir}/k0-span-map.json"
            --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
            --output "${CMAKE_CURRENT_BINARY_DIR}/batch-transport")
        set_tests_properties(batch-transport-probe PROPERTIES LABELS "integration;cpu-assembly")
    endif()
    function(add_unit_test_group name)
        set(executables)
        foreach(target IN LISTS ARGN)
            add_prototype_executable(${target} "${target}.cpp")
            list(APPEND executables "$<TARGET_FILE:${target}>")
        endforeach()
        add_test(NAME ${name} COMMAND "${Python3_EXECUTABLE}" -B -c
            [[import subprocess, sys
for program in sys.argv[1:]:
    subprocess.run([program], check=True)]] ${executables})
        set_tests_properties(${name} PROPERTIES LABELS unit)
    endfunction()
    add_unit_test_group(reduction-test reduction-lds-test reduction-tail-test)
    add_unit_test_group(launch-mapping-test xcc-redistribution-test launch-grid-test launch-wgm-test)
    add_unit_test_group(stagger-traversal-test stagger-start-test stagger-order-test stagger-tail-test)
    add_prototype_executable(gsu-partition-test gsu-partition-test.cpp)
    target_link_libraries(gsu-partition-test PRIVATE register-allocation)
    add_test(NAME gsu-partition-test COMMAND gsu-partition-test)
    set_tests_properties(gsu-partition-test PROPERTIES LABELS unit)
    add_unit_test_group(gsu-workspace-test workspace-address-test workspace-pipeline-test k0-conversion-contract-test)
    target_link_libraries(workspace-pipeline-test PRIVATE compute-probe-builder register-allocation)

    configure_file(test_mapped_probe.py test_mapped_probe.py COPYONLY)
    configure_file(test_stagger_traversal.py test_stagger_traversal.py COPYONLY)
    configure_file(test_gsu_partition.py test_gsu_partition.py COPYONLY)
    configure_file(test_gsu_workspace.py test_gsu_workspace.py COPYONLY)
    configure_file(test_output_setup.py test_output_setup.py COPYONLY)
    configure_file(test_beta_zero_output.py test_beta_zero_output.py COPYONLY)
    configure_file(test_beta_active_output.py test_beta_active_output.py COPYONLY)
    function(add_mapped_region_probe stem owner region_count)
        set(target "${stem}-probe")
        set(checker test_mapped_probe.py)
        if(ARGC GREATER 3)
            set(checker "${ARGV3}")
        endif()
        add_prototype_executable(${target} "${target}.cpp")
        if(TL_ENABLE_ASSEMBLY_CHECKS)
            add_test(NAME ${target} COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_BINARY_DIR}/${checker}" --owner "${owner}"
                --region-count "${region_count}" --stem "${stem}"
                --program "$<TARGET_FILE:${target}>" --span-map "${fixture_dir}/k0-span-map.json"
                --llvm-mc "${TL_LLVM_MC}" --llvm-readobj "${TL_LLVM_READOBJ}"
                --output "${CMAKE_CURRENT_BINARY_DIR}/${stem}"
                --report "${CMAKE_CURRENT_BINARY_DIR}/${stem}-result.json")
            set_tests_properties(${target} PROPERTIES LABELS "integration;cpu-assembly")
        endif()
    endfunction()
    add_mapped_region_probe(reduction TL-07 10)
    target_link_libraries(reduction-probe PRIVATE compute-probe-builder register-allocation)
    add_mapped_region_probe(launch-mapping TL-08a 4)
    target_link_libraries(launch-mapping-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    add_mapped_region_probe(stagger-traversal TL-08b 5 test_stagger_traversal.py)
    target_link_libraries(stagger-traversal-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    add_mapped_region_probe(gsu-partition TL-09 6 test_gsu_partition.py)
    target_link_libraries(gsu-partition-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    add_mapped_region_probe(gsu-workspace TL-10 2 test_gsu_workspace.py)
    target_link_libraries(gsu-workspace-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    add_mapped_region_probe(output-setup TL-07a 3 test_output_setup.py)
    target_link_libraries(output-setup-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    add_prototype_executable(output-setup-test output-setup-test.cpp)
    target_link_libraries(output-setup-test PRIVATE register-allocation)
    add_test(NAME output-setup-test COMMAND output-setup-test)
    set_tests_properties(output-setup-test PROPERTIES LABELS unit)
    add_mapped_region_probe(beta-zero-output TL-07b 1 test_beta_zero_output.py)
    target_link_libraries(beta-zero-output-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    add_prototype_executable(beta-zero-output-test beta-zero-output-test.cpp)
    target_link_libraries(beta-zero-output-test PRIVATE register-allocation)
    add_test(NAME beta-zero-output-test COMMAND beta-zero-output-test)
    set_tests_properties(beta-zero-output-test PROPERTIES LABELS unit)
    add_mapped_region_probe(beta-active-output TL-07c 1 test_beta_active_output.py)
    target_link_libraries(beta-active-output-probe PRIVATE ordinary-composition compute-probe-builder register-allocation)
    add_prototype_executable(beta-active-output-test beta-active-output-test.cpp)
    target_link_libraries(beta-active-output-test PRIVATE register-allocation)
    add_test(NAME beta-active-output-test COMMAND beta-active-output-test)
    set_tests_properties(beta-active-output-test PROPERTIES LABELS unit)
    add_prototype_executable(reference-metadata-probe reference-metadata-probe.cpp)
    add_prototype_executable(hybrid-region-probe hybrid-region-probe.cpp)
    target_link_libraries(hybrid-region-probe PRIVATE register-allocation)
    add_prototype_executable(reference-metadata-test reference-metadata-test.cpp)
    add_test(NAME reference-metadata-test COMMAND reference-metadata-test)
    set_tests_properties(reference-metadata-test PROPERTIES LABELS unit)
endif()
