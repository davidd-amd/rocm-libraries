// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <string>

namespace tensilelite::codegen {

struct llvm_split_count_input {
    unsigned depth_u, mask;
    unsigned effective_k, packed_gsu, split_index, remainder, loop_count, saved_loop_count;
    std::array<unsigned, 6> scalar_scratch;
    unsigned vector_scratch;
};

std::string lower_llvm_split_count(const llvm_split_count_input& input);

}
