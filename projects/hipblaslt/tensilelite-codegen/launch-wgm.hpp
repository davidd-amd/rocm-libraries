// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "launch-division.hpp"

namespace tensilelite::codegen {

struct NormalizedTileY {
    explicit constexpr NormalizedTileY(Reg value) : reg(value) {}
    Reg reg;
};

struct WorkgroupMapNames {
    std::string_view raw_x,normalized_y,groups_x,groups_y,mapping,positive,done;
};

struct WorkgroupMapInputs {
    Reg packed_mapping,groups_x,groups_y;
    WorkgroupMapNames names;
};

struct WorkgroupMapRegisters {
    Reg factor,block,per_block,partial,serial;
    Reg reciprocal,numerator; // Adjacent VGPR pairs for the shared divider.
};

struct MappedTile {
    ReferenceProgram instructions;
    Reg x,y,batch;
};

inline BatchReadOperand wgm_register(Reg reg,std::string_view alias) {
    if(alias.empty()) return reg;
    return {reg,ReferenceRegister{std::string(alias)}};
}

inline std::string wgm_register_spelling(const BatchReadOperand& op) {
    if(const auto* ref=std::get_if<ReferenceRegister>(&op.display))
        return "s["+ref->name+"]";
    std::ostringstream name;
    name<<std::get<Reg>(op.value);
    return name.str();
}

inline void validate_workgroup_mapping(Reg x,NormalizedTileY y,Reg batch,const WorkgroupMapInputs& in,
                                       const WorkgroupMapRegisters& r) {
    const std::array scalars{x,y.reg,batch,in.packed_mapping,in.groups_x,in.groups_y,
                             r.factor,r.block,r.per_block,r.partial,r.serial};
    for(std::size_t i=0;i<scalars.size();++i) {
        const auto reg=scalars[i];
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=1)
            throw std::invalid_argument("workgroup mapping requires scalar dword bindings");
        for(std::size_t j=0;j<i;++j)
            if(reg.first==scalars[j].first)
                throw std::invalid_argument("workgroup mapping scalar roles overlap");
    }
    r.reciprocal.validate();
    r.numerator.validate();
    if(r.reciprocal.bank!=Bank::Vector || r.numerator.bank!=Bank::Vector ||
       r.reciprocal.width!=2 || r.numerator.width!=2 || r.reciprocal.first%2 ||
       r.numerator.first!=r.reciprocal.first+2)
        throw std::invalid_argument("workgroup mapping requires adjacent aligned vector pairs");
    if(in.names.positive.empty() || in.names.done.empty() || in.names.positive==in.names.done)
        throw std::invalid_argument("workgroup mapping needs distinct branch labels");
}

inline void emit_workgroup_block_direction(ReferenceProgram& p,const std::array<BatchReadOperand,2>& tile,
                                           const std::array<BatchReadOperand,2>& group_counts,
                                           const WorkgroupMapRegisters& r,unsigned block_axis) {
    using Op=BatchReadOperand;
    const auto cross_axis=1u-block_axis;
    const auto block_index=std::to_string(block_axis);
    const auto cross_index=std::to_string(cross_axis);
    const auto& current=tile[block_axis];
    const auto& cross=tile[cross_axis];
    const auto& extent=group_counts[block_axis];
    const auto& cross_extent=group_counts[cross_axis];
    const Op factor{r.factor},block{r.block},per_block{r.per_block},partial{r.partial},serial{r.serial};
    const auto vectors=v(r.reciprocal.first,4);
    const auto emit=[&](std::string_view op,std::initializer_list<Op> args,std::string comment={}) {
        emit_batch_read_instruction(p,op,args,std::move(comment));
    };
    const auto divide=[&](const Op& numerator,const Op& denominator,const Op& quotient,
                           std::optional<Op> remainder={}) {
        const auto comment="// "+wgm_register_spelling(quotient)+" = "+wgm_register_spelling(numerator)+
                           " / "+wgm_register_spelling(denominator);
        emit_launch_divide_f64(p,numerator,denominator,quotient,remainder,vectors,comment);
    };

    divide(current,factor,block);
    emit("s_mul_i32",{serial,block,factor},"// quotient * non-magic divisor");
    emit("s_sub_u32",{serial,current,serial},"// WorkGroup"+block_index+"=remainder");
    emit("s_mul_i32",{serial,serial,cross_extent},"// (wg1 % WGM)*NumWorkGroups"+cross_index);
    emit("s_add_u32",{serial,serial,cross},"// wgSerial = wg0 + (wg1 % WGM)*NumWorkGroups"+cross_index);

    divide(extent,factor,per_block);
    emit("s_mul_i32",{partial,factor,per_block},"// quotient * non-magic divisor");
    emit("s_sub_u32",{partial,extent,partial},"// NumWorkGroups"+block_index+"=remainder");
    emit("s_cmp_eq_u32",{partial,0},"// remainder == 0 ?");
    emit("s_cmov_b32",{partial,factor},"// remainder = WGM if remainder == 0");
    emit("s_cmp_ge_u32",{block,per_block},"// blockId >= numFullBlocks ?");
    emit("s_cselect_b32",{per_block,partial,factor});

    divide(serial,per_block,cross,current);
    emit("s_mul_i32",{current,cross,per_block},"// quotient * non-magic divisor");
    emit("s_sub_u32",{current,serial,current},"// WorkGroup"+block_index+"=remainder");
    emit("s_mul_i32",{block,block,factor},"// blockId * WGM");
    emit("s_add_u32",{current,current,block},"// wg1 += blockId * WGM");
}

inline MappedTile emit_workgroup_mapping(Reg raw_x,NormalizedTileY normalized_y,Reg batch,
                                          const WorkgroupMapInputs& in,const WorkgroupMapRegisters& r) {
    validate_workgroup_mapping(raw_x,normalized_y,batch,in,r);
    using Op=BatchReadOperand;
    const auto& names=in.names;
    const std::array tile{wgm_register(raw_x,names.raw_x),wgm_register(normalized_y.reg,names.normalized_y)};
    const std::array grid{wgm_register(in.groups_x,names.groups_x),wgm_register(in.groups_y,names.groups_y)};
    const Op factor{r.factor};
    ReferenceProgram p;
    const auto emit=[&](std::string_view op,std::initializer_list<Op> args,std::string comment={}) {
        emit_batch_read_instruction(p,op,args,std::move(comment));
    };
    emit_batch_read_instruction(p,"s_mov_b32",{factor,wgm_register(in.packed_mapping,names.mapping)},
        "// Restore WGM","/* WGM Calculation */\n");
    emit("s_sext_i32_i16",{factor,factor},"// Restore WGM");
    emit("s_cmp_gt_i32",{factor,1},"// WGM > 1 ?");
    emit("s_cbranch_scc1",{names.positive},"// branch if WGM > 1");
    emit("s_cmp_ge_i32",{factor,0},"// WGM >= 0 ?");
    emit("s_cbranch_scc1",{names.done},"// branch if WGM >= 0");
    emit("s_abs_i32",{factor,factor},"// abs(WGM)");
    emit_workgroup_block_direction(p,tile,grid,r,0);
    emit("s_branch",{names.done});
    p.label(std::string(names.positive));
    emit("s_mov_b32",{factor,factor},"// WGM");
    emit_workgroup_block_direction(p,tile,grid,r,1);
    p.label(std::string(names.done));
    p.trailer="\n";
    return {std::move(p),raw_x,normalized_y.reg,batch};
}

}
