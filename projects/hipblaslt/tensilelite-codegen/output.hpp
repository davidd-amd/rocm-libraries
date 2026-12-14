// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "epilogue.hpp"
namespace tensilelite::codegen {
struct output_inputs {
    register_operand serial, row, workgroup_y, m, n, address_c, address_d, stride_c_n, stride_d_n;
    register_operand alpha, beta, scale, bias, bias_type, bias_stride, batch;
    register_operand activation_type, activation_alpha, activation_beta, one;
};
struct output_registers {
    register_operand column, column_base, index, address, address_scratch;
    register_operand value, temporary, old_c, bias_value, scale_value;
    register_operand exec_outer, exec_inner, scalar_scratch;
    unsigned accumulator_first;
};
inline region_effects output_effects(const output_registers& r) {
    return {{r.column, r.column_base, r.index, r.address, r.address_scratch, r.value, r.temporary,
             r.old_c, r.bias_value, r.scale_value, r.exec_outer, r.exec_inner, r.scalar_scratch},
            true, true, true, r.accumulator_first, 0, true, true};
}
inline void validate_output(const output_inputs& in, const output_registers& r) {
    const std::array vector_roles{r.column, r.column_base, r.index, r.address, r.address_scratch,
                                  r.value, r.temporary, r.old_c, r.bias_value, r.scale_value};
    const std::array<unsigned, 10> widths{1, 1, 1, 2, 2, 1, 1, 1, 1, 1};
    for(std::size_t i=0;i<vector_roles.size();++i) {
        vector_roles[i].validate();
        if(vector_roles[i].bank!=operand_bank::vector || vector_roles[i].width!=widths[i])
            throw std::invalid_argument("output vector role shape");
    }
    for(const auto reg:{r.exec_outer, r.exec_inner}) {
        reg.validate();
        if(reg.bank!=operand_bank::scalar || reg.width!=2 || reg.first%2)
            throw std::invalid_argument("output saved-exec role shape");
    }
    r.scalar_scratch.validate();
    if(r.scalar_scratch.bank!=operand_bank::scalar || r.scalar_scratch.width!=1)
        throw std::invalid_argument("output scalar scratch shape");
    const std::array inputs{in.serial, in.row, in.workgroup_y, in.m, in.n, in.address_c, in.address_d,
                            in.stride_c_n, in.stride_d_n, in.alpha, in.beta, in.scale, in.bias, in.bias_type,
                            in.bias_stride, in.batch, in.activation_type, in.activation_alpha, in.activation_beta, in.one};
    for(std::size_t i=0;i<inputs.size();++i) {
        const auto reg=inputs[i]; reg.validate();
        const auto bank=i<2?operand_bank::vector:operand_bank::scalar;
        const unsigned width=i==5||i==6||i==11||i==12?2:1;
        if(reg.bank!=bank || reg.width!=width || (width==2 && reg.first%2))
            throw std::invalid_argument("output input role shape");
    }
    std::vector<register_operand> writes(vector_roles.begin(), vector_roles.end());
    writes.insert(writes.end(), {r.exec_outer, r.exec_inner, r.scalar_scratch});
    const auto overlap=[](register_operand a, register_operand b) {
        return a.bank==b.bank && a.first<b.first+b.width && b.first<a.first+a.width;
    };
    for(std::size_t i=0;i<writes.size();++i) {
        for(std::size_t j=0;j<i;++j)
            if(overlap(writes[i], writes[j])) throw std::invalid_argument("output clobber roles overlap");
        for(const auto input:inputs)
            if(overlap(writes[i], input)) throw std::invalid_argument("output clobber overlaps input");
    }
    if(r.accumulator_first>prototype_register_bound-4)
        throw std::invalid_argument("prototype output accumulator bound");
}
inline instruction_sequence output_element(const output_inputs& in, const output_registers& r, unsigned element, std::string_view prefix) {
    validate_output(in, r);
    if(element>=4) throw std::invalid_argument("MFMA output element index");
    instruction_sequence out;
    const auto stem=std::string(prefix)+"_"+std::to_string(element);
    const auto restore=stem+"_restore", scale_end=stem+"_scale_end", beta_end=stem+"_beta_end";
    const auto bias_end=stem+"_bias_end", bias_half=stem+"_bias_half", bias_loaded=stem+"_bias_loaded";
    out.emit("v_add_u32", {r.column, std::int64_t(element), r.column_base});
    out.emit("v_cmp_lt_u32", {std::string("vcc"), in.row, in.m});
    out.emit("s_and_saveexec_b64", {r.exec_outer, std::string("vcc")});
    out.emit("v_cmp_lt_u32", {std::string("vcc"), r.column, in.n});
    out.emit("s_and_saveexec_b64", {r.exec_inner, std::string("vcc")});
    out.emit("s_cbranch_execz", {restore});
    out.emit("s_nop", {std::int64_t(8)});
    out.emit("v_accvgpr_read_b32", {r.value, std::string("acc")+std::to_string(r.accumulator_first+element)});
    out.emit("v_mul_f32", {r.value, in.alpha, r.value});
    out.emit("v_mov_b32", {r.scale_value, std::string("1.0")});
    out.emit("s_cmp_eq_u64", {in.scale, std::int64_t(0)});
    out.emit("s_cbranch_scc1", {scale_end});
    out.append(tensor_address(r.address, in.scale, {{in.row, in.one}}, 4, r.address_scratch));
    out.append(flat_load(r.scale_value, r.address, 4));
    out.emit("s_waitcnt", {std::string("vmcnt(0) lgkmcnt(0)")});
    out.label(scale_end);
    out.emit("v_mul_f32", {r.value, r.scale_value, r.value});
    out.emit("s_cmp_eq_u32", {in.beta, std::int64_t(0)});
    out.emit("s_cbranch_scc1", {beta_end});
    out.append(tensor_address(r.address, in.address_c, {{in.row, in.one}, {r.column, in.stride_c_n}}, 4, r.address_scratch));
    out.append(flat_load(r.old_c, r.address, 4));
    out.emit("s_waitcnt", {std::string("vmcnt(0) lgkmcnt(0)")});
    out.emit("v_fmac_f32", {r.value, r.old_c, in.beta});
    out.label(beta_end);
    out.emit("v_mov_b32", {r.bias_value, std::int64_t(0)});
    out.emit("s_cmp_eq_u64", {in.bias, std::int64_t(0)});
    out.emit("s_cbranch_scc1", {bias_end});
    out.emit("s_mul_i32", {r.scalar_scratch, in.bias_stride, in.batch});
    out.emit("v_add_u32", {r.index, r.scalar_scratch, in.row});
    out.emit("s_cmp_eq_u32", {in.bias_type, std::int64_t(4)});
    out.emit("s_cbranch_scc1", {bias_half});
    out.append(tensor_address(r.address, in.bias, {{r.index, in.one}}, 4, r.address_scratch));
    out.append(flat_load(r.bias_value, r.address, 4));
    out.emit("s_branch", {bias_loaded});
    out.label(bias_half);
    out.append(tensor_address(r.address, in.bias, {{r.index, in.one}}, 2, r.address_scratch));
    out.append(flat_load(r.bias_value, r.address, 2));
    out.emit("s_waitcnt", {std::string("vmcnt(0) lgkmcnt(0)")});
    out.emit("v_cvt_f32_f16", {r.bias_value, r.bias_value});
    out.label(bias_loaded);
    out.emit("s_waitcnt", {std::string("vmcnt(0) lgkmcnt(0)")});
    out.label(bias_end);
    out.emit("v_add_f32", {r.value, r.bias_value, r.value});
    out.append(activation_dispatch(in.activation_type, r.value, r.temporary, in.activation_alpha, in.activation_beta, stem));
    out.append(tensor_address(r.address, in.address_d, {{in.row, in.one}, {r.column, in.stride_d_n}}, 4, r.address_scratch));
    out.append(flat_store(r.address, r.value));
    out.emit("s_waitcnt", {std::string("vmcnt(0) lgkmcnt(0)")});
    out.label(restore);
    out.emit("s_mov_b64", {std::string("exec"), r.exec_inner});
    out.emit("s_mov_b64", {std::string("exec"), r.exec_outer});
    return out;
}
inline instruction_sequence output_tile(const output_inputs& in, const output_registers& r, std::string_view prefix) {
    validate_output(in, r);
    instruction_sequence out;
    out.emit("v_and_b32", {r.column_base, std::int64_t(63), in.serial});
    out.emit("v_lshrrev_b32", {r.column_base, std::int64_t(4), r.column_base});
    out.emit("v_lshlrev_b32", {r.column_base, std::int64_t(2), r.column_base});
    out.emit("v_lshrrev_b32", {r.index, std::int64_t(7), in.serial});
    out.emit("v_lshlrev_b32", {r.index, std::int64_t(4), r.index});
    out.emit("v_add_u32", {r.column_base, r.index, r.column_base});
    out.emit("s_lshl_b32", {r.scalar_scratch, in.workgroup_y, std::int64_t(5)});
    out.emit("v_add_u32", {r.column_base, r.scalar_scratch, r.column_base});
    for(unsigned i=0;i<4;++i) out.append(output_element(in, r, i, prefix));
    return out;
}
}
