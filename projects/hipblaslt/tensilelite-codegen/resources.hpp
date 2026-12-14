// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "kernel.hpp"
#include "resource-usage.hpp"
namespace tensilelite::codegen {
inline ResourceUsage resources(const Sequence& body,unsigned accumulator_first,unsigned accumulator_count) {
    unsigned scalar=0,vector=0;
    for(const auto& node:body.nodes()) if(const auto* instruction=std::get_if<Instruction>(&node))
        for(const auto& operand:instruction->operands) if(const auto* reg=std::get_if<Reg>(&operand)) {
            reg->validate();
            auto& count=reg->bank==Bank::Scalar?scalar:vector;
            count=std::max(count,reg->first+reg->width);
        }
    return {scalar,vector,(vector+3u)&~3u,accumulator_first+accumulator_count};
}
}
