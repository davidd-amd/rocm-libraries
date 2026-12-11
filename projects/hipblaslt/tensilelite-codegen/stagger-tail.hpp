// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "stagger-address.hpp"

#include <limits>

namespace tensilelite::codegen {

struct StaggerTailTensor {
    char matrix;
    StaggerReadBindings address;
    std::string_view negative,multiply_done;
};

struct StaggerTailInputs {
    BatchReadBinding stagger_iteration;
    Reg scratch;
    unsigned tail_entry_step;
};

inline void validate_stagger_tail(const std::array<StaggerTailTensor,2>& tensors,const StaggerTailInputs& in) {
    validate_stagger_scalar(in.stagger_iteration.reg,1);
    validate_stagger_scalar(in.scratch,2);
    if(in.tail_entry_step>std::numeric_limits<std::int32_t>::max() ||
       tensors[0].matrix!='A' || tensors[1].matrix!='B')
        throw std::invalid_argument("stagger tail needs A/B bindings and signed tail entry step");

    const auto& a=tensors[0].address;
    const auto& b=tensors[1].address;
    const std::array reads{in.stagger_iteration.reg,a.wrap.reg,a.increment.reg,b.wrap.reg,b.increment.reg};
    const std::array writes{in.scratch,a.descriptor.reg,a.shadow_limit.reg,b.descriptor.reg,b.shadow_limit.reg};
    for(const auto& tensor:tensors) {
        validate_stagger_scalar(tensor.address.wrap.reg,2);
        validate_stagger_scalar(tensor.address.increment.reg,1);
        validate_stagger_scalar(tensor.address.descriptor.reg,4);
        validate_stagger_scalar(tensor.address.shadow_limit.reg,2);
    }
    const auto overlaps=[](Reg left,Reg right) {
        return left.first<right.first+right.width && right.first<left.first+left.width;
    };
    for(std::size_t i=0;i<writes.size();++i) {
        for(const auto input:reads)
            if(overlaps(writes[i],input))
                throw std::invalid_argument("stagger tail write overlaps an input");
        for(std::size_t j=0;j<i;++j)
            if(overlaps(writes[i],writes[j]))
                throw std::invalid_argument("stagger tail write regions overlap");
    }
    const std::array labels{tensors[0].negative,tensors[0].multiply_done,
                            tensors[1].negative,tensors[1].multiply_done};
    for(std::size_t i=0;i<labels.size();++i) {
        if(labels[i].empty() || std::ranges::find(labels.begin(),labels.begin()+i,labels[i])!=labels.begin()+i)
            throw std::invalid_argument("stagger tail needs distinct branch labels");
    }
}

inline ReferenceProgram emit_stagger_tail_removal(const std::array<StaggerTailTensor,2>& tensors,
                                                  const StaggerTailInputs& in) {
    validate_stagger_tail(tensors,in);
    using Op=BatchReadOperand;
    ReferenceProgram program;
    const Op low{in.scratch.part(0)},high{in.scratch.part(1)};
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,std::string comment={},
                        std::string before={}) {
        emit_batch_read_instruction(program,opcode,operands,std::move(comment),std::move(before));
    };
    for(const auto& tensor:tensors) {
        const auto& address=tensor.address;
        std::string before=tensor.matrix=='A'?"/* remove stagger offsets for tail loop */\n":"";
        before+="//  removeStagger "+std::string(1,tensor.matrix)+'\n';
        emit("s_sub_i32",{low,in.tail_entry_step,in.stagger_iteration.full()},"",std::move(before));
        emit("s_cmp_ge_i32",{low,0});
        emit("s_cbranch_scc0",{tensor.negative});
        const auto multiply=[&] {
            const auto increment=address.increment.word(0);
            emit("s_mul_hi_u32",{high,low,increment},"// start offset S in bytes");
            emit("s_mul_i32",{low,low,increment},"// start offset S in bytes");
        };
        multiply();
        emit("s_branch",{tensor.multiply_done});
        program.label(std::string(tensor.negative));
        emit("s_abs_i32",{low,low});
        multiply();
        for(const auto& word:{low,high})
            emit("s_xor_b32",{word,word,Op{0xffffffffu,HexImmediate{}}});
        emit("s_add_u32",{low,low,Op{1,HexImmediate{}}});
        emit("s_addc_u32",{high,high,0});
        program.label(std::string(tensor.multiply_done));
        const Op wrap_low{address.wrap.reg.part(0),ReferenceRegister{std::string(address.wrap.alias)}};
        emit("s_sub_u32",{low,low,wrap_low},"// S - WrapU");
        emit("s_subb_u32",{high,high,address.wrap.word(1)},"// S - WrapU");
        emit_stagger_descriptor_increment(program,address,in.scratch);
    }
    program.trailer="\n";
    return program;
}

}
