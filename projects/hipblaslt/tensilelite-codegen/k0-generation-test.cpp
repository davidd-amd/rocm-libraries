// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation.hpp"

#include <cassert>

int main() {
    namespace kernel=tensilelite::kernel;
    const auto result=kernel::generate(kernel::k0_request);
    const auto& generated=std::get<kernel::generated>(result);
    assert(generated.source.name=="kernel.s");
    assert(generated.source.text.find(".globl "+generated.info.symbol+"\n")!=std::string::npos);
    const auto& layout=generated.info.arguments;
    assert(layout.slots.size()==33 && layout.segment_bytes==176 && layout.segment_alignment==8);
    assert(layout.slots[8].argument.name=="A" && layout.slots[8].offset==32);
    assert(layout.slots[16].argument.name=="D" && layout.slots[16].offset==72);
    assert(generated.info.registers.scalar==76 && generated.info.registers.vector==27);
    assert(generated.info.registers.accumulator_count==4 && generated.info.group_segment_bytes==12672);

    auto invalid=kernel::k0_request;
    invalid.solution_index=1;
    assert(std::get<kernel::diagnostic>(kernel::generate(invalid)).code==kernel::error_code::unsupported_solution);
    invalid.processor=static_cast<kernel::target>(-1);
    assert(std::get<kernel::diagnostic>(kernel::generate(invalid)).code==kernel::error_code::unsupported_target);
}
