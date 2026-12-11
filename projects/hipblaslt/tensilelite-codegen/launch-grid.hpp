// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"
#include "entry.hpp"

namespace tensilelite::codegen {

struct GridInputs {
    BatchReadBinding flattened,tiles_x,tiles_y,split_config;
};

struct GridDecodeRegisters {
    BatchReadBinding raw_y,batch;
    Reg scalar_temp,masked_split_count,vector_quotient,vector_remainder;
};

struct OrdinaryGridExit {
    std::string_view route_join;
};

struct GroupedGridExit {
    BatchReadOperand batch_limit;
    std::string_view stop_label,continue_label;
};

using GridDecodeExit=std::variant<OrdinaryGridExit,GroupedGridExit>;

struct RawGrid {
    ReferenceProgram instructions;
    Reg raw_x,raw_y,batch,masked_split_count;
};

inline void validate_grid_decode(const GridInputs& in,const GridDecodeRegisters& r,
                                 const GridDecodeExit& exit) {
    const std::array plain{r.scalar_temp,r.masked_split_count};
    std::vector<Reg> scalar(plain.begin(),plain.end());
    for(const auto& binding:{in.flattened,in.tiles_x,in.tiles_y,in.split_config,r.raw_y,r.batch}) {
        if(binding.alias.empty()) throw std::invalid_argument("grid role requires a reference alias");
        scalar.push_back(binding.reg);
    }
    if(const auto* grouped=std::get_if<GroupedGridExit>(&exit)) {
        const auto* limit=std::get_if<Reg>(&grouped->batch_limit.value);
        if(!limit) throw std::invalid_argument("grouped grid batch bound needs a scalar register");
        scalar.push_back(*limit);
    }
    for(std::size_t i=0;i<scalar.size();++i) {
        validate_guard_scalar(scalar[i]);
        for(std::size_t j=0;j<i;++j) {
            if(scalar[i].first==scalar[j].first)
                throw std::invalid_argument("scalar grid roles overlap");
        }
    }
    for(const auto reg:{r.vector_quotient,r.vector_remainder}) {
        reg.validate();
        if(reg.bank!=Bank::Vector || reg.width!=1)
            throw std::invalid_argument("grid reciprocal needs single vector registers");
    }
    if(r.vector_quotient.first==r.vector_remainder.first)
        throw std::invalid_argument("grid reciprocal vector roles overlap");
}

inline void emit_grid_reciprocal_quotient(ReferenceProgram& out,BatchReadOperand numerator,
    BatchReadOperand denominator,Reg vector_quotient,Reg vector_remainder,Reg quotient,const std::string& note) {
    using Op=BatchReadOperand;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> values,
                        const std::string& comment) {
        emit_batch_read_instruction(out,opcode,values,comment);
    };
    const auto q=vector_quotient,remainder=vector_remainder;
    const Op exec{"exec"};
    emit("v_cvt_f32_u32",{q,denominator},note);
    emit("v_rcp_iflag_f32",{q,q},note);
    emit("v_cvt_f32_u32",{remainder,numerator},note);
    emit("v_mul_f32",{q,q,remainder},note);
    emit("v_cvt_u32_f32",{q,q},note);
    emit("v_mul_u32_u24",{remainder,q,denominator},note);
    emit("v_sub_u32",{remainder,numerator,remainder},note);
    emit("v_cmpx_eq_u32",{exec,remainder,denominator},note);
    emit("v_add_u32",{q,1,q},note);
    emit("s_mov_b64",{exec,-1},"// Reset exec");
    emit("v_cmpx_gt_u32",{exec,remainder,denominator},"// overflow happened in remainder");
    emit("v_sub_u32",{q,q,1},"// quotient - 1");
    emit("s_mov_b64",{exec,-1},"// Reset exec");
    emit("v_readfirstlane_b32",{quotient,q},"// quotient");
}

inline RawGrid emit_grid_decode(const GridInputs& in,const GridDecodeRegisters& r,const GridDecodeExit& exit) {
    validate_grid_decode(in,r,exit);
    using Op=BatchReadOperand;
    ReferenceProgram out;
    const auto flat=in.flattened.full(),tiles_x=in.tiles_x.full(),tiles_y=in.tiles_y.full();
    const auto temp=r.scalar_temp,split=r.masked_split_count;
    const auto raw_y=r.raw_y.full(),batch=r.batch.full();
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> values,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,values,std::move(comment),std::move(before));
    };
    const auto temporary="s"+std::to_string(temp.first);
    const auto numerator="s["+std::string(in.flattened.alias)+"]";
    const auto note=[&](std::string_view divisor) {
        return "// "+temporary+" = "+numerator+" / "+std::string(divisor);
    };
    emit("s_mul_i32",{temp,tiles_x,tiles_y},{},
        "/* remap wg from 1D(idxWG012) to 3D(wg2,wg1,wg0) */\n"
        "/* wg2 = idxWG012 * smallMagicNumber(1/(numWG0*numWG1)) */\n");
    emit("s_and_b32",{split,in.split_config.full(),Op{0xfff,HexImmediate{}}},"// Restore GSU");
    emit("s_mul_i32",{temp,temp,split});
    emit_grid_reciprocal_quotient(out,flat,temp,r.vector_quotient,r.vector_remainder,temp,note(temporary));
    emit("s_mov_b32",{batch,temp});
    emit("s_mul_i32",{temp,tiles_y,tiles_x},{},"/* idxWG01 = idxWG012 - wg2 * numWG0 * numWG1 */\n");
    emit("s_mul_i32",{temp,temp,batch});
    emit("s_mul_i32",{temp,temp,split});
    emit("s_sub_u32",{flat,flat,temp});
    const auto inner_note=note("s["+std::string(in.tiles_x.alias)+"]");
    const auto first=out.formats.size();
    emit_grid_reciprocal_quotient(out,flat,tiles_x,r.vector_quotient,r.vector_remainder,temp,inner_note);
    out.formats[first].before="/* wg1 = idxWG01 * smallMagicNumber(1/numWG0) */\n";
    emit("s_mov_b32",{raw_y,temp});
    emit("s_mul_i32",{temp,raw_y,tiles_x},{},"/* wg0 = idxWG01 - wg1 * numWG0 */\n");
    emit("s_sub_u32",{flat,flat,temp});
    if(const auto* ordinary=std::get_if<OrdinaryGridExit>(&exit)) {
        emit("s_branch",{Op{ordinary->route_join}});
    } else {
        const auto& grouped=std::get<GroupedGridExit>(exit);
        emit("s_cmp_ge_u32",{batch,grouped.batch_limit},{},"\n/* Early stop if wg exceed */\n");
        emit("s_cbranch_scc0",{Op{grouped.continue_label}});
        out.label(std::string(grouped.stop_label));
        out.emit("s_endpgm",{});
        out.label(std::string(grouped.continue_label));
        out.trailer="\n";
    }
    return {std::move(out),in.flattened.reg,r.raw_y.reg,r.batch.reg,r.masked_split_count};
}

}
