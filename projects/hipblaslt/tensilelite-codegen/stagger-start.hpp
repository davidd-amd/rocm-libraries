// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "launch-wgm.hpp"
#include "stagger-address.hpp"

namespace tensilelite::codegen {

struct StaggerStartInputs {
    BatchReadBinding packed, original_count, full_count, groups_x;
    std::array<StaggerReadBindings,2> tensors;
    unsigned prefetch_adjustment;
};

struct StaggerStartRegisters {
    Reg product, shift, selector;
    BatchReadBinding wrap_iteration;
};

struct StaggerStartNames {
    std::string_view mapped_x="sgprWorkGroup0", mapped_y="sgprWorkGroup1";
    std::string_view begin_fit="label_beginStaggerUIter", end_fit="label_endStaggerUIter";
    std::array<std::string_view,4> select{
        "label_StaggerUMapping","label_StaggerUMapping_1",
        "label_StaggerUMapping_2","label_StaggerUMapping_3"};
    std::string_view selection_end="label_staggerInputEnd";
};

struct StaggerInitialization {
    ReferenceProgram instructions;
    Reg wrap_iteration;
    unsigned prefetch_adjustment;
};

inline StaggerInitialization emit_stagger_initialization(const MappedTile& tile,
    const StaggerStartInputs& in,const StaggerStartRegisters& r,const StaggerStartNames& names={}) {
    const std::array registers{tile.x,tile.y,tile.batch,in.packed.reg,in.original_count.reg,in.full_count.reg,
        in.groups_x.reg,r.wrap_iteration.reg,r.shift,r.selector,r.product,
        in.tensors[0].descriptor.reg,in.tensors[0].shadow_limit.reg,in.tensors[0].wrap.reg,in.tensors[0].increment.reg,
        in.tensors[1].descriptor.reg,in.tensors[1].shadow_limit.reg,in.tensors[1].wrap.reg,in.tensors[1].increment.reg};
    constexpr std::array widths{1u,1u,1u,1u,1u,1u,1u,1u,1u,1u,2u,4u,2u,2u,1u,4u,2u,2u,1u};
    for(std::size_t i=0;i<registers.size();++i) {
        const auto reg=registers[i];
        validate_stagger_scalar(reg,widths[i]);
        for(std::size_t j=0;j<i;++j)
            if(reg.first<registers[j].first+registers[j].width &&
               registers[j].first<reg.first+reg.width)
                throw std::invalid_argument("overlapping stagger setup registers");
    }
    const std::array labels{names.begin_fit,names.end_fit,names.select[0],names.select[1],
                            names.select[2],names.select[3],names.selection_end};
    for(std::size_t i=0;i<labels.size();++i)
        if(labels[i].empty() || std::find(labels.begin(),labels.begin()+i,labels[i])!=labels.begin()+i)
            throw std::invalid_argument("duplicate or missing stagger setup label");

    using Op=BatchReadOperand;
    StaggerInitialization result{{},r.wrap_iteration.reg,in.prefetch_adjustment};
    auto& p=result.instructions;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> values,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(p,opcode,values,std::move(comment),std::move(before));
    };
    const auto hex=[](std::int64_t value) { return Op{value,HexImmediate{}}; };
    const auto x=BatchReadBinding{tile.x,names.mapped_x}.full(),y=BatchReadBinding{tile.y,names.mapped_y}.full();
    const auto stagger=in.packed.full(),count=in.full_count.full(),original_count=in.original_count.full();
    const auto target=r.wrap_iteration.full(),groups_x=in.groups_x.full();
    const auto lo=r.product.part(0),hi=r.product.part(1);
    const Op finish{names.selection_end};
    emit("s_and_b32",{r.shift,stagger,hex(0x1f00)});
    emit("s_lshr_b32",{r.shift,r.shift,hex(8)});
    emit("s_and_b32",{r.selector,stagger,hex(0xe000)});
    emit("s_and_b32",{stagger,stagger,hex(0xff)});
    emit("s_mov_b32",{lo,stagger},"// init staggerU");
    p.label(std::string(names.begin_fit));
    emit("s_lshl_b32",{hi,lo,r.shift},"// shift by StaggerUStride");
    emit("s_cmp_ge_u32",{original_count,hi},"// loopCount >= current shift Count");
    emit("s_cbranch_scc1",{Op{names.end_fit}},"// jump to end");
    emit("s_lshr_b32",{lo,lo,1},"// step down to smaller stagger");
    emit("s_branch",{Op{names.begin_fit}},"// jump to begin");
    p.label(std::string(names.end_fit));
    emit("s_sub_u32",{hi,lo,1},"// staggerU mask");
    emit("s_cmp_ge_u32",{lo,1},"// if current staggerU >= 1");
    emit("s_cselect_b32",{target,hi,0},"// set Mask");

    constexpr std::array selectors{0u,0x2000u,0x4000u,0x6000u,0x8000u};
    for(unsigned i=0;i<selectors.size();++i) {
        if(i>0) p.label(std::string(names.select[i-1]));
        emit("s_cmp_eq_u32",{r.selector,hex(selectors[i])});
        emit("s_cbranch_scc0",{i<names.select.size()?Op{names.select[i]}:finish});
        if(i==3) {
            emit("s_mul_i32",{hi,groups_x,y});
            emit("s_add_u32",{lo,lo,hi});
            emit("s_add_u32",{lo,lo,x});
        } else {
            const auto input=i==0?x:i==1?y:hex(-1);
            emit("s_mov_b32",{lo,input});
        }
        emit("s_branch",{finish});
    }
    p.label(std::string(names.selection_end));
    emit("s_and_b32",{target,target,lo},"// Compute actual stagger start for this tile");
    emit("s_lshl_b32",{target,target,r.shift},"// shift by StaggerUStride");

    for(const auto& tensor:in.tensors) {
        const auto increment=tensor.increment.word(0);
        auto name=tensor.increment.alias;
        if(name.starts_with("sgpr")) name.remove_prefix(4);
        emit("s_mul_hi_u32",{hi,target,increment},"//  stagger byte offset",
            "\n/* addr += (StaggerUIter) * "+std::string(name)+"+0 */\n");
        emit("s_mul_i32",{lo,target,increment},"//  stagger byte offset");
        emit("s_mul_hi_u32",{tensor.wrap.word(1),count,increment},"// Number of bytes accessed by the unroll loop");
        emit("s_mul_i32",{tensor.wrap.word(0),count,increment},"// Number of bytes accessed by the unroll loop");
        emit("s_sub_u32",{tensor.wrap.word(0),increment,tensor.wrap.word(0)},"// remove one iteration");
        emit("s_subb_u32",{tensor.wrap.word(1),0,tensor.wrap.word(1)},"// remove one iteration");
        emit_stagger_descriptor_increment(p,tensor,r.product);
    }
    emit("s_add_u32",{target,target,in.prefetch_adjustment},
        "// Subtract (PGR-1); StaggerUIter now contains target iteration to wrap");
    return result;
}

}
