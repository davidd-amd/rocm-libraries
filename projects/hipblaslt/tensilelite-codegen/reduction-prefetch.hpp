// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"
#include "entry.hpp"

namespace tensilelite::codegen {

struct PrefetchTensor {
    BatchReadBinding staging, vector_offset, descriptor, scalar_offsets;
};

inline void emit_prefetch_access(ReferenceProgram& program,const PrefetchTensor& tensor,unsigned access) {
    constexpr std::array staging_words{0u,2u,1u,3u};
    constexpr std::array widths{4u,1u,4u,3u};
    const std::array registers{tensor.staging.reg,tensor.vector_offset.reg,
                               tensor.descriptor.reg,tensor.scalar_offsets.reg};
    for(std::size_t i=0;i<registers.size();++i) {
        const auto reg=registers[i];
        reg.validate();
        if(reg.width!=widths[i] || reg.bank!=(i<2?Bank::Vector:Bank::Scalar))
            throw std::invalid_argument("prefetch register shape");
    }
    if(access>=staging_words.size() || tensor.descriptor.reg.first%4)
        throw std::invalid_argument("prefetch lane or descriptor alignment");

    const auto destination=tensor.staging.word(staging_words[access]);
    const auto vector_offset=tensor.vector_offset.full(true);
    const auto descriptor=tensor.descriptor.full();
    const auto scalar_offset=access?tensor.scalar_offsets.word(access-1):BatchReadOperand{0};
    program.emit(access%2?"buffer_load_short_d16_hi":"buffer_load_short_d16",
                 {destination.value,vector_offset.value,descriptor.value,scalar_offset.value},{
                     .comment="// G -> Reg 0_0_"+std::to_string(access)+"_0",
                     .operands={destination.display,vector_offset.display,descriptor.display,scalar_offset.display},
                     .instruction_modifier="offen offset:0"});
}

inline ReferenceProgram emit_first_prefetch(const std::array<PrefetchTensor,2>& tensors,
                                            BatchReadBinding loop_count,std::string_view shadow_start) {
    validate_guard_scalar(loop_count.reg);
    ReferenceProgram out;
    emit_batch_read_instruction(out,"s_cmp_eq_u32",{loop_count.full(),0},"// at last iteration?",
        "/* local read addresses: init pointers a */\n\n/* localReadInitPointers */\n"
                "/* local read addresses: init pointers b */\n\n/* localReadInitPointers */\n\n"
                "/* prefetch: global -> local */\n");
    out.emit("s_setprio",{std::int64_t{0}},{.comment="// optimization store"});
    out.emit("s_cbranch_scc1",{std::string(shadow_start)},{
        .comment="// skip to ShadowInitStart iter b/c numIter==0"});
    for(const auto& tensor:tensors)
        for(unsigned access=0;access<4;++access) emit_prefetch_access(out,tensor,access);
    out.trailer="\n";
    return out;
}

inline ReferenceProgram emit_shadow_init(std::string_view label,unsigned argument_delay) {
    ReferenceProgram out;
    out.label(std::string(label));
    out.emit("s_nop",{std::int64_t{argument_delay}},{
        .comment="// alpha >= numSgprPreload, wait for kern args before"});
    return out;
}

}
