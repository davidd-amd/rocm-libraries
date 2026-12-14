// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "kernel.hpp"
namespace tensilelite::codegen {
struct resource_usage { unsigned scalar, vector, accumulator_offset, accumulator_count; };
inline resource_usage resources(const instruction_sequence& body, unsigned accumulator_first, unsigned accumulator_count) {
    unsigned scalar=0, vector=0;
    for(const auto& node:body.nodes()) if(const auto* instruction=std::get_if<assembly_instruction>(&node))
        for(const auto& operand:instruction->operands) if(const auto* reg=std::get_if<register_operand>(&operand)) {
            reg->validate();
            auto& count=reg->bank==operand_bank::scalar?scalar:vector;
            count=std::max(count, reg->first+reg->width);
        }
    return {scalar, vector, (vector+3u)&~3u, accumulator_first+accumulator_count};
}
}
