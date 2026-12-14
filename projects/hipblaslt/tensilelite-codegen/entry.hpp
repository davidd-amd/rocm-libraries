// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "descriptor.hpp"

#include <span>

namespace tensilelite::codegen {
enum class wavefront_size { wave32=32, wave64=64 };

struct batched_probe_registers {
    register_operand decoded_argument_form;
    register_operand split_count_scratch;
};

struct batched_argument_guard {
    instruction_sequence instructions;
    register_operand decoded_argument_form;
};

constexpr void validate_guard_scalar(register_operand reg) {
    reg.validate();
    if(reg.bank!=operand_bank::scalar || reg.width!=1)
        throw std::invalid_argument("guard requires a single scalar register");
}

inline batched_argument_guard emit_batched_argument_guard(register_operand gemm_info, register_operand kernel_info,
    batched_probe_registers registers, std::string_view route_valid_label,
    std::string_view probe_exit_label) {
    const auto decode=registers.decoded_argument_form;
    const auto split=registers.split_count_scratch;
    for(const auto reg:{gemm_info, kernel_info, decode, split})
        validate_guard_scalar(reg);
    if(decode.first==split.first || decode.first==kernel_info.first)
        throw std::invalid_argument("argument guard register overlap");
    instruction_sequence instructions;
    instructions.emit("s_lshr_b32", {decode, gemm_info, std::int64_t(30)});
    instructions.emit("s_cmp_eq_u32", {decode, std::int64_t(0)});
    instructions.emit("s_cbranch_scc1", {std::string(route_valid_label)});
    instructions.emit("s_cmp_eq_u32", {decode, std::int64_t(3)});
    instructions.emit("s_cbranch_scc0", {std::string(probe_exit_label)});
    instructions.label(std::string(route_valid_label));
    instructions.emit("s_and_b32", {split, kernel_info, std::int64_t(4095)});
    instructions.emit("s_cmp_eq_u32", {split, std::int64_t(1)});
    instructions.emit("s_cbranch_scc0", {std::string(probe_exit_label)});
    return {std::move(instructions), decode};
}

inline instruction_sequence emit_alpha_zero_guard(register_operand alpha, register_operand reduction_length,
    std::string_view alpha_nonzero_label, wavefront_size wave_size) {
    validate_guard_scalar(alpha);
    validate_guard_scalar(reduction_length);
    if(wave_size!=wavefront_size::wave64 && wave_size!=wavefront_size::wave32)
        throw std::invalid_argument("alpha guard wave size");
    const std::string condition=wave_size==wavefront_size::wave32?"vcc_lo":"vcc";
    instruction_sequence instructions;
    instructions.emit("v_cmp_eq_f32", {condition, alpha, std::string("0.0")});
    instructions.emit("s_cbranch_vccz", {std::string(alpha_nonzero_label)});
    instructions.emit("s_mov_b32", {reduction_length, std::int64_t(0)});
    instructions.label(std::string(alpha_nonzero_label));
    return instructions;
}

struct argument_load {
    argument_slot slot;
    register_operand destination;
};

inline instruction_sequence inline_arguments(std::span<const argument_load> bindings, register_operand kernarg, register_operand one) {
    instruction_sequence out;
    for(const auto& item: bindings)
        out.append(load_argument(item.slot, item.destination, kernarg));
    out.emit("s_waitcnt", {std::string("lgkmcnt(0)")});
    out.emit("s_mov_b32", {one, std::int64_t(1)});
    return out;
}
struct batch_tensor { register_operand base, stride; unsigned element_bytes; };
namespace batch_detail {
template<class emitter_type, class destination, class left, class right>
void multiply_u64(const emitter_type& emit, destination lo, destination hi, left lhs, right rhs, bool high_first) {
    if (high_first) emit("s_mul_hi_u32", hi, lhs, rhs);
    emit("s_mul_i32", lo, lhs, rhs);
    if (!high_first) emit("s_mul_hi_u32", hi, lhs, rhs);
}
}
inline instruction_sequence strided_batch_bases(const auto& bases, register_operand batch, register_operand scratch) {
    batch.validate(); scratch.validate();
    if(batch.bank!=operand_bank::scalar || batch.width!=1 || scratch.bank!=operand_bank::scalar || scratch.width!=2 || scratch.first%2)
        throw std::invalid_argument("batch address roles");
    const auto overlaps=[](register_operand a, register_operand b) { return a.first<b.first+b.width && b.first<a.first+a.width; };
    for(std::size_t i=0;i<bases.size();++i) {
        const auto& item=bases[i]; item.base.validate(); item.stride.validate();
        if(item.base.bank!=operand_bank::scalar || item.base.width!=2 || item.base.first%2 ||
           item.stride.bank!=operand_bank::scalar || item.stride.width!=1 ||
           (item.element_bytes!=2 && item.element_bytes!=4))
            throw std::invalid_argument("batch tensor shape");
        if(overlaps(item.base, scratch) || overlaps(item.stride, scratch) || overlaps(batch, scratch) || overlaps(item.base, batch))
            throw std::invalid_argument("batch scratch or input overlap");
        for(std::size_t j=0;j<bases.size();++j) {
            if(overlaps(item.base, bases[j].stride) || (i!=j && overlaps(item.base, bases[j].base)))
                throw std::invalid_argument("batch tensor overlap");
        }
    }
    instruction_sequence out;
    for(const auto& item: bases) {
        const auto base=item.base, stride=item.stride;
        const auto emit=[&](std::string_view opcode, register_operand dest, register_operand lhs, register_operand rhs) {
            out.emit(opcode, {dest, lhs, rhs});
        };
        batch_detail::multiply_u64(emit, scratch.part(0), scratch.part(1), batch, stride, false);
        out.emit("s_lshl_b64", {scratch, scratch, std::int64_t(item.element_bytes==2?1:2)});
        out.emit("s_add_u32", {base.part(0), base.part(0), scratch.part(0)});
        out.emit("s_addc_u32", {base.part(1), base.part(1), scratch.part(1)});
    }
    return out;
}
inline void declarations(std::ostream& out, std::string_view name, const instruction_sequence& body, const auto& layout, resource_usage usage) {
    emit_kernel(out, body, layout, kernel_descriptor{name, usage});
}
}
