// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"

namespace tensilelite::codegen {

struct StaggerReadBindings {
    BatchReadBinding descriptor, shadow_limit, wrap, increment;
};

inline void validate_stagger_scalar(Reg reg,unsigned width) {
    reg.validate();
    if(reg.bank!=Bank::Scalar || reg.width!=width || reg.first%width)
        throw std::invalid_argument("invalid stagger register role");
}

inline void emit_stagger_descriptor_update(ReferenceProgram& program,const BatchReadBinding& descriptor,
    const BatchReadBinding& shadow_limit,Reg offset_pair,
    const BatchReadOperand& buffer_limit={0xffffffffu,ReferenceConstant{"BufferLimit"}}) {
    using Op=BatchReadOperand;
    validate_stagger_scalar(descriptor.reg,4);
    validate_stagger_scalar(shadow_limit.reg,2);
    validate_stagger_scalar(offset_pair,2);
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,std::string comment) {
        emit_batch_read_instruction(program,opcode,operands,std::move(comment));
    };
    emit("s_add_u32",{descriptor.word(0),descriptor.word(0),offset_pair.part(0)},"// gra SRD += inc(lower)");
    emit("s_addc_u32",{descriptor.word(1),descriptor.word(1),offset_pair.part(1)},"// gra SRD += inc(upper)");
    emit("s_sub_u32",{shadow_limit.word(0),shadow_limit.word(0),offset_pair.part(0)},"// limit -= inc)");
    emit("s_subb_u32",{shadow_limit.word(1),shadow_limit.word(1),offset_pair.part(1)},"// limit -= inc)");
    emit("s_cmp_eq_u32",{shadow_limit.word(1),0},"// are we within 2^32?");
    emit("s_cselect_b32",{descriptor.word(2),shadow_limit.word(0),buffer_limit},
         "// Move shadow to real if we are within 2^32");
}

inline void emit_stagger_descriptor_increment(ReferenceProgram& program,const StaggerReadBindings& tensor,
                                              Reg offset_pair) {
    emit_stagger_descriptor_update(program,tensor.descriptor,tensor.shadow_limit,offset_pair);
}

}
