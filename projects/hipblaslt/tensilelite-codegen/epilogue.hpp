// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "kernel.hpp"

#include <span>

namespace tensilelite::codegen {
enum class activation_kind : unsigned { none=0, gelu=3, relu=5, sigmoid=6, silu=11, clamp=13 };

enum class activation_transcendental_wait { required, not_required };

struct activation_parameters {
    activation_kind kind;
    std::string_view label;
    std::span<const std::string_view> comments;
};

namespace activation_detail {
inline constexpr std::array<std::string_view, 1> relu{"x = max(0, x)"};
inline constexpr std::array<std::string_view, 2> clamp{"min(x, beta)", "max(alpha, min(x, beta))"};
inline constexpr std::array<std::string_view, 4> sigmoid{
        " (fused -1.442695)", "exp step 2", "1 + exp(-x)", "1 / (1 + exp(-x))"};
inline constexpr std::array<std::string_view, 5> silu{
        " (fused -1.442695)", "exp step 2", "1 + exp(-x)", "1 / (1 + exp(-x))",
        "x / (1 + exp(-x))"};
inline constexpr std::array<std::string_view, 10> gelu{
        "k1 * x", "1 + (k1 * x * x)", "x * (1 + k1 * x * x)", " (fused 2.302208)", "exp step 2",
        "e^2x + 1", "1 / (e^2x + 1)", " ( + 1 (fused))", "x * (1 + tanh(...))",
        "0.5 * x * (1 + tanh(...))"};
}

// The reference dispatcher falls through to the first arm for an unknown selector.
inline constexpr std::array activation_specs{
    activation_parameters{activation_kind::none, "None", {}},
    activation_parameters{activation_kind::gelu, "Gelu", activation_detail::gelu},
    activation_parameters{activation_kind::relu, "Relu", activation_detail::relu},
    activation_parameters{activation_kind::sigmoid, "Sigmoid", activation_detail::sigmoid},
    activation_parameters{activation_kind::silu, "Silu", activation_detail::silu},
    activation_parameters{activation_kind::clamp, "Clamp", activation_detail::clamp}};

inline const activation_parameters& activation_spec(activation_kind kind) {
    for (const auto& spec:activation_specs)
        if (spec.kind==kind) return spec;
    throw std::invalid_argument("unsupported activation");
}

inline instruction_sequence activate(activation_kind activation, register_operand value, register_operand temporary,
    register_operand alpha, register_operand beta,
    activation_transcendental_wait transcendental_wait=activation_transcendental_wait::required) {
    for(const auto reg:{value, temporary, alpha, beta}) reg.validate();
    if(value.bank!=operand_bank::vector || temporary.bank!=operand_bank::vector || value.width!=1 || temporary.width!=1 ||
       value.first==temporary.first || alpha.bank!=operand_bank::scalar || beta.bank!=operand_bank::scalar || alpha.width!=1 || beta.width!=1)
        throw std::invalid_argument("activation register shape");
    instruction_sequence out;
    const auto wait_for_transcendental=[&] {
        if (transcendental_wait==activation_transcendental_wait::required) out.emit("s_nop", {std::int64_t(0)});
    };
    switch(activation) {
    case activation_kind::none: break;
    case activation_kind::relu:
        out.emit("v_max_f32", {value, value, std::int64_t(0)}); break;
    case activation_kind::clamp:
        out.emit("v_min_f32", {value, beta, value});
        out.emit("v_max_f32", {value, alpha, value}); break;
    case activation_kind::gelu:
        out.emit("v_mul_f32", {temporary, std::string("0x3d372713"), value});
        out.emit("v_fma_f32", {temporary, value, temporary, std::string("1.0")});
        out.emit("v_mul_f32", {temporary, value, temporary});
        out.emit("v_mul_f32", {temporary, std::string("0x40135761"), temporary});
        out.emit("v_exp_f32", {temporary, temporary});
        wait_for_transcendental();
        out.emit("v_add_f32", {temporary, std::string("1.0"), temporary});
        out.emit("v_rcp_f32", {temporary, temporary});
        wait_for_transcendental();
        out.emit("v_fma_f32", {temporary, std::string("-2.0"), temporary, std::string("2.0")});
        out.emit("v_mul_f32", {temporary, value, temporary});
        out.emit("v_mul_f32", {value, std::string("0.5"), temporary}); break;
    case activation_kind::sigmoid:
        out.emit("v_mul_f32", {value, std::string("0xbfb8aa3b"), value});
        out.emit("v_exp_f32", {value, value});
        wait_for_transcendental();
        out.emit("v_add_f32", {value, std::string("1.0"), value});
        out.emit("v_rcp_f32", {value, value});
        wait_for_transcendental(); break;
    case activation_kind::silu:
        out.emit("v_mul_f32", {temporary, std::string("0xbfb8aa3b"), value});
        out.emit("v_exp_f32", {temporary, temporary});
        wait_for_transcendental();
        out.emit("v_add_f32", {temporary, std::string("1.0"), temporary});
        out.emit("v_rcp_f32", {temporary, temporary});
        wait_for_transcendental();
        out.emit("v_mul_f32", {value, value, temporary}); break;
    default: throw std::invalid_argument("unsupported activation");
    }
    return out;
}
inline instruction_sequence activation_dispatch(register_operand type, register_operand value, register_operand temporary, register_operand alpha, register_operand beta, std::string_view prefix) {
    if(type.bank!=operand_bank::scalar || type.width!=1) throw std::invalid_argument("activation type register shape");
    instruction_sequence out;
    const auto end=std::string(prefix)+"_activation_end";
    const auto label=[&](activation_kind kind) {
        return std::string(prefix)+"_activation_"+std::to_string(static_cast<unsigned>(kind));
    };
    for (const auto& spec:activation_specs) {
        out.emit("s_cmp_eq_u32", {type, std::int64_t(spec.kind)});
        out.emit("s_cbranch_scc1", {label(spec.kind)});
    }
    out.emit("s_branch", {end});
    for (const auto& spec:activation_specs) {
        out.label(label(spec.kind));
        out.append(activate(spec.kind, value, temporary, alpha, beta));
        out.emit("s_branch", {end});
    }
    out.label(end);
    return out;
}
}
