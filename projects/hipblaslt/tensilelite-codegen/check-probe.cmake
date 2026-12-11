# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
set(assembly "${OUTPUT_DIR}/probe.s")

function(run_checked)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE status
        ERROR_VARIABLE error)
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "${ARGV} returned ${status}\n${error}")
    endif()
endfunction()

if(MODE STREQUAL "reject")
    file(REMOVE "${assembly}")
    execute_process(COMMAND "${PROGRAM}" --emit-k0 "${assembly}"
        RESULT_VARIABLE status
        OUTPUT_FILE "${OUTPUT_DIR}/stdout.txt"
        ERROR_FILE "${OUTPUT_DIR}/stderr.txt")
    if(NOT status STREQUAL "2" OR EXISTS "${assembly}")
        message(FATAL_ERROR "Incomplete K0 must return 2 and leave no output file")
    endif()
    return()
endif()

set(assemblies "${assembly}")
if(MODE STREQUAL "descriptor")
    set(assemblies "${OUTPUT_DIR}/descriptor-ordinary.s"
                   "${OUTPUT_DIR}/descriptor-alternate.s")
endif()

if(ASSEMBLE)
    if(NOT LLVM_MC OR NOT LLVM_READOBJ)
        message(STATUS "CPU assembly disabled by configuration")
        return()
    endif()

    foreach(source IN LISTS assemblies)
        get_filename_component(stem "${source}" NAME_WE)
        set(object "${OUTPUT_DIR}/${stem}.o")
        file(REMOVE "${object}")
        if(MODE STREQUAL "batch" OR MODE STREQUAL "stdout")
            set(target -arch=amdgcn)
        else()
            set(target -triple=amdgcn-amd-amdhsa)
        endif()
        run_checked("${LLVM_MC}" ${target} -mcpu=gfx950 -filetype=obj "${source}" -o "${object}")
        if(MODE STREQUAL "descriptor" OR MODE STREQUAL "compute")
            execute_process(COMMAND "${LLVM_READOBJ}" --notes --symbols "${object}"
                OUTPUT_FILE "${OUTPUT_DIR}/${stem}.readobj.txt"
                COMMAND_ERROR_IS_FATAL ANY)
        else()
            run_checked("${LLVM_READOBJ}" --file-headers "${object}")
        endif()
    endforeach()
    return()
endif()

file(REMOVE ${assemblies})
if(MODE STREQUAL "compute" OR MODE STREQUAL "batched-compute")
    run_checked("${PROGRAM}" "--emit-${MODE}-probe" "${assembly}")
    if(MODE STREQUAL "compute")
        set(expected_probe "compute-probe.s")
    else()
        set(expected_probe "batched-compute-probe.s")
    endif()
    run_checked("${CMAKE_COMMAND}" -E compare_files "${assembly}"
        "${FIXTURE_DIR}/${expected_probe}")

    set(existing "${OUTPUT_DIR}/existing.s")
    set(sentinel "Existing probe output must be preserved.\n")
    file(WRITE "${existing}" "${sentinel}")
    execute_process(COMMAND "${PROGRAM}" "--emit-${MODE}-probe" "${existing}"
        RESULT_VARIABLE overwrite_status
        ERROR_VARIABLE overwrite_error)
    file(READ "${existing}" existing_bytes)
    if(NOT overwrite_status STREQUAL "2" OR NOT existing_bytes STREQUAL sentinel)
        message(FATAL_ERROR "Probe must refuse to overwrite an existing file: ${overwrite_error}")
    endif()
elseif(MODE STREQUAL "descriptor")
    run_checked("${PROGRAM}" "${OUTPUT_DIR}")
else()
    set(arguments)
    if(MODE STREQUAL "batch")
        list(APPEND arguments "${FIXTURE_DIR}/batch-cases.txt")
    endif()
    execute_process(COMMAND "${PROGRAM}" ${arguments}
        RESULT_VARIABLE status
        OUTPUT_FILE "${assembly}"
        ERROR_FILE "${OUTPUT_DIR}/stderr.txt")
    if(NOT status STREQUAL "0")
        file(READ "${OUTPUT_DIR}/stderr.txt" error)
        message(FATAL_ERROR "${PROGRAM} returned ${status}\n${error}")
    endif()
endif()

foreach(source IN LISTS assemblies)
    file(SIZE "${source}" size)
    if(size EQUAL 0)
        message(FATAL_ERROR "Probe produced empty assembly: ${source}")
    endif()
endforeach()
