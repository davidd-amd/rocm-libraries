// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gsu-encoding.hpp"
#include "launch-grid.hpp"
#include "launch-wgm.hpp"

#include <bit>

namespace tensilelite::codegen {

struct SplitCoordinatesRegisters {
    // The split index is the low word of an aligned scalar pair cleared on the one-split path.
    BatchReadBinding split_index_pair,log2_bpe_c,log2_bpe_d;
    // One scalar word and two distinct vector words. They are scratch within this region.
    Reg count_and_flags,vector_quotient,vector_remainder;
};

struct SplitCoordinateNames {
    std::string_view raw_y,single,round_robin,round_robin_end,done;
};

struct SplitCoordinates {
    ReferenceProgram instructions;
    Reg split_index,masked_split_count;
    NormalizedTileY normalized_y;
    Reg raw_x,batch,log2_bpe_c,log2_bpe_d;
};

constexpr bool valid_split_coordinate_encoding(GsuEncoding encoding) {
    const auto count=encoding.count_mask,rr=encoding.round_robin_workgroups;
    const auto coalesced=encoding.coalesced_k;
    return count && !(count&(count+1)) && std::has_single_bit(rr) && std::has_single_bit(coalesced)
        && !(count&(rr|coalesced)) && rr!=coalesced;
}

inline void validate_split_coordinates(const RawGrid& raw,BatchReadBinding tile_count_y,
    BatchReadBinding packed_gsu,const SplitCoordinatesRegisters& regs,
    const SplitCoordinateNames& names,GsuEncoding encoding,unsigned log2_bpe_c,unsigned log2_bpe_d) {
    if(regs.split_index_pair.reg.bank!=Bank::Scalar || regs.split_index_pair.reg.width!=2 ||
       regs.split_index_pair.reg.first%2)
        throw std::invalid_argument("split index needs an aligned scalar pair");
    const std::array scalars{raw.raw_x,raw.raw_y,raw.batch,raw.masked_split_count,
        tile_count_y.reg,packed_gsu.reg,regs.split_index_pair.reg.part(0),
        regs.split_index_pair.reg.part(1),regs.log2_bpe_c.reg,regs.log2_bpe_d.reg,regs.count_and_flags};
    for(std::size_t i=0;i<scalars.size();++i) {
        validate_guard_scalar(scalars[i]);
        for(std::size_t j=0;j<i;++j)
            if(scalars[i].first==scalars[j].first)
                throw std::invalid_argument("split-coordinate scalar roles overlap");
    }

    const std::array labels{names.single,names.round_robin,names.round_robin_end,names.done};
    for(std::size_t i=0;i<labels.size();++i) {
        if(labels[i].empty())
            throw std::invalid_argument("split-coordinate branch label is empty");
        for(std::size_t j=0;j<i;++j)
            if(labels[i]==labels[j])
                throw std::invalid_argument("split-coordinate branch labels must differ");
    }
    if(!valid_split_coordinate_encoding(encoding))
        throw std::invalid_argument("invalid split-coordinate bit layout");
    if(log2_bpe_c>=32 || log2_bpe_d>=32)
        throw std::invalid_argument("split-coordinate element size exceeds one dword");
}

inline SplitCoordinates emit_split_coordinates(const RawGrid& raw,BatchReadBinding tile_count_y,
    BatchReadBinding packed_gsu,const SplitCoordinatesRegisters& regs,
    const SplitCoordinateNames& names,GsuEncoding encoding,unsigned log2_bpe_c,unsigned log2_bpe_d) {
    validate_split_coordinates(raw,tile_count_y,packed_gsu,regs,names,encoding,log2_bpe_c,log2_bpe_d);

    using Op=BatchReadOperand;
    ReferenceProgram out;
    const auto op=[&](BatchReadBinding binding) {
        return wgm_register(binding.reg,binding.alias);
    };
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(comment),std::move(before));
    };
    const auto mask=Op{encoding.count_mask,HexImmediate{}};
    const auto packed=op(packed_gsu);
    const auto scratch=Op{regs.count_and_flags};
    const auto y=wgm_register(raw.raw_y,names.raw_y);
    const auto split_index_reg=regs.split_index_pair.reg.part(0);
    const auto split=wgm_register(split_index_reg,regs.split_index_pair.alias);

    const auto divide=[&](const Op& divisor,const Op& quotient,const Op& remainder) {
        const auto numerator_name=wgm_register_spelling(y);
        const auto divisor_name=wgm_register_spelling(divisor);
        const auto quotient_note="// "+wgm_register_spelling(quotient)+" = "+numerator_name+" / "+divisor_name;
        const auto remainder_note="// "+wgm_register_spelling(remainder)+" = "+numerator_name+" % "+divisor_name;
        emit_launch_divide_f32(out,y,divisor,regs.vector_quotient,regs.vector_remainder,
                              quotient,quotient_note,remainder,remainder_note);
    };
    const auto set_element_sizes=[&] {
        emit("s_mov_b32",{op(regs.log2_bpe_c),log2_bpe_c});
        emit("s_mov_b32",{op(regs.log2_bpe_d),log2_bpe_d});
    };

    emit("s_and_b32",{scratch,packed,mask},"// Restore GSU",
         "/* global read addresses: work-group */\n/* graWorkGroup mapping */\n");
    emit("s_cmp_eq_u32",{scratch,1},"// GSU == 1 ?");
    emit("s_cbranch_scc1",{Op{names.single}},"// branch if GSU == 1");
    emit("s_and_b32",{scratch,packed,Op{encoding.round_robin_workgroups,HexImmediate{}}},
         "// SCC = (GSUWGMRR == 1) ?","// GSU-not-WGMapRR :nwg1 = (size1J + MT1J - 1) / MT1J;\n");
    emit("s_cbranch_scc1",{Op{names.round_robin}},"// branch if GSUWGMRR == 1");
    emit("s_and_b32",{scratch,packed,mask},"// Restore GSU");
    divide(scratch,y,split);
    emit("s_branch",{Op{names.round_robin_end}});

    out.label(std::string(names.round_robin));
    divide(op(tile_count_y),split,y);

    out.label(std::string(names.round_robin_end));
    set_element_sizes();
    emit("s_branch",{Op{names.done}});

    out.label(std::string(names.single));
    emit("s_mov_b64",{op(regs.split_index_pair),0},"// Set GSUSumIdx to 0");
    set_element_sizes();
    out.label(std::string(names.done));

    return {std::move(out),split_index_reg,raw.masked_split_count,NormalizedTileY{raw.raw_y},
        raw.raw_x,raw.batch,regs.log2_bpe_c.reg,regs.log2_bpe_d.reg};
}

}
