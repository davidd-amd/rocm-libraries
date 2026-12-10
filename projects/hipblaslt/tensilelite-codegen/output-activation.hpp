// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "epilogue.hpp"
#include "reduction-writer.hpp"

#include <span>

namespace tensilelite::codegen {

inline constexpr std::array output_activation_order{
    Activation::None,Activation::Gelu,Activation::Relu,Activation::Sigmoid,Activation::Silu,Activation::Clamp};

inline void emit_reference_activation_dispatch(reduction_detail::Writer& w,RegisterName type,
    const std::array<std::string_view,6>& arms) {
    for (unsigned i=0;i<output_activation_order.size();++i) {
        const auto kind=static_cast<unsigned>(output_activation_order[i]);
        w.op("activationType == "+std::to_string(kind),"s_cmpk_eq_u32",batch_detail::named(type),kind);
        w.op("Branch if true","s_cbranch_scc1",arms[i]);
    }
}

namespace output_activation_detail {

inline std::span<const std::string_view> activation_comments(Activation kind) {
    static constexpr std::array<std::string_view,0> none{};
    static constexpr std::array<std::string_view,1> relu{"x = max(0, x)"};
    static constexpr std::array<std::string_view,2> clamp{"min(x, beta)","max(alpha, min(x, beta))"};
    static constexpr std::array<std::string_view,6> sigmoid{
        " (fused -1.442695)","exp step 2","1 wait states","1 + exp(-x)","1 / (1 + exp(-x))","1 wait states"};
    static constexpr std::array<std::string_view,7> silu{
        " (fused -1.442695)","exp step 2","1 wait states","1 + exp(-x)","1 / (1 + exp(-x))","1 wait states",
        "x / (1 + exp(-x))"};
    static constexpr std::array<std::string_view,12> gelu{
        "k1 * x","1 + (k1 * x * x)","x * (1 + k1 * x * x)"," (fused 2.302208)","exp step 2","1 wait states",
        "e^2x + 1","1 / (e^2x + 1)","1 wait states"," ( + 1 (fused))","x * (1 + tanh(...))",
        "0.5 * x * (1 + tanh(...))"};
    switch (kind) {
    case Activation::None: return none;
    case Activation::Gelu: return gelu;
    case Activation::Relu: return relu;
    case Activation::Sigmoid: return sigmoid;
    case Activation::Silu: return silu;
    case Activation::Clamp: return clamp;
    }
    throw std::invalid_argument("output activation");
}

template<std::size_t Count>
inline void append_activation_node(Sequence& seq,const Instruction& inst) {
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        seq.emit(inst.opcode,{inst.operands[I]...});
    }(std::make_index_sequence<Count>{});
}

} // namespace output_activation_detail

// The operand style can name either an ordinary or an optimized output VGPR.
inline void emit_reference_activation(reduction_detail::Writer& w,Activation kind,
    batch_detail::StyledOperand value,Reg temporary,RegisterName alpha,RegisterName beta) {
    using namespace output_activation_detail;
    using batch_detail::named;
    const auto* reg=std::get_if<Reg>(&value.value);
    if (!reg) throw std::invalid_argument("activation result must be a register");
    auto seq=activate(kind,*reg,temporary,alpha.range,beta.range);
    if (seq.nodes().empty()) return;
    if (kind==Activation::Silu) {
        // The shared operation uses the equivalent FP32 hexadecimal literal.
        // Keep the historical decimal token in the K0 reference rendering.
        Sequence decimal;
        bool first=true;
        for (const auto& node:seq.nodes()) {
            auto inst=std::get<Instruction>(node);
            if (std::exchange(first,false)) inst.operands[1]=std::string("-1.4426950408889634");
            switch (inst.operands.size()) {
            case 1: append_activation_node<1>(decimal,inst); break;
            case 2: append_activation_node<2>(decimal,inst); break;
            case 3: append_activation_node<3>(decimal,inst); break;
            default: throw std::invalid_argument("SiLU activation operand shape");
            }
        }
        seq=std::move(decimal);
    }
    std::vector<ReferenceNodeStyle> styles;
    const auto comments=activation_comments(kind);
    const auto same=[](Reg a,Reg b) { return a.bank==b.bank && a.first==b.first && a.width==b.width; };
    for (const auto& node:seq.nodes()) {
        const auto& inst=std::get<Instruction>(node);
        std::vector<ReferenceOperand> formats(inst.operands.size());
        for (std::size_t i=0;i<inst.operands.size();++i) {
            if (const auto* item=std::get_if<Reg>(&inst.operands[i])) {
                if (same(*item,*reg)) formats[i]=value.format;
                else if (same(*item,alpha.range)) formats[i]=named(alpha).format;
                else if (same(*item,beta.range)) formats[i]=named(beta).format;
            }
        }
        if (styles.size()>=comments.size()) throw std::invalid_argument("activation comment shape");
        styles.emplace_back(std::move(formats),comments[styles.size()]);
    }
    if (styles.size()!=comments.size()) throw std::invalid_argument("activation comment shape");
    w.assembly.sections.emplace_back(ReferenceInstructions{std::move(seq),std::move(styles)});
}

} // namespace tensilelite::codegen
