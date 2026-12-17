# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)

file(REMOVE "${OUTPUT_DIR}/ready")

# ROCm LLVM f58b06dce1f9c15707c5f808fd002e18c2accf7e.
function(stage source expected)
    file(SHA256 "${LLVM_SOURCE}/${source}" actual)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "${source} does not match the pinned ROCm LLVM source")
    endif()
    foreach(version stock patched)
        configure_file("${LLVM_SOURCE}/${source}" "${OUTPUT_DIR}/${version}/${source}" COPYONLY)
    endforeach()
endfunction()

set(header_hash 3215e7f75770ad1840cf773a8a272d6355d12d595e185efab065bf06c16693f6)
file(SHA256 "${LLVM_HEADERS}/llvm/CodeGen/LiveVariables.h" sdk_header_hash)
if(NOT sdk_header_hash STREQUAL header_hash)
    message(FATAL_ERROR "The ROCm LLVM SDK LiveVariables.h does not match the pinned source")
endif()
stage(llvm/include/llvm/CodeGen/LiveVariables.h "${header_hash}")
stage(llvm/lib/CodeGen/LiveVariables.cpp c02a21af200d5e49db268467a5004a512444b2bbfd711b7b44dbbf219be96b4d)
stage(llvm/lib/CodeGen/LiveIntervals.cpp 25d2bf60a0ce4c89141fe7cb70022678d2f2584477bc309af67bc5ac626d0dc8)

foreach(change sparse-liveness sparse-interval-predecessors)
    execute_process(COMMAND "${PATCH_COMMAND}" --batch --forward -p1 -i "${PATCH_DIR}/${change}.patch"
        WORKING_DIRECTORY "${OUTPUT_DIR}/patched" COMMAND_ERROR_IS_FATAL ANY)
endforeach()

if(REGISTER_TABLES)
    stage(llvm/lib/MC/MCRegisterInfo.cpp 682eb849fc43612eca7f317b6cc1884c3191cdf89de010a5594db1ee3897153f)
    stage(llvm/lib/CodeGen/TargetRegisterInfo.cpp 54bceeaed5052228bc1e84ecb5fe390d351e92669787a103d1bc1ca2aa9c0857)
    foreach(change alias-local superclass-composition)
        execute_process(COMMAND "${PATCH_COMMAND}" --batch --forward -p1 -i "${TABLE_PATCH_DIR}/${change}.patch"
            WORKING_DIRECTORY "${OUTPUT_DIR}/patched" COMMAND_ERROR_IS_FATAL ANY)
    endforeach()
endif()

if(SPARSE_ALIAS_PATCH)
    set(aliases llvm/lib/MC/MCRegisterInfo.cpp)
    configure_file("${OUTPUT_DIR}/patched/${aliases}" "${OUTPUT_DIR}/sparse-aliases/${aliases}" COPYONLY)
    execute_process(COMMAND "${PATCH_COMMAND}" --batch --forward -p1 -i "${SPARSE_ALIAS_PATCH}"
        WORKING_DIRECTORY "${OUTPUT_DIR}/sparse-aliases" COMMAND_ERROR_IS_FATAL ANY)
endif()

if(REBUILD_LIVE_INTERVAL)
    stage(llvm/lib/CodeGen/LiveInterval.cpp 2441100969e73740601f58967ce33fcd3730d924deb2826bcc666506d1e3e254)
    stage(llvm/lib/CodeGen/LiveRangeUtils.h b9d855f1ef5d035e9561fb7dface0e63333eb2461f6d664fa5f79f758714c309)
    stage(llvm/lib/CodeGen/RegisterCoalescer.h a32b825a5b72ff6e11c2ef3dca06f3a0ef51e8600449282937f10d5b4c4165b1)
endif()

if(REBUILD_VALUE_TRACKING)
    stage(llvm/lib/Analysis/ValueTracking.cpp f9b6d7a57a6013f044e47f2e75b20625dd52814a87d72df95cdea7e3c3a049df)
endif()

file(TOUCH "${OUTPUT_DIR}/ready")
