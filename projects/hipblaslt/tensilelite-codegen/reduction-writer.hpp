// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

namespace tensilelite::codegen {

struct ReductionReadLayout {
    std::array<unsigned,2> step_elements{16,512}, step_bytes{32,1152};
    unsigned b_lane_bytes=64;
    std::array<unsigned,2> tile{32,32};
};

} // namespace tensilelite::codegen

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

inline unsigned d16_staging_index(unsigned element,unsigned count) {
    return element/2+(element%2)*(count/2);
}

inline unsigned global_read_count(const BatchReadRegisters& reads) {
    if (!reads.vector_coordinates) {
        const auto offsets=reads.scalar_offsets.range;
        offsets.validate();
        if (offsets.bank!=Bank::Scalar || !scalar_read_offset_width(offsets.width))
            throw std::invalid_argument("invalid scalar prefetch offsets");
        return offsets.width+1;
    }
    const auto slots=reads.lane_offset.range.width;
    reads.lane_offset.range.validate();
    if (reads.lane_offset.range.bank!=Bank::Vector || (slots!=1 && slots!=2))
        throw std::invalid_argument("invalid vector prefetch offsets");
    return slots;
}

inline unsigned staging_width(const BatchReadRegisters& reads) {
    return reads.vector_coordinates ? 4 : global_read_count(reads);
}

inline void load_half(Writer& w,const BatchReadRegisters& r,RegisterName staging,unsigned element) {
    const auto offset=element ? named(r.scalar_offsets,element-1,1,true)
        : batch_detail::operand(std::int64_t{0});
    w.memory({0,true},"G -> Reg 0_0_"+std::to_string(element)+"_0",
        element%2 ? "buffer_load_short_d16_hi" : "buffer_load_short_d16",
        named(staging,d16_staging_index(element,staging.range.width),1,true),named(r.lane_offset,0,1,true),
        named(r.descriptor,0,4),offset);
}

inline void input_load(Writer& w,const BatchReadRegisters& reads,RegisterName staging,unsigned i) {
    if (!reads.vector_coordinates) {
        load_half(w,reads,staging,i);
        return;
    }
    const unsigned dwords=4/global_read_count(reads);
    w.memory({0,true},"G -> Reg 0_0_"+std::to_string(i)+"_0",
        dwords==2 ? "buffer_load_dwordx2" : "buffer_load_dwordx4",
        range(staging,i*dwords,dwords),named(reads.lane_offset,i,1,true),named(reads.descriptor,0,4),0);
}

inline void input_lds_write(Writer& w,RegisterName address,RegisterName staging,unsigned tensor,
    unsigned i,unsigned pitch,unsigned bank,const BatchReadRegisters& reads) {
    const auto index=std::to_string(i);
    const auto offset=i*pitch;
    const auto terms=tensor==0 ? "(0*LSCA)*(MT0I+PAD) + ("+index+"*LSPA)"
                               : "(0*LSCB) + ("+index+"*LSPB)(*MT1J+PAD)";
    const auto comment=std::string(tensor==0 ? "lwoA" : "lwoB")+"_0_0_"+index+"_0 = "+terms+
        " = "+std::to_string(offset)+" sync LDS"+std::to_string(bank);
    const auto dst=named(address,0,1,true);
    if (reads.vector_coordinates) {
        const unsigned dwords=4/global_read_count(reads);
        w.memory({offset},comment,dwords==2 ? "ds_write_b64" : "ds_write_b128",
            dst,range(staging,i*dwords,dwords));
    } else {
        w.memory({offset},comment,i%2 ? "ds_write_b16_d16_hi" : "ds_write_b16",
            dst,named(staging,d16_staging_index(i,staging.range.width),1,true));
    }
}

inline void lds_sync(Writer& w,std::string_view message,unsigned threads,bool skip_force_wait_comment=true) {
    if (threads==64) {
        w.assembly.sections.emplace_back(ReferenceComment{"Skip barrier: NumThreads=64"+std::string(message),
            ReferenceCommentStyle::line});
        return;
    }
    if (skip_force_wait_comment)
        w.assembly.sections.emplace_back(ReferenceComment{"Skip force waitcnt0",ReferenceCommentStyle::line});
    w.op(std::string(message),"s_barrier");
}

inline void packed_local_reads(Writer& w,RegisterName a,RegisterName b,RegisterName b_high,
    RegisterName read_a,RegisterName read_b,const ReductionReadLayout& layout,
    unsigned buffer,unsigned lds_bank,std::string_view before_b={}) {
    if (buffer>1 || lds_bank>1) throw std::invalid_argument("LDS pipeline buffer");
    const auto desc=[&](unsigned tensor,unsigned i) {
        return "L -> Reg lro="+std::to_string(layout.step_elements[tensor]*buffer)+
            " swapByteOffset=0 ti="+std::to_string(layout.tile[tensor])+
            " vIdx=0 eIdx=0 rIdx="+std::to_string(i)+
            " oIdx=0 buffer="+std::to_string(buffer)+" iui=0 sync LDS"+std::to_string(lds_bank);
    };
    w.memory({layout.step_bytes[0]*buffer},desc(0,0),"ds_read_b64",range(a,0,2),named(read_a,0,1,true));
    if (!before_b.empty()) w.block(std::string(before_b));
    for (unsigned i=0;i<4;++i) {
        const bool high=i%2!=0;
        w.memory({layout.step_bytes[1]*buffer+i*layout.b_lane_bytes},desc(1,i),
            high ? "ds_read_u16_d16_hi" : "ds_read_u16",named(high ? b_high : b,i/2,1,true),named(read_b,0,1,true));
    }
}

} // namespace tensilelite::codegen::reduction_detail
