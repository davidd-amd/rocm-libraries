// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

namespace tensilelite::codegen::reduction_detail {

using batch_detail::hex;
using batch_detail::named;
using batch_detail::StyledOperand;

// The writer printed the same expression twice for a register pair, then
// added the lane delta at the end of the upper expression.
inline StyledOperand range(RegisterName name,unsigned offset,unsigned width,unsigned extra_zeros=0) {
    auto op=named(name,offset,width,true);
    auto& format=std::get<SymbolicRegister>(op.format);
    format.additional_zero_terms=extra_zeros;
    format.range_end_from_start=true;
    return op;
}

struct Writer : batch_detail::Writer {
    template<class... Args>
    void memory(ReferenceMemoryOffset offset,std::string comment,std::string_view opcode,Args... args) {
        op(std::move(comment),opcode,args...);
        std::get<ReferenceInstructions>(assembly.sections.back()).styles.back().memory_offset=offset;
    }
};

inline unsigned d16_staging_index(unsigned element) {
    constexpr std::array<unsigned,4> order{0,2,1,3};
    return order.at(element);
}

inline void load_half(Writer& w,const BatchReadRegisters& r,RegisterName staging,unsigned element) {
    const auto offset=element ? named(r.scalar_offsets,element-1,1,true)
        : batch_detail::operand(std::int64_t{0});
    w.memory({0,true},"G -> Reg 0_0_"+std::to_string(element)+"_0",
        element%2 ? "buffer_load_short_d16_hi" : "buffer_load_short_d16",
        named(staging,d16_staging_index(element),1,true),named(r.lane_offset,0,1,true),
        named(r.descriptor,0,4),offset);
}

} // namespace tensilelite::codegen::reduction_detail
