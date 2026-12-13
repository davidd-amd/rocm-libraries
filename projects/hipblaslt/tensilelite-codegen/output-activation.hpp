// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "epilogue.hpp"
#include "reduction-writer.hpp"

namespace tensilelite::codegen {

inline std::string reference_activation_label(std::string_view name,std::string_view suffix) {
    return std::string("label_Activation_").append(name).append(suffix);
}

template<class arm_emitter>
inline void emit_reference_activation_routes(reduction_detail::writer& w,register_name type,
    std::string_view suffix,const arm_emitter& emit_arm) {
    for (const auto& spec:activation_specs) {
        const auto kind=static_cast<unsigned>(spec.kind);
        w.op("activationType == "+std::to_string(kind),"s_cmpk_eq_u32",batch_detail::named(type),kind);
        const auto target=reference_activation_label(spec.label,suffix);
        w.op("Branch if true","s_cbranch_scc1",std::string_view(target));
    }
    const auto join=reference_activation_label("End",suffix);
    for (const auto& spec:activation_specs) {
        w.label(reference_activation_label(spec.label,suffix));
        emit_arm(spec.kind);
        if (&spec!=&activation_specs.back()) w.branch("s_branch",join);
    }
    w.label(join);
}

namespace output_activation_detail {

template<std::size_t count>
inline void append_activation_node(instruction_sequence& seq,const assembly_instruction& inst) {
    [&]<std::size_t... indices>(std::index_sequence<indices...>) {
        seq.emit(inst.opcode,{inst.operands[indices]...});
    }(std::make_index_sequence<count>{});
}

} // namespace output_activation_detail

// The operand style can name either an ordinary or an optimized output VGPR.
inline void emit_reference_activation(reduction_detail::writer& w,activation_kind kind,
    batch_detail::styled_operand value,register_operand temporary,register_name alpha,register_name beta) {
    using namespace output_activation_detail;
    using batch_detail::named;
    const auto* reg=std::get_if<register_operand>(&value.value);
    if (!reg) throw std::invalid_argument("activation result must be a register");
    auto seq=activate(kind,*reg,temporary,alpha.range,beta.range);
    if (seq.nodes().empty()) return;
    if (kind==activation_kind::silu) {
        // The shared operation uses the equivalent FP32 hexadecimal literal.
        // Keep the historical decimal token in the K0 reference rendering.
        instruction_sequence decimal;
        bool first=true;
        for (const auto& node:seq.nodes()) {
            auto inst=std::get<assembly_instruction>(node);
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
    std::vector<reference_node_style> styles;
    const auto comments=activation_spec(kind).comments;
    const auto same=[](register_operand a,register_operand b) { return a.bank==b.bank && a.first==b.first && a.width==b.width; };
    for (const auto& node:seq.nodes()) {
        const auto& inst=std::get<assembly_instruction>(node);
        std::vector<reference_operand> formats(inst.operands.size());
        for (std::size_t i=0;i<inst.operands.size();++i) {
            if (const auto* item=std::get_if<register_operand>(&inst.operands[i])) {
                if (same(*item,*reg)) formats[i]=value.format;
                else if (same(*item,alpha.range)) formats[i]=named(alpha).format;
                else if (same(*item,beta.range)) formats[i]=named(beta).format;
            }
        }
        if (styles.size()>=comments.size()) throw std::invalid_argument("activation comment shape");
        styles.emplace_back(std::move(formats),comments[styles.size()]);
    }
    if (styles.size()!=comments.size()) throw std::invalid_argument("activation comment shape");
    w.assembly.sections.emplace_back(reference_instructions{std::move(seq),std::move(styles)});
}

} // namespace tensilelite::codegen
