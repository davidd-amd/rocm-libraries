// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gsu-encoding.hpp"
#include "launch-division.hpp"

#include <limits>

namespace tensilelite::codegen {

struct SplitReadInputs {
    BatchReadBinding packed_gsu,split_index_and_count,k_extent,loop_counter;
    unsigned depth_u;
    GsuEncoding encoding;
};

struct SplitReadRegisters {
    // The scalar pair carries the first K element offset across the exit label.
    Reg offset_pair,vector_quotient,vector_remainder;
};

struct SplitReadIncrement {
    BatchReadBinding increment;
    unsigned element_bytes;
    std::optional<BatchReadBinding> k_stride{};
};

struct SplitReadIncrementInputs {
    BatchReadBinding packed_gsu;
    unsigned depth_u;
    GsuEncoding encoding;
    std::array<SplitReadIncrement,2> reads;
};

inline void validate_split_read_scalars(std::initializer_list<std::pair<Reg,unsigned>> roles) {
    for(auto role=roles.begin();role!=roles.end();++role) {
        const auto [reg,width]=*role;
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=width || reg.first%width)
            throw std::invalid_argument("split read scalar register shape");
        for(auto earlier=roles.begin();earlier!=role;++earlier) {
            const auto previous=earlier->first;
            if(reg.first<previous.first+previous.width && previous.first<reg.first+reg.width)
                throw std::invalid_argument("split read scalar roles overlap");
        }
    }
}

inline ReferenceProgram emit_split_read_offset(const SplitReadInputs& input,
    const SplitReadRegisters& registers,std::string_view coalesced_label) {
    if(!std::has_single_bit(input.depth_u) || coalesced_label.empty())
        throw std::invalid_argument("split read requires a power-of-two depth and a branch label");
    validate_split_read_scalars({{input.packed_gsu.reg,1},{input.split_index_and_count.reg,2},
        {input.k_extent.reg,1},{input.loop_counter.reg,1},{registers.offset_pair,2}});
    using Op=BatchReadOperand;
    ReferenceProgram program;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,std::string note={}) {
        emit_batch_read_instruction(program,opcode,operands,std::move(note));
    };
    const auto gsu=input.packed_gsu.full(), k=input.k_extent.full(), counter=input.loop_counter.full();
    const auto split_index=BatchReadBinding{input.split_index_and_count.reg.part(0),
                                            input.split_index_and_count.alias}.full();
    const auto count_and_remainder=input.split_index_and_count.word(1);
    const auto lo=registers.offset_pair.part(0),hi=registers.offset_pair.part(1);
    const Op depth{input.depth_u},coalesced_mask{input.encoding.coalesced_k,HexImmediate{}};
    const std::string done=std::string(coalesced_label)+"_End";

    emit("s_and_b32",{lo,gsu,coalesced_mask},"// SCC = (GSUC == 1) ?");
    emit("s_cbranch_scc1",{coalesced_label},"// branch if GSUC == 1");
    emit("s_mul_hi_u32",{hi,depth,split_index},"// gsuOffset = DepthU*GSUSumIdx");
    emit("s_mul_i32",{lo,depth,split_index},"// gsuOffset = DepthU*GSUSumIdx");
    emit("s_branch",{Op{done}});
    program.label(std::string(coalesced_label));
    const std::string loop="s["+std::string(input.loop_counter.alias)+"]";
    const std::string sum="s["+std::string(input.k_extent.alias)+"]";
    const std::string remainder="s["+std::string(input.split_index_and_count.alias)+"+1]";
    emit("s_lshr_b32",{counter,k,std::countr_zero(input.depth_u)},
         "// s[LoopCounterL] = "+sum+" / "+std::to_string(input.depth_u));
    emit("s_and_b32",{count_and_remainder,gsu,Op{input.encoding.count_mask,HexImmediate{}}},"// Restore GSU");
    emit_launch_divide_f32(program,counter,count_and_remainder,registers.vector_quotient,
        registers.vector_remainder,counter,"// "+loop+" = "+loop+" / "+remainder,
        count_and_remainder,"// "+remainder+" = "+loop+" % "+remainder);
    emit("s_mul_i32",{hi,counter,split_index},"// quotient*GSUSumIdx");
    emit("s_add_u32",{lo,1,counter},"// quotient+1");
    emit("s_add_u32",{hi,hi,count_and_remainder},"// quotient*GSUSumIdx+remainder");
    emit("s_mul_i32",{lo,lo,split_index},"// (quotient+1)*GSUSumIdx");
    emit("s_cmp_lt_u32",{split_index,count_and_remainder},"// gsuSumIdx < numIterPerWgRemainder");
    emit("s_cselect_b32",{lo,lo,hi},"// (quotient+1)*GSUSumIdx if needed");
    emit("s_mul_hi_u32",{hi,lo,depth},"// gsuOffset = DepthU*accumulatedNumOfLoopCounterL");
    emit("s_mul_i32",{lo,lo,depth},"// gsuOffset = DepthU*accumulatedNumOfLoopCounterL");
    program.label(done);
    return program;
}

inline ReferenceProgram emit_split_read_increments(const SplitReadIncrementInputs& input,Reg scratch_pair) {
    const auto& [a,b]=input.reads;
    validate_split_read_scalars({{input.packed_gsu.reg,1},{a.increment.reg,1},
        {b.increment.reg,1},{scratch_pair,2}});
    using Op=BatchReadOperand;
    const auto lo=scratch_pair.part(0),hi=scratch_pair.part(1);
    const auto gsu=input.packed_gsu.full();
    ReferenceProgram program;
    for(unsigned tensor=0;tensor<input.reads.size();++tensor) {
        const auto& read=input.reads[tensor];
        const auto bytes=std::uint64_t{read.element_bytes}*input.depth_u;
        if(bytes==0 || bytes>std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("split read increment needs a positive 32-bit byte count");
        if(read.k_stride)
            validate_split_read_scalars({{read.k_stride->reg,1},{a.increment.reg,1},
                {b.increment.reg,1},{scratch_pair,2}});
        const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                            std::string note,std::string before={}) {
            emit_batch_read_instruction(program,opcode,operands,std::move(note),std::move(before));
        };
        const auto increment=read.increment.word(0);
        const Op base_bytes{static_cast<std::int64_t>(bytes)};
        const std::string tensor_name=tensor==0?"A":"B";
        const std::string before=tensor==0?"/* global read addresses: increments a */\n"
                                          :"\n/* global read addresses: increments b */\n";
        emit("s_and_b32",{hi,gsu,Op{input.encoding.count_mask,HexImmediate{}}},"// Restore GSU",before);
        emit("s_mov_b32",{increment,base_bytes},"// GSU*DepthU*Bpe*MI_dim(1)");
        emit("s_mul_i32",{hi,hi,increment},"// GSU*DepthU*Bpe*MI_dim(1)");
        emit("s_and_b32",{lo,gsu,Op{input.encoding.coalesced_k,HexImmediate{}}},"// SCC = (GSUC == 1) ?");
        if(read.k_stride) {
            emit("s_cmov_b32",{hi,base_bytes},"// DepthU*Bpe if GSUC = 1");
            emit("s_mul_i32",{increment,hi,read.k_stride->full()},"// incr"+tensor_name+" unrollIdx)");
        } else {
            emit("s_cselect_b32",{increment,increment,hi},"// incr"+tensor_name+" (unrollIdx)");
        }
    }
    return program;
}

}
