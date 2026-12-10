# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.20)

if(NOT IS_DIRECTORY "${PROBES_DIR}")
    message(FATAL_ERROR "Probe output directory does not exist: ${PROBES_DIR}")
endif()
if(NOT EXISTS "${EXPECTED_HASHES}" OR IS_DIRECTORY "${EXPECTED_HASHES}")
    message(FATAL_ERROR "Probe SHA-256 manifest is not a file: ${EXPECTED_HASHES}")
endif()

file(STRINGS "${EXPECTED_HASHES}" entries)
list(LENGTH entries count)
if(NOT count EQUAL 18)
    message(FATAL_ERROR "Expected 18 probe hashes in ${EXPECTED_HASHES}, found ${count}")
endif()

set(seen_paths)
foreach(entry IN LISTS entries)
    if(NOT entry MATCHES "^([0-9a-f]+)  ([a-z0-9-]+/[a-z0-9-]+[.][os])$")
        message(FATAL_ERROR "Invalid probe SHA-256 entry in ${EXPECTED_HASHES}: ${entry}")
    endif()
    set(expected_hash "${CMAKE_MATCH_1}")
    set(probe_path "${CMAKE_MATCH_2}")
    string(LENGTH "${expected_hash}" hash_length)
    if(NOT hash_length EQUAL 64)
        message(FATAL_ERROR "Invalid SHA-256 length for ${probe_path} in ${EXPECTED_HASHES}")
    endif()
    if(probe_path IN_LIST seen_paths)
        message(FATAL_ERROR "Duplicate probe path in ${EXPECTED_HASHES}: ${probe_path}")
    endif()
    list(APPEND seen_paths "${probe_path}")

    set(artifact "${PROBES_DIR}/${probe_path}")
    if(NOT EXISTS "${artifact}" OR IS_DIRECTORY "${artifact}")
        message(FATAL_ERROR "Missing probe artifact: ${artifact}")
    endif()
    file(SHA256 "${artifact}" actual_hash)
    if(NOT actual_hash STREQUAL expected_hash)
        message(FATAL_ERROR
            "Probe SHA-256 mismatch for ${probe_path}\n"
            "  Expected: ${expected_hash}\n"
            "  Actual:   ${actual_hash}")
    endif()
endforeach()

message(STATUS "Verified all ${count} probe artifact SHA-256 hashes")
