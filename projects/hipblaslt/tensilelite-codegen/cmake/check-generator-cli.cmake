# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
set(assembly "${OUTPUT_DIR}/quoted output.s")
file(REMOVE "${assembly}")

function(expect_status expected diagnostic)
    execute_process(COMMAND "${GENERATOR}" ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
    string(FIND "${stderr}" "${diagnostic}" diagnostic_position)
    if(NOT status STREQUAL "${expected}" OR diagnostic_position LESS 0)
        message(FATAL_ERROR "generator ${ARGN}: expected status ${expected} and '${diagnostic}'; "
            "got status ${status}\n${stdout}${stderr}")
    endif()
endfunction()

expect_status(2 "Usage: generator")
expect_status(2 "Usage: generator" --emit-k0)
expect_status(2 "Usage: generator" --emit-k1 "${assembly}")
expect_status(2 "Usage: generator" --emit-config k1 "${assembly}")
expect_status(2 "Usage: generator" --emit-config k1 --file "${assembly}")
expect_status(1 "unsupported request identifier: unknown"
    --emit-config unknown --output "${assembly}")
if(EXISTS "${assembly}")
    message(FATAL_ERROR "A rejected invocation created ${assembly}")
endif()

expect_status(0 "" --emit-k0 "${assembly}")
file(SIZE "${assembly}" size)
if(size EQUAL 0)
    message(FATAL_ERROR "Expected assembly at the path containing spaces")
endif()
file(SHA256 "${assembly}" before)
expect_status(2 "Refusing to overwrite an existing output."
    --emit-config k1 --output "${assembly}")
file(SHA256 "${assembly}" after)
if(NOT before STREQUAL after)
    message(FATAL_ERROR "The failed invocation modified the existing assembly")
endif()

set(absent "${OUTPUT_DIR}/uncreated/output.s")
expect_status(1 "Unable to write output." --emit-config k1 --output "${absent}")
expect_status(1 "Unable to write output." --emit-compute-probe "${absent}")
