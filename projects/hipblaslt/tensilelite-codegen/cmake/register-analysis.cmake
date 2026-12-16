# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

tl_llvm_config(register_sdk_version --version)
tl_llvm_config(register_sdk_assertions --assertion-mode)
tl_llvm_config(register_sdk_rtti --has-rtti)
if(NOT register_sdk_version STREQUAL "22.0.0git" OR
   NOT register_sdk_assertions STREQUAL "OFF" OR NOT register_sdk_rtti STREQUAL "NO")
    message(FATAL_ERROR "Register-analysis overlays require the pinned release ROCm LLVM 22 SDK")
endif()
find_program(TL_LLVM_REGISTER_PATCH NAMES patch REQUIRED)

set(register_source_stage "${CMAKE_CURRENT_BINARY_DIR}/register-analysis-sources")
set(register_patch_dir "${CMAKE_CURRENT_SOURCE_DIR}/bench/results/gfx90a-llvm-cpu-batch-20261216")
set(register_variables llvm/lib/CodeGen/LiveVariables.cpp)
set(register_intervals llvm/lib/CodeGen/LiveIntervals.cpp)
set(register_header llvm/include/llvm/CodeGen/LiveVariables.h)
set(register_sources)
foreach(version stock patched)
    foreach(source IN ITEMS ${register_variables} ${register_intervals} ${register_header})
        list(APPEND register_sources "${register_source_stage}/${version}/${source}")
    endforeach()
endforeach()
set(register_stage_ready "${register_source_stage}/ready")
add_custom_command(OUTPUT "${register_stage_ready}" ${register_sources}
    COMMAND "${CMAKE_COMMAND}"
        "-DLLVM_SOURCE=${TL_LLVM_REGISTER_SOURCE}"
        "-DLLVM_HEADERS=${TL_LLVM_INCLUDE_DIR}"
        "-DOUTPUT_DIR=${register_source_stage}"
        "-DPATCH_COMMAND=${TL_LLVM_REGISTER_PATCH}"
        "-DPATCH_DIR=${register_patch_dir}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage-register-analysis.cmake"
    DEPENDS
        "${TL_LLVM_REGISTER_SOURCE}/${register_variables}"
        "${TL_LLVM_REGISTER_SOURCE}/${register_intervals}"
        "${TL_LLVM_REGISTER_SOURCE}/${register_header}"
        "${TL_LLVM_INCLUDE_DIR}/llvm/CodeGen/LiveVariables.h"
        "${register_patch_dir}/sparse-liveness.patch"
        "${register_patch_dir}/sparse-interval-predecessors.patch"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage-register-analysis.cmake"
    VERBATIM)
add_custom_target(llvm-register-analysis-sources DEPENDS "${register_stage_ready}" ${register_sources})

function(tl_register_analysis_object name version source)
    add_library(${name} OBJECT "${register_source_stage}/${version}/${source}")
    add_dependencies(${name} llvm-register-analysis-sources)
    set_target_properties(${name} PROPERTIES CXX_STANDARD 17)
    target_include_directories(${name} PRIVATE "${register_source_stage}/${version}/llvm/include")
    target_include_directories(${name} SYSTEM PRIVATE "${TL_LLVM_INCLUDE_DIR}")
    target_compile_options(${name} PRIVATE -O3 -fno-rtti -fno-exceptions -funwind-tables)
    target_compile_definitions(${name} PRIVATE NDEBUG _GLIBCXX_USE_CXX11_ABI=1)
endfunction()

tl_register_analysis_object(llvm-register-variables-stock stock "${register_variables}")
tl_register_analysis_object(llvm-register-variables-sparse patched "${register_variables}")
tl_register_analysis_object(llvm-register-intervals-stock stock "${register_intervals}")
tl_register_analysis_object(llvm-register-intervals-sparse patched "${register_intervals}")

tl_add_wait_adapter(generator-llvm-register-stock)
target_sources(generator-llvm-register-stock PRIVATE
    $<TARGET_OBJECTS:llvm-register-variables-stock> $<TARGET_OBJECTS:llvm-register-intervals-stock>)
tl_add_wait_adapter(generator-llvm-register-liveness)
target_sources(generator-llvm-register-liveness PRIVATE
    $<TARGET_OBJECTS:llvm-register-variables-sparse> $<TARGET_OBJECTS:llvm-register-intervals-stock>)
tl_add_wait_adapter(generator-llvm-register-both)
target_sources(generator-llvm-register-both PRIVATE
    $<TARGET_OBJECTS:llvm-register-variables-sparse> $<TARGET_OBJECTS:llvm-register-intervals-sparse>)

add_custom_target(llvm-register-analysis-overlays
    DEPENDS generator-llvm-register-stock generator-llvm-register-liveness generator-llvm-register-both)

if(NOT TL_ENABLE_LLVM_LTO)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/register-analysis-$<CONFIG>.txt"
        CONTENT "${CMAKE_CURRENT_SOURCE_DIR}\n$<TARGET_FILE:generator-llvm-register-stock>\n$<TARGET_FILE:generator-llvm-register-liveness>\n$<TARGET_FILE:generator-llvm-register-both>\n")
endif()
