// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"

namespace tensilelite::codegen {

inline void emit_launch_divide_f64(ReferenceProgram& program,const BatchReadOperand& numerator,
    const BatchReadOperand& denominator,const BatchReadOperand& quotient,
    std::optional<BatchReadOperand> remainder,Reg vector_scratch,const std::string& comment,std::string before={}) {
    vector_scratch.validate();
    if(vector_scratch.bank!=Bank::Vector || vector_scratch.width!=4 || vector_scratch.first%2)
        throw std::invalid_argument("launch divider requires two aligned vector register pairs");
    const auto check_scalar=[](const BatchReadOperand& operand) {
        const auto* reg=std::get_if<Reg>(&operand.value);
        if(!reg || reg->bank!=Bank::Scalar || reg->width!=1)
            throw std::invalid_argument("launch divider requires scalar input and output registers");
        reg->validate();
    };
    for(const auto* operand:{&numerator,&denominator,&quotient}) check_scalar(*operand);
    if(remainder) {
        check_scalar(*remainder);
        if(std::get<Reg>(remainder->value).first==std::get<Reg>(quotient.value).first)
            throw std::invalid_argument("launch divider quotient aliases remainder");
    }
    using Op=BatchReadOperand;
    const auto estimate=v(vector_scratch.first,2), dividend=v(vector_scratch.first+2,2);
    const auto q=estimate.part(0),product=estimate.part(1),r=dividend.part(0);
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands) {
        emit_batch_read_instruction(program,opcode,operands,comment);
    };

    emit_batch_read_instruction(program,"v_cvt_f64_u32",{estimate,denominator},comment,std::move(before));
    emit("v_rcp_f64",{estimate,estimate});
    emit("v_cvt_f64_u32",{dividend,numerator});
    emit("v_mul_f64",{estimate,estimate,dividend});
    emit("v_cvt_u32_f64",{q,estimate});
    emit("v_mul_lo_u32",{product,q,denominator});
    emit("v_sub_u32",{r,numerator,product});
    emit("v_cmpx_ge_u32",{Op{"exec"},r,denominator});
    emit("v_add_u32",{q,q,1});
    emit_batch_read_instruction(program,"s_mov_b64",{Op{"exec"},-1},"// Reset exec");
    if(remainder) {
        emit("v_mul_lo_u32",{product,q,denominator});
        emit("v_sub_u32",{r,numerator,product});
    }
    emit_batch_read_instruction(program,"v_readfirstlane_b32",{quotient,q},"// quotient");
    if(remainder)
        emit_batch_read_instruction(program,"v_readfirstlane_b32",{*remainder,r},"// remainder");
}

}
