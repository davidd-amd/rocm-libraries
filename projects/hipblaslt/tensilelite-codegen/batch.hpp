// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "entry.hpp"
namespace tensilelite::codegen {
namespace batch_detail {
inline constexpr std::int64_t pointer_array_entry_bytes=8;
template<class emitter_type, class register_type>
void pointer_slot_index(const emitter_type& emit, register_type displacement, register_type batch, bool scale_first) {
    if (scale_first)
        emit("s_mul_i32", displacement, pointer_array_entry_bytes, batch);
    else
        emit("s_mul_i32", displacement, batch, pointer_array_entry_bytes);
}
}
inline instruction_sequence pointer_array_base(register_operand base, register_operand byte_offset, register_operand batch, register_operand scratch) {
    const std::array roles{base, byte_offset, batch, scratch};
    for(std::size_t i=0;i<roles.size();++i) {
        const auto r=roles[i]; r.validate();
        if(r.bank!=operand_bank::scalar || r.width!=(i==2?1u:2u) || (r.width==2 && r.first%2))
            throw std::invalid_argument("pointer-array register shape");
        for(std::size_t j=0;j<i;++j)
            if(r.first<roles[j].first+roles[j].width && roles[j].first<r.first+r.width)
                throw std::invalid_argument("pointer-array register overlap");
    }
    instruction_sequence out;
    const auto emit=[&](std::string_view opcode, auto dest, auto lhs, auto rhs) {
        out.emit(opcode, {dest, lhs, rhs});
    };
    batch_detail::pointer_slot_index(emit, scratch.part(0), batch, false);
    out.emit("s_mov_b32", {scratch.part(1), std::int64_t(0)});
    out.emit("s_add_u32", {scratch.part(0), scratch.part(0), base.part(0)});
    out.emit("s_addc_u32", {scratch.part(1), scratch.part(1), base.part(1)});
    out.emit("s_load_dwordx2", {base, scratch, std::int64_t(0)});
    out.emit("s_waitcnt", {std::string("lgkmcnt(0)")});
    out.emit("s_add_u32", {base.part(0), base.part(0), byte_offset.part(0)});
    out.emit("s_addc_u32", {base.part(1), base.part(1), byte_offset.part(1)});
    return out;
}
}
