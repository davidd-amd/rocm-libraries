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
set(register_inputs "${register_variables}" "${register_intervals}" "${register_header}")
set(register_table_patch_dir "${CMAKE_CURRENT_SOURCE_DIR}/bench/results/gfx90a-llvm-register-tables-20261216")
if(TL_LLVM_REGISTER_TABLES)
    set(register_aliases llvm/lib/MC/MCRegisterInfo.cpp)
    set(register_classes llvm/lib/CodeGen/TargetRegisterInfo.cpp)
    list(APPEND register_inputs "${register_aliases}" "${register_classes}")
    set(register_table_patches "${register_table_patch_dir}/alias-local.patch"
        "${register_table_patch_dir}/superclass-composition.patch")
endif()
if(TL_LLVM_REBUILD_LIVE_INTERVAL)
    set(register_interval_impl llvm/lib/CodeGen/LiveInterval.cpp)
    list(APPEND register_inputs "${register_interval_impl}"
        llvm/lib/CodeGen/LiveRangeUtils.h llvm/lib/CodeGen/RegisterCoalescer.h)
endif()
if(TL_LLVM_REBUILD_VALUE_TRACKING)
    set(register_value_tracking llvm/lib/Analysis/ValueTracking.cpp)
    list(APPEND register_inputs "${register_value_tracking}")
endif()
set(register_source_inputs)
foreach(source IN LISTS register_inputs)
    list(APPEND register_source_inputs "${TL_LLVM_REGISTER_SOURCE}/${source}")
endforeach()
set(register_sources)
foreach(version stock patched)
    foreach(source IN LISTS register_inputs)
        list(APPEND register_sources "${register_source_stage}/${version}/${source}")
    endforeach()
endforeach()
if(TL_LLVM_SPARSE_ALIASES)
    set(register_sparse_alias_patch
        "${CMAKE_CURRENT_SOURCE_DIR}/bench/results/gfx90a-sparse-aliases-20261216/alias-sparse-words.patch")
    list(APPEND register_sources "${register_source_stage}/sparse-aliases/${register_aliases}")
endif()
set(register_stage_ready "${register_source_stage}/ready")
add_custom_command(OUTPUT "${register_stage_ready}" ${register_sources}
    COMMAND "${CMAKE_COMMAND}"
        "-DLLVM_SOURCE=${TL_LLVM_REGISTER_SOURCE}"
        "-DLLVM_HEADERS=${TL_LLVM_INCLUDE_DIR}"
        "-DOUTPUT_DIR=${register_source_stage}"
        "-DPATCH_COMMAND=${TL_LLVM_REGISTER_PATCH}"
        "-DPATCH_DIR=${register_patch_dir}"
        "-DREGISTER_TABLES=${TL_LLVM_REGISTER_TABLES}"
        "-DTABLE_PATCH_DIR=${register_table_patch_dir}"
        "-DSPARSE_ALIAS_PATCH=${register_sparse_alias_patch}"
        "-DREBUILD_LIVE_INTERVAL=${TL_LLVM_REBUILD_LIVE_INTERVAL}"
        "-DREBUILD_VALUE_TRACKING=${TL_LLVM_REBUILD_VALUE_TRACKING}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage-register-analysis.cmake"
    DEPENDS
        ${register_source_inputs}
        ${register_table_patches}
        ${register_sparse_alias_patch}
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

set(register_targets generator-llvm-register-stock generator-llvm-register-liveness generator-llvm-register-both)
if(TL_LLVM_REGISTER_TABLES)
    tl_register_analysis_object(llvm-register-aliases-stock stock "${register_aliases}")
    tl_register_analysis_object(llvm-register-classes-stock stock "${register_classes}")
    tl_register_analysis_object(llvm-register-aliases-patched patched "${register_aliases}")
    tl_register_analysis_object(llvm-register-classes-patched patched "${register_classes}")
    foreach(target IN LISTS register_targets)
        target_sources(${target} PRIVATE
            $<TARGET_OBJECTS:llvm-register-aliases-stock> $<TARGET_OBJECTS:llvm-register-classes-stock>)
    endforeach()
    set(register_common_objects $<TARGET_OBJECTS:llvm-register-variables-sparse>
        $<TARGET_OBJECTS:llvm-register-intervals-sparse>)
    tl_add_wait_adapter(generator-llvm-register-combined)
    target_sources(generator-llvm-register-combined PRIVATE
        ${register_common_objects} $<TARGET_OBJECTS:llvm-register-aliases-patched>
        $<TARGET_OBJECTS:llvm-register-classes-patched>)
    list(APPEND register_targets generator-llvm-register-combined)
    if(TL_LLVM_SPARSE_ALIASES)
        tl_register_analysis_object(llvm-register-aliases-sparse sparse-aliases "${register_aliases}")
        tl_add_wait_adapter(generator-llvm-register-sparse-aliases)
        target_sources(generator-llvm-register-sparse-aliases PRIVATE
            ${register_common_objects} $<TARGET_OBJECTS:llvm-register-aliases-sparse>
            $<TARGET_OBJECTS:llvm-register-classes-patched>)
        list(APPEND register_targets generator-llvm-register-sparse-aliases)
    endif()
    if(TL_LLVM_REBUILD_LIVE_INTERVAL)
        tl_register_analysis_object(llvm-register-interval-impl patched "${register_interval_impl}")
        tl_add_wait_adapter(generator-llvm-register-rebuilt-live-interval)
        target_sources(generator-llvm-register-rebuilt-live-interval PRIVATE
            ${register_common_objects} $<TARGET_OBJECTS:llvm-register-interval-impl>
            $<TARGET_OBJECTS:llvm-register-aliases-patched> $<TARGET_OBJECTS:llvm-register-classes-patched>)
        list(APPEND register_targets generator-llvm-register-rebuilt-live-interval)
    endif()
    if(TL_LLVM_REBUILD_VALUE_TRACKING)
        tl_register_analysis_object(llvm-register-value-tracking patched "${register_value_tracking}")
        tl_add_wait_adapter(generator-llvm-register-rebuilt-value-tracking)
        target_sources(generator-llvm-register-rebuilt-value-tracking PRIVATE
            ${register_common_objects} $<TARGET_OBJECTS:llvm-register-interval-impl>
            $<TARGET_OBJECTS:llvm-register-value-tracking> $<TARGET_OBJECTS:llvm-register-aliases-patched>
            $<TARGET_OBJECTS:llvm-register-classes-patched>)
        list(APPEND register_targets generator-llvm-register-rebuilt-value-tracking)
    endif()
endif()

add_custom_target(llvm-register-analysis-overlays DEPENDS ${register_targets})
set(register_programs)
set(register_manifest "${CMAKE_CURRENT_SOURCE_DIR}\n")
foreach(target IN LISTS register_targets)
    list(APPEND register_programs "$<TARGET_FILE:${target}>")
    string(APPEND register_manifest "$<TARGET_FILE:${target}>\n")
endforeach()
if(NOT TL_ENABLE_LLVM_LTO)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/register-analysis-$<CONFIG>.txt"
        CONTENT "${register_manifest}")
endif()
