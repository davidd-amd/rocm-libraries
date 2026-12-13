// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gsu-encoding.hpp"
#include "launch-division.hpp"
#include "tile-count.hpp"

#include <bit>

namespace tensilelite::codegen {

struct SplitCountBindings {
    BatchReadBinding effective_k,packed_gsu,split_index_remainder,loop_count,original_loop_count;
};

struct SplitCountScratch {
    Reg full_scalar,full_quotient,full_remainder;
    Reg tail_quotient,tail_dividend,tail_divisor,tail_vquotient,tail_vremainder;
};

struct SplitCountInputs {
    unsigned depth_u;
    GsuEncoding encoding;
    std::string_view full_done,coalesced_tail,tail_done;
    TileCountLowering lower_full_tile_count = nullptr;
};

struct SplitCountPrograms {
    ReferenceProgram full_count,tail_count;
    Reg loop_count,original_loop_count,split_remainder;
};

inline void validate_split_counts(const SplitCountBindings& bindings,const SplitCountInputs& in,
                                  const SplitCountScratch& scratch) {
    const std::array base{bindings.effective_k,bindings.packed_gsu,bindings.split_index_remainder,
                          bindings.loop_count,bindings.original_loop_count};
    const auto overlaps=[](Reg a,Reg b) {
        return a.first<b.first+b.width && b.first<a.first+a.width;
    };
    for(std::size_t i=0;i<base.size();++i) {
        const auto reg=base[i].reg;
        const unsigned width=i==2?2u:1u;
        reg.validate();
        if(base[i].alias.empty() || reg.bank!=Bank::Scalar || reg.width!=width || reg.first%width)
            throw std::invalid_argument("split count requires aligned scalar bindings and aliases");
        for(std::size_t j=0;j<i;++j)
            if(overlaps(reg,base[j].reg))
                throw std::invalid_argument("split count scalar bindings overlap");
    }
    const auto validate_scratch=[&](std::span<const Reg> regs,Bank bank) {
        for(std::size_t i=0;i<regs.size();++i) {
            const auto reg=regs[i];
            reg.validate();
            if(reg.bank!=bank || reg.width!=1)
                throw std::invalid_argument("split count scratch expects scalar or vector dwords");
            for(std::size_t j=0;j<i;++j)
                if(overlaps(reg,regs[j]))
                    throw std::invalid_argument("split count scratch roles overlap");
            if(bank==Bank::Scalar)
                for(const auto binding:base)
                    if(overlaps(reg,binding.reg))
                        throw std::invalid_argument("split count scratch overlaps a live scalar binding");
        }
    };
    validate_scratch(std::array{scratch.full_scalar},Bank::Scalar);
    validate_scratch(std::array{scratch.full_quotient,scratch.full_remainder},Bank::Vector);
    validate_scratch(std::array{scratch.tail_quotient,scratch.tail_dividend,scratch.tail_divisor},Bank::Scalar);
    validate_scratch(std::array{scratch.tail_vquotient,scratch.tail_vremainder},Bank::Vector);

    const auto& encoding=in.encoding;
    if(!std::has_single_bit(in.depth_u) || !encoding.count_mask ||
       (encoding.count_mask&(encoding.count_mask+1)) ||
       !std::has_single_bit(encoding.coalesced_k) || (encoding.count_mask&encoding.coalesced_k))
        throw std::invalid_argument("invalid split count depth, count mask or coalesced flag");
    const std::array labels{in.full_done,in.coalesced_tail,in.tail_done};
    for(std::size_t i=0;i<labels.size();++i)
        if(labels[i].empty() || std::ranges::find(labels.begin(),labels.begin()+i,labels[i])!=labels.begin()+i)
            throw std::invalid_argument("split count needs distinct labels");
}

inline SplitCountPrograms emit_split_counts(const SplitCountBindings& bindings,const SplitCountInputs& in,
                                            const SplitCountScratch& scratch) {
    validate_split_counts(bindings,in,scratch);
    using Op=BatchReadOperand;
    SplitCountPrograms result{{},{},bindings.loop_count.reg,bindings.original_loop_count.reg,
                              bindings.split_index_remainder.reg.part(1)};
    const auto packed=bindings.packed_gsu.full();
    const auto effective_k=bindings.effective_k.word(0);
    const auto loop_count=bindings.loop_count.full();
    const auto index=Op{bindings.split_index_remainder.reg.part(0),
                        ReferenceRegister{std::string(bindings.split_index_remainder.alias)}};
    const auto remainder=bindings.split_index_remainder.word(1);
    const Op mask{in.encoding.count_mask,HexImmediate{}};
    const Op shift{std::countr_zero(in.depth_u)};
    const auto loop_text="s["+std::string(bindings.loop_count.alias)+"]";
    const auto k_text="s["+std::string(bindings.effective_k.alias);
    const auto rem_text="s["+std::string(bindings.split_index_remainder.alias)+"+1]";
    const auto depth=std::to_string(in.depth_u);
    const Op full_scratch{scratch.full_scalar};

    auto& full=result.full_count;
    const auto emit_full=[&](std::string_view opcode,std::initializer_list<Op> operands,
                             std::string comment={},std::string before={}) {
        emit_batch_read_instruction(full,opcode,operands,std::move(comment),std::move(before));
    };
    const auto lowered=in.lower_full_tile_count?
        in.lower_full_tile_count(in.depth_u,bindings.loop_count.reg.first,bindings.effective_k.reg.first):
        TileCountInstruction{"s_lshr_b32",static_cast<unsigned>(std::countr_zero(in.depth_u))};
    emit_full(lowered.opcode,{loop_count,effective_k,Op{lowered.shift}},"// "+loop_text+" = "+k_text+"+0] / "+depth,
              "/* declare loop num iterations */\n");
    emit_full("s_and_b32",{full_scratch,packed,mask},"// Restore GSU");
    emit_full("s_cmp_eq_u32",{full_scratch,1},"// GSU == 1 ?");
    emit_full("s_cbranch_scc1",{in.full_done},"// branch if GSU == 1");
    emit_full("s_and_b32",{remainder,packed,mask},"// Restore GSU");
    emit_launch_divide_f32(full,loop_count,remainder,scratch.full_quotient,scratch.full_remainder,loop_count,
                          "// "+loop_text+" = "+loop_text+" / "+rem_text,remainder,
                          "// "+rem_text+" = "+loop_text+" % "+rem_text);
    emit_full("s_add_u32",{full_scratch,1,loop_count},"// tmp<-numIterMyWg+1");
    emit_full("s_cmp_lt_u32",{index,remainder},"// gsuSumIdx < numIterPerWgRemainder");
    emit_full("s_cmov_b32",{loop_count,full_scratch},"// numIterMyWg++ if needed");
    full.label(std::string(in.full_done));
    emit_full("s_mov_b32",{bindings.original_loop_count.full(),loop_count},"// copy loop counter");

    auto& tail=result.tail_count;
    const Op q{scratch.tail_quotient},numerator{scratch.tail_dividend},denominator{scratch.tail_divisor};
    const auto q_text="s"+std::to_string(scratch.tail_quotient.first);
    const auto n_text="s"+std::to_string(scratch.tail_dividend.first);
    const auto d_text="s"+std::to_string(scratch.tail_divisor.first);
    const auto emit_tail=[&](std::string_view opcode,std::initializer_list<Op> operands,
                             std::string comment={},std::string before={}) {
        emit_batch_read_instruction(tail,opcode,operands,std::move(comment),std::move(before));
    };
    emit_tail("s_and_b32",{loop_count,in.depth_u-1,effective_k},"// "+loop_text+" = "+k_text+"+0] % "+depth,
              "// numIterL = LOCAL_SPLITU * min(sizeL % LOCAL_DEPTHU, DEPTHU / LOCAL_SPLITU)\n");
    emit_tail("s_and_b32",{q,packed,Op{in.encoding.coalesced_k,HexImmediate{}}},"// SCC = (GSUC == 1) ?");
    emit_tail("s_cbranch_scc1",{in.coalesced_tail},"// branch if GSUC == 1");
    emit_tail("s_cmp_lg_u32",{index,remainder},"// gsuSumIdx == numIterPerWgRemainder");
    emit_tail("s_cmov_b32",{loop_count,0},"// numIter=0 if gsuSimIdx != numIterPerWgRemainder");
    emit_tail("s_branch",{in.tail_done});
    tail.label(std::string(in.coalesced_tail));
    emit_tail("s_lshr_b32",{numerator,bindings.effective_k.full(),shift},"// "+n_text+" = "+k_text+"] / "+depth);
    emit_tail("s_and_b32",{denominator,packed,mask},"// Restore GSU");
    emit_launch_divide_f32(tail,numerator,denominator,scratch.tail_vquotient,scratch.tail_vremainder,q,
                          "// "+q_text+" = "+n_text+" / "+d_text,remainder,
                          "// "+rem_text+" = "+n_text+" % "+d_text);
    emit_tail("s_sub_u32",{numerator,denominator,1},"// GSU-1");
    emit_tail("s_cmp_eq_u32",{q,0},"// quotient == 0");
    emit_tail("s_cselect_b32",{q,remainder,numerator},
              "// lastWg = (quotient==0) ? numIterPerWgRemainder : GSU-1");
    emit_tail("s_cmp_lg_u32",{index,q},"// gsuSumIdx == lastWg");
    emit_tail("s_cmov_b32",{loop_count,0},"// numIter=0 if gsuSumIdx != lastWg");
    tail.label(std::string(in.tail_done));
    return result;
}

}
