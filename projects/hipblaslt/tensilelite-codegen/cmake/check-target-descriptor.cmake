# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
set(assembly "${OUTPUT_DIR}/descriptor.s")
set(object "${OUTPUT_DIR}/descriptor.o")
set(report "${OUTPUT_DIR}/descriptor.readobj.txt")
file(REMOVE "${object}" "${report}")

execute_process(COMMAND "${FIXTURE}" "${TARGET_ID}" "${WAVEFRONT}" "${ACCUMULATOR_OFFSET}"
    OUTPUT_FILE "${assembly}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${LLVM_MC}" -triple=amdgcn-amd-amdhsa "-mcpu=${TARGET_ID}"
    "-mattr=+wavefrontsize${WAVEFRONT}" -filetype=obj "${assembly}" -o "${object}"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${LLVM_READOBJ}" --file-headers --notes --symbols "${object}"
    OUTPUT_VARIABLE description COMMAND_ERROR_IS_FATAL ANY)
file(WRITE "${report}" "${description}")

string(TOUPPER "${TARGET_ID}" machine)
foreach(pattern IN ITEMS
        "EF_AMDGPU_MACH_AMDGCN_${machine}([ \t\r\n]|$)"
        "NT_AMDGPU_METADATA"
        "Name: target_descriptor_probe\\.kd "
        "\\.wavefront_size:[ \t]+${WAVEFRONT}([\r\n]|$)")
    if(NOT description MATCHES "${pattern}")
        message(FATAL_ERROR "Missing '${pattern}' in ${report}")
    endif()
endforeach()
message(STATUS "${TARGET_ID} wave${WAVEFRONT} object: ${report}")
