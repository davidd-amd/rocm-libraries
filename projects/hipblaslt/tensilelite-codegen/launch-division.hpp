// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"

namespace tensilelite::codegen {

inline Reg launch_division_scalar(const BatchReadOperand& operand) {
    const auto* reg=std::get_if<Reg>(&operand.value);
    if(!reg || reg->bank!=Bank::Scalar || reg->width!=1)
        throw std::invalid_argument("launch divider requires scalar input and output registers");
    reg->validate();
    return *reg;
}

inline void emit_launch_divide_f32(ReferenceProgram& out,BatchReadOperand numerator,
    BatchReadOperand denominator,Reg vector_quotient,Reg vector_remainder,BatchReadOperand quotient,
    const std::string& note,std::optional<BatchReadOperand> remainder={},const std::string& remainder_note={},
    std::span<const std::string_view> selected={}) {
    const auto q=vector_quotient,r=vector_remainder;
    for(const auto reg:{q,r}) {
        reg.validate();
        if(reg.bank!=Bank::Vector || reg.width!=1)
            throw std::invalid_argument("FP32 launch divider needs two vector dwords");
    }
    (void)launch_division_scalar(numerator);
    (void)launch_division_scalar(denominator);
    const auto scalar_q=launch_division_scalar(quotient);
    if(q.first==r.first || (remainder && launch_division_scalar(*remainder).first==scalar_q.first))
        throw std::invalid_argument("overlapping launch divide registers");

    using Op=BatchReadOperand;
    if(!selected.empty() && (!remainder || selected.size()!=18))
        throw std::invalid_argument("full FP32 divider instruction inventory");
    std::size_t next=0;
    const auto emit_note=[&](std::string_view opcode,std::initializer_list<Op> values,const std::string& comment) {
        const auto op=selected.empty()?opcode:selected[next++];
        emit_batch_read_instruction(out,op,values,comment);
    };
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> values) {
        emit_note(opcode,values,note);
    };
    const Op exec{"exec"};
    emit("v_cvt_f32_u32",{q,denominator});
    emit("v_rcp_iflag_f32",{q,q});
    emit("v_cvt_f32_u32",{r,numerator});
    emit("v_mul_f32",{q,q,r});
    emit("v_cvt_u32_f32",{q,q});
    emit("v_mul_u32_u24",{r,q,denominator});
    emit("v_sub_u32",{r,numerator,r});
    emit("v_cmpx_eq_u32",{exec,r,denominator});
    emit("v_add_u32",{q,1,q});
    if(remainder)
        emit_note("v_mov_b32",{r,0},remainder_note);
    emit_note("s_mov_b64",{exec,-1},"// Reset exec");
    emit_note("v_cmpx_gt_u32",{exec,r,denominator},"// overflow happened in remainder");
    emit_note("v_sub_u32",{q,q,1},"// quotient - 1");
    if(remainder) {
        emit_note("v_mul_u32_u24",{r,q,denominator},"// re-calculate remainder");
        emit_note("v_sub_u32",{r,numerator,r},"// re-calculate remainder");
    }
    emit_note("s_mov_b64",{exec,-1},"// Reset exec");
    emit_note("v_readfirstlane_b32",{quotient,q},"// quotient");
    if(remainder)
        emit_note("v_readfirstlane_b32",{*remainder,r},"// remainder");
}

inline void emit_launch_divide_f64(ReferenceProgram& program,const BatchReadOperand& numerator,
    const BatchReadOperand& denominator,const BatchReadOperand& quotient,
    std::optional<BatchReadOperand> remainder,Reg vector_scratch,const std::string& comment,std::string before={}) {
    vector_scratch.validate();
    if(vector_scratch.bank!=Bank::Vector || vector_scratch.width!=4 || vector_scratch.first%2)
        throw std::invalid_argument("launch divider requires two aligned vector register pairs");
    (void)launch_division_scalar(numerator);
    (void)launch_division_scalar(denominator);
    const auto scalar_q=launch_division_scalar(quotient);
    if(remainder && launch_division_scalar(*remainder).first==scalar_q.first)
        throw std::invalid_argument("launch divider quotient aliases remainder");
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
