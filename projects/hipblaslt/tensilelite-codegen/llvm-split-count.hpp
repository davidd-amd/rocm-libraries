// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <string>
#include <string_view>

namespace tensilelite::codegen {

struct llvm_split_count_input {
    std::string_view symbol, preceding_body, following_body;
    unsigned depth_u, mask, effective_k, packed_gsu, loop_count, saved_loop_count,
             split_index, remainder, scratch, vector_quotient, vector_remainder;
    bool capture_ir = false;
};

struct llvm_split_count_result {
    std::array<std::string, 8> opcodes;
    std::array<std::string, 19> divider_opcodes;
    std::string ir;
};

llvm_split_count_result lower_llvm_split_count(const llvm_split_count_input& input);

}
