// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "kernel.hpp"

#include <span>

namespace tensilelite::codegen {
enum class Activation : unsigned { None=0,Gelu=3,Relu=5,Sigmoid=6,Silu=11,Clamp=13 };

struct ActivationSpec {
    Activation kind;
    std::string_view label;
    std::span<const std::string_view> comments;
};

namespace activation_detail {
inline constexpr std::array<std::string_view,1> relu{"x = max(0, x)"};
inline constexpr std::array<std::string_view,2> clamp{"min(x, beta)","max(alpha, min(x, beta))"};
inline constexpr std::array<std::string_view,6> sigmoid{
        " (fused -1.442695)","exp step 2","1 wait states","1 + exp(-x)","1 / (1 + exp(-x))","1 wait states"};
inline constexpr std::array<std::string_view,7> silu{
        " (fused -1.442695)","exp step 2","1 wait states","1 + exp(-x)","1 / (1 + exp(-x))","1 wait states",
        "x / (1 + exp(-x))"};
inline constexpr std::array<std::string_view,12> gelu{
        "k1 * x","1 + (k1 * x * x)","x * (1 + k1 * x * x)"," (fused 2.302208)","exp step 2","1 wait states",
        "e^2x + 1","1 / (e^2x + 1)","1 wait states"," ( + 1 (fused))","x * (1 + tanh(...))",
        "0.5 * x * (1 + tanh(...))"};
}

// The reference dispatcher falls through to the first arm for an unknown selector.
inline constexpr std::array activation_specs{
    ActivationSpec{Activation::None,"None",{}},
    ActivationSpec{Activation::Gelu,"Gelu",activation_detail::gelu},
    ActivationSpec{Activation::Relu,"Relu",activation_detail::relu},
    ActivationSpec{Activation::Sigmoid,"Sigmoid",activation_detail::sigmoid},
    ActivationSpec{Activation::Silu,"Silu",activation_detail::silu},
    ActivationSpec{Activation::Clamp,"Clamp",activation_detail::clamp}};

inline const ActivationSpec& activation_spec(Activation kind) {
    for (const auto& spec:activation_specs)
        if (spec.kind==kind) return spec;
    throw std::invalid_argument("unsupported activation");
}

inline Sequence activate(Activation activation,Reg value,Reg temporary,Reg alpha,Reg beta) {
    for(const auto reg:{value,temporary,alpha,beta}) reg.validate();
    if(value.bank!=Bank::Vector || temporary.bank!=Bank::Vector || value.width!=1 || temporary.width!=1 ||
       value.first==temporary.first || alpha.bank!=Bank::Scalar || beta.bank!=Bank::Scalar || alpha.width!=1 || beta.width!=1)
        throw std::invalid_argument("activation register shape");
    Sequence out;
    switch(activation) {
    case Activation::None: break;
    case Activation::Relu:
        out.emit("v_max_f32",{value,value,std::int64_t(0)}); break;
    case Activation::Clamp:
        out.emit("v_min_f32",{value,beta,value});
        out.emit("v_max_f32",{value,alpha,value}); break;
    case Activation::Gelu:
        out.emit("v_mul_f32",{temporary,std::string("0x3d372713"),value});
        out.emit("v_fma_f32",{temporary,value,temporary,std::string("1.0")});
        out.emit("v_mul_f32",{temporary,value,temporary});
        out.emit("v_mul_f32",{temporary,std::string("0x40135761"),temporary});
        out.emit("v_exp_f32",{temporary,temporary});
        out.emit("s_nop",{std::int64_t(0)});
        out.emit("v_add_f32",{temporary,std::string("1.0"),temporary});
        out.emit("v_rcp_f32",{temporary,temporary});
        out.emit("s_nop",{std::int64_t(0)});
        out.emit("v_fma_f32",{temporary,std::string("-2.0"),temporary,std::string("2.0")});
        out.emit("v_mul_f32",{temporary,value,temporary});
        out.emit("v_mul_f32",{value,std::string("0.5"),temporary}); break;
    case Activation::Sigmoid:
        out.emit("v_mul_f32",{value,std::string("0xbfb8aa3b"),value});
        out.emit("v_exp_f32",{value,value});
        out.emit("s_nop",{std::int64_t(0)});
        out.emit("v_add_f32",{value,std::string("1.0"),value});
        out.emit("v_rcp_f32",{value,value});
        out.emit("s_nop",{std::int64_t(0)}); break;
    case Activation::Silu:
        out.emit("v_mul_f32",{temporary,std::string("0xbfb8aa3b"),value});
        out.emit("v_exp_f32",{temporary,temporary});
        out.emit("s_nop",{std::int64_t(0)});
        out.emit("v_add_f32",{temporary,std::string("1.0"),temporary});
        out.emit("v_rcp_f32",{temporary,temporary});
        out.emit("s_nop",{std::int64_t(0)});
        out.emit("v_mul_f32",{value,value,temporary}); break;
    default: throw std::invalid_argument("unsupported activation");
    }
    return out;
}
inline Sequence activation_dispatch(Reg type,Reg value,Reg temporary,Reg alpha,Reg beta,std::string_view prefix) {
    if(type.bank!=Bank::Scalar || type.width!=1) throw std::invalid_argument("activation type register shape");
    Sequence out;
    const auto end=std::string(prefix)+"_activation_end";
    const auto label=[&](Activation kind) {
        return std::string(prefix)+"_activation_"+std::to_string(static_cast<unsigned>(kind));
    };
    for (const auto& spec:activation_specs) {
        out.emit("s_cmp_eq_u32",{type,std::int64_t(spec.kind)});
        out.emit("s_cbranch_scc1",{label(spec.kind)});
    }
    out.emit("s_branch",{end});
    for (const auto& spec:activation_specs) {
        out.label(label(spec.kind));
        out.append(activate(spec.kind,value,temporary,alpha,beta));
        out.emit("s_branch",{end});
    }
    out.label(end);
    return out;
}
}
