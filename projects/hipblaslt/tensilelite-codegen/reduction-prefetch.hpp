// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"
#include "entry.hpp"

namespace tensilelite::codegen {

struct PrefetchTensor {
    BatchReadBinding staging, vector_offset, descriptor, scalar_offsets;
};

inline unsigned scalar_prefetch_word(unsigned access,unsigned staging_words) {
    if((staging_words!=4 && staging_words!=8) || access>=staging_words)
        throw std::invalid_argument("unsupported scalar reduction access");
    return access/2+(access%2)*(staging_words/2);
}

inline void emit_prefetch_access(ReferenceProgram& program,const PrefetchTensor& tensor,unsigned access) {
    const auto destination_word=scalar_prefetch_word(access,tensor.staging.reg.width);
    const std::array widths{tensor.staging.reg.width,1u,4u,tensor.staging.reg.width-1};
    const std::array registers{tensor.staging.reg,tensor.vector_offset.reg,
                               tensor.descriptor.reg,tensor.scalar_offsets.reg};
    for(std::size_t i=0;i<registers.size();++i) {
        const auto reg=registers[i];
        reg.validate();
        if(reg.width!=widths[i] || reg.bank!=(i<2?Bank::Vector:Bank::Scalar))
            throw std::invalid_argument("prefetch register shape");
    }
    if(tensor.descriptor.reg.first%4)
        throw std::invalid_argument("prefetch lane or descriptor alignment");

    const auto destination=tensor.staging.word(destination_word);
    const auto vector_offset=tensor.vector_offset.full(true);
    const auto descriptor=tensor.descriptor.full();
    const auto scalar_offset=access?tensor.scalar_offsets.word(access-1):BatchReadOperand{0};
    program.emit(access%2?"buffer_load_short_d16_hi":"buffer_load_short_d16",
                 {destination.value,vector_offset.value,descriptor.value,scalar_offset.value},{
                     .comment="// G -> Reg 0_0_"+std::to_string(access)+"_0",
                     .operands={destination.display,vector_offset.display,descriptor.display,scalar_offset.display},
                     .instruction_modifier="offen offset:0"});
}

inline void emit_first_prefetch_guard(ReferenceProgram& out,BatchReadBinding loop_count,
                                     std::string_view shadow_start,bool use_store_priority) {
    validate_guard_scalar(loop_count.reg);
    emit_batch_read_instruction(out,"s_cmp_eq_u32",{loop_count.full(),0},"// at last iteration?",
        "/* local read addresses: init pointers a */\n\n/* localReadInitPointers */\n"
                "/* local read addresses: init pointers b */\n\n/* localReadInitPointers */\n\n"
                "/* prefetch: global -> local */\n");
    if(use_store_priority)
        out.emit("s_setprio",{std::int64_t{0}},{.comment="// optimization store"});
    out.emit("s_cbranch_scc1",{std::string(shadow_start)},{
        .comment="// skip to ShadowInitStart iter b/c numIter==0"});
}

inline ReferenceProgram emit_first_prefetch(const std::array<PrefetchTensor,2>& tensors,
                                            BatchReadBinding loop_count,std::string_view shadow_start) {
    ReferenceProgram out;
    emit_first_prefetch_guard(out,loop_count,shadow_start,true);
    for(const auto& tensor:tensors)
        for(unsigned access=0;access<tensor.staging.reg.width;++access) emit_prefetch_access(out,tensor,access);
    out.trailer="\n";
    return out;
}

struct VectorPrefetchTensor {
    BatchReadBinding staging, vector_offsets, descriptor, local_write;
    unsigned words_per_access, lds_byte_stride;

    void validate() const {
        for(const auto binding : {staging, vector_offsets, descriptor, local_write})
            binding.reg.validate();
        if(words_per_access != 2 && words_per_access != 4)
            throw std::invalid_argument("vector prefetch needs two or four dwords per access");
        if(staging.reg.bank != Bank::Vector || vector_offsets.reg.bank != Bank::Vector ||
           staging.reg.width != vector_offsets.reg.width * words_per_access ||
           local_write.reg.bank != Bank::Vector || local_write.reg.width != 1 ||
           descriptor.reg.bank != Bank::Scalar || descriptor.reg.width != 4 || descriptor.reg.first % 4)
            throw std::invalid_argument("vector prefetch register shape");
        if(vector_offsets.reg.width > 1 &&
           (lds_byte_stride < words_per_access * sizeof(std::uint32_t) || lds_byte_stride % 4 ||
            std::uint64_t{lds_byte_stride} * (vector_offsets.reg.width - 1) > 0xffff))
            throw std::invalid_argument("vector prefetch LDS byte stride");
    }

    BatchReadOperand staging_access(unsigned access) const {
        const auto first = access * words_per_access;
        return {Reg{Bank::Vector,staging.reg.first+first,words_per_access},
                ReferenceRegister{std::string(staging.alias),first,true,{},true}};
    }
};

inline void emit_vector_prefetch_access(ReferenceProgram& out,const VectorPrefetchTensor& tensor,
                                        unsigned access,std::string before={}) {
    const auto opcode=tensor.words_per_access==2 ? "buffer_load_dwordx2" : "buffer_load_dwordx4";
    const auto destination=tensor.staging_access(access);
    const auto offset=tensor.vector_offsets.word(access);
    const auto descriptor=tensor.descriptor.full();
    out.emit(opcode,{destination.value,offset.value,descriptor.value,std::int64_t{0}},{
        .before=std::move(before),
        .comment="// G -> Reg 0_0_"+std::to_string(access)+"_0",
        .operands={destination.display,offset.display,descriptor.display},
        .instruction_modifier="offen offset:0"});
}

inline void emit_vector_prefetch_loads(ReferenceProgram& out,const std::array<VectorPrefetchTensor,2>& tensors,
                                       std::array<std::string_view,2> headings={}) {
    for(unsigned side=0;side<tensors.size();++side) {
        const auto& tensor=tensors[side];
        tensor.validate();
        for(unsigned access=0;access<tensor.vector_offsets.reg.width;++access)
            emit_vector_prefetch_access(out,tensor,access,access==0?std::string(headings[side]):std::string{});
    }
}

inline ReferenceProgram emit_first_vector_prefetch(const std::array<VectorPrefetchTensor,2>& tensors,
    BatchReadBinding loop_count,std::string_view shadow_start) {
    ReferenceProgram out;
    emit_first_prefetch_guard(out,loop_count,shadow_start,false);
    emit_vector_prefetch_loads(out,tensors);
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
