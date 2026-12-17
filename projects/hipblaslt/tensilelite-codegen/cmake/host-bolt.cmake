# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

set(TL_BOLT_LTO_OFF_BUILD "" CACHE PATH "Companion build configured with TL_ENABLE_HOST_BOLT=ON and device LTO off")
option(TL_BOLT_REUSE_ARTIFACTS "Reuse verified BOLT outputs for unchanged inputs" ON)
set(TL_BOLT_BENCHMARK_ROUNDS 48 CACHE STRING "Paired CPU timing rounds for each K0 and K1 request")
if(NOT TL_BOLT_LTO_OFF_BUILD)
    message(FATAL_ERROR "Set TL_BOLT_LTO_OFF_BUILD to the companion device-LTO-off build")
endif()
find_program(TL_LLVM_BOLT NAMES llvm-bolt-19 llvm-bolt REQUIRED)
get_filename_component(bolt_tools_dir "${TL_LLVM_BOLT}" DIRECTORY)
find_program(TL_LLVM_MERGE_FDATA NAMES merge-fdata-19 merge-fdata HINTS "${bolt_tools_dir}" REQUIRED)
find_program(TL_BOLT_LLD NAMES ld.lld HINTS "${llvm_tool_dir}" NO_DEFAULT_PATH REQUIRED)

if(TL_BOLT_REUSE_ARTIFACTS)
    set(bolt_cache_args --reuse-artifacts)
endif()

foreach(bolt_target gfx90a gfx950)
    set(bolt_output "${CMAKE_CURRENT_BINARY_DIR}/host-bolt")
    if(bolt_target STREQUAL "gfx950")
        set(bolt_output "${CMAKE_CURRENT_BINARY_DIR}/host-bolt-gfx950")
    endif()
    add_custom_target(${bolt_target}-host-bolt
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/bench/gfx90a-host-bolt.py"
            --target "${bolt_target}" --wide-operand "${TL_LLVM_K0_WIDE_OPERAND}"
            --cmake "${CMAKE_COMMAND}" --lto-off-build "${TL_BOLT_LTO_OFF_BUILD}" "--config=$<CONFIG>"
            --stock-on "$<TARGET_FILE:generator-llvm-ordinary>" --adapter-on "$<TARGET_FILE:generator-llvm-wait-pass-through>"
            --bolt "${TL_LLVM_BOLT}" --merge-fdata "${TL_LLVM_MERGE_FDATA}"
            --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}" --lld "${TL_BOLT_LLD}"
            ${bolt_cache_args}
            --rounds "${TL_BOLT_BENCHMARK_ROUNDS}" --output "${bolt_output}"
        DEPENDS generator-llvm-ordinary generator-llvm-wait-pass-through
        USES_TERMINAL VERBATIM)
endforeach()

if(TL_LLVM_REGISTER_SOURCE)
    if(TL_LLVM_REBUILD_LIVE_INTERVAL)
        set(register_bolt_args --rebuild-live-interval)
    endif()
    if(TL_LLVM_REBUILD_VALUE_TRACKING)
        list(APPEND register_bolt_args --rebuild-value-tracking)
    endif()
    add_custom_target(gfx90a-register-analysis
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/bench/gfx90a-host-bolt.py"
            --cmake "${CMAKE_COMMAND}" --lto-off-build "${TL_BOLT_LTO_OFF_BUILD}" "--config=$<CONFIG>"
            --stock-on "$<TARGET_FILE:generator-llvm-ordinary>" --adapter-on "$<TARGET_FILE:generator-llvm-wait-pass-through>"
            ${register_bolt_args} --register-on ${register_programs}
            --bolt "${TL_LLVM_BOLT}" --merge-fdata "${TL_LLVM_MERGE_FDATA}"
            --llvm-mc "${TL_LLVM_ORDINARY_MC}" --llvm-readobj "${TL_LLVM_ORDINARY_READOBJ}" --lld "${TL_BOLT_LLD}"
            ${bolt_cache_args}
            --rounds "${TL_BOLT_BENCHMARK_ROUNDS}" --output "${CMAKE_CURRENT_BINARY_DIR}/register-analysis"
        DEPENDS llvm-register-analysis-overlays generator-llvm-ordinary generator-llvm-wait-pass-through
        USES_TERMINAL VERBATIM)
endif()
