# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

file(READ "${INPUT}" bitcode HEX)
string(LENGTH "${bitcode}" hex_length)
math(EXPR last_offset "${hex_length} - 1")
set(header "#pragma once\n\nnamespace tensilelite::codegen {\nalignas(4) inline constexpr unsigned char tile_count_bitcode[] = {\n")
foreach(offset RANGE 0 ${last_offset} 32)
    string(SUBSTRING "${bitcode}" ${offset} 32 row)
    string(REGEX REPLACE "(..)" "0x\\1," row "${row}")
    string(APPEND header "    ${row}\n")
endforeach()
string(APPEND header "};\n}\n")
file(WRITE "${OUTPUT}" "${header}")
