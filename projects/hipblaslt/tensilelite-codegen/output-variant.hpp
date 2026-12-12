// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "epilogue.hpp"
#include "workspace-store.hpp"

namespace tensilelite::codegen {

struct OutputActivationBindings { BatchReadBinding type,alpha,beta; };
struct OutputActivationCase { Activation kind; std::string_view name; };
inline constexpr std::array output_activation_cases{
    OutputActivationCase{Activation::None,"None"}, OutputActivationCase{Activation::Gelu,"Gelu"},
    OutputActivationCase{Activation::Relu,"Relu"}, OutputActivationCase{Activation::Sigmoid,"Sigmoid"},
    OutputActivationCase{Activation::Silu,"Silu"}, OutputActivationCase{Activation::Clamp,"Clamp"}};

inline std::string output_activation_label(std::string_view name,std::string_view suffix={}) {
    return "label_Activation_"+std::string(name)+std::string(suffix);
}

inline void emit_output_activation_dispatch(ReferenceProgram& out,const BatchReadBinding& type,
                                             std::string_view suffix,std::string before={}) {
    for(const auto& [kind,name]:output_activation_cases) {
        const auto id=static_cast<unsigned>(kind);
        emit_batch_read_instruction(out,"s_cmpk_eq_u32",{type.full(),id},
            "// activationType == "+std::to_string(id),std::move(before));
        before.clear();
        emit_batch_read_instruction(out,"s_cbranch_scc1",{BatchReadOperand{output_activation_label(name,suffix)}},
            "// Branch if true");
    }
}

inline std::span<const std::string_view> output_activation_comments(Activation activation) {
    static constexpr std::array<std::string_view,12> gelu{
        "// k1 * x","// 1 + (k1 * x * x)","// x * (1 + k1 * x * x)","//  (fused 2.302208)",
        "// exp step 2","// 1 wait states","// e^2x + 1","// 1 / (e^2x + 1)","// 1 wait states",
        "//  ( + 1 (fused))","// x * (1 + tanh(...))","// 0.5 * x * (1 + tanh(...))"};
    static constexpr std::array<std::string_view,1> relu{"// x = max(0, x)"};
    static constexpr std::array<std::string_view,7> logistic{
        "//  (fused -1.442695)","// exp step 2","// 1 wait states","// 1 + exp(-x)",
        "// 1 / (1 + exp(-x))","// 1 wait states","// x / (1 + exp(-x))"};
    static constexpr std::array<std::string_view,2> clamp{"// min(x, beta)","// max(alpha, min(x, beta))"};
    switch(activation) {
    case Activation::None: return {};
    case Activation::Gelu: return gelu;
    case Activation::Relu: return relu;
    case Activation::Sigmoid: return std::span(logistic).first(6);
    case Activation::Silu: return logistic;
    case Activation::Clamp: return clamp;
    }
    throw std::invalid_argument("unsupported output activation comments");
}

inline void emit_output_activation(ReferenceProgram& out,Activation activation,const BatchReadOperand& value,
                                   Reg temp,const OutputActivationBindings& bindings) {
    const auto reg=std::get<Reg>(value.value);
    const auto body=activate(activation,reg,temp,bindings.alpha.reg,bindings.beta.reg);
    const auto comments=output_activation_comments(activation);
    if(body.nodes().size()!=comments.size()) throw std::logic_error("output activation instruction/comment count");
    for(std::size_t i=0;i<body.nodes().size();++i) {
        const auto& inst=std::get<Instruction>(body.nodes()[i]);
        const auto operand=[&](std::size_t position) -> BatchReadOperand {
            if(activation==Activation::Silu && i==0 && position==1)
                return BatchReadOperand{"-1.4426950408889634"};
            const auto& src=inst.operands.at(position);
            if(const auto bound=std::get_if<Reg>(&src)) {
                if(bound->bank==Bank::Vector && bound->first==reg.first) return value;
                if(bound->bank==Bank::Scalar && bound->first==bindings.alpha.reg.first) return bindings.alpha.full();
                if(bound->bank==Bank::Scalar && bound->first==bindings.beta.reg.first) return bindings.beta.full();
                return *bound;
            }
            if(const auto immediate=std::get_if<std::int64_t>(&src)) return *immediate;
            return BatchReadOperand{std::get<std::string>(src)};
        };
        const std::string comment(comments[i]);
        switch(inst.operands.size()) {
        case 1: emit_batch_read_instruction(out,inst.opcode,{operand(0)},comment); break;
        case 2: emit_batch_read_instruction(out,inst.opcode,{operand(0),operand(1)},comment); break;
        case 3: emit_batch_read_instruction(out,inst.opcode,{operand(0),operand(1),operand(2)},comment); break;
        case 4: emit_batch_read_instruction(out,inst.opcode,{operand(0),operand(1),operand(2),operand(3)},comment); break;
        default: throw std::logic_error("unexpected activation instruction arity");
        }
    }
}

struct OutputVariantInputs {
    BatchReadBinding descriptor_d,stride_d,workgroup_m,value_alias;
    OutputActivationBindings activation;
    unsigned tile_m,bias_lds_offset,scale_lds_offset;
};

struct OutputVariantRegisters {
    // Coordinate and D row offset from the output mapper. All other roles are scratch in this route.
    Reg coordinate_m,row_offset_d,row_delta;
    Reg shared_address,bias_address,values,bias,scale,activation_temp;
};

struct OutputBetaBindings { BatchReadBinding beta,descriptor_c,stride_c; };
struct OutputBetaValue { Reg old_c; BatchReadBinding beta; };
struct InteriorOutputBeta {
    OutputBetaBindings bindings;
    Reg row_offset_c,shared_address_c;
    std::array<Reg,2> values_c;
};

struct OptimizedOutputLabels {
    std::string_view partial_output, factor_output, interior, output_end;
    std::array<std::string_view,2> released_aliases;
};

inline void validate_output_variant(const OutputVariantInputs& in,AccumulatorRange accumulators,
    const OutputVariantRegisters& r,const std::optional<BatchReadBinding>& alpha_pair={}) {
    const std::array scalars{in.descriptor_d.reg,in.stride_d.reg,in.workgroup_m.reg,
        in.activation.type.reg,in.activation.alpha.reg,in.activation.beta.reg,r.row_delta};
    const std::array vectors{r.coordinate_m,r.row_offset_d,r.shared_address,r.bias_address,r.values,
        r.bias,r.scale,r.activation_temp};
    const auto validate=[](std::span<const Reg> live,Bank bank,Reg multireg) {
        for(std::size_t i=0;i<live.size();++i) {
            const auto reg=live[i];
            const auto width=reg.first==multireg.first?multireg.width:1;
            reg.validate();
            if(reg.bank!=bank || reg.width!=width)
                throw std::invalid_argument("output variant register role has wrong shape");
            for(std::size_t j=0;j<i;++j)
                if(reg.first<live[j].first+live[j].width && live[j].first<reg.first+reg.width)
                    throw std::invalid_argument("output variant register roles overlap");
        }
    };
    if(in.descriptor_d.reg.width!=4 || in.descriptor_d.reg.first%4 || r.values.width!=2)
        throw std::invalid_argument("output variant requires descriptor quad and two value registers");
    validate(scalars,Bank::Scalar,in.descriptor_d.reg);
    validate(vectors,Bank::Vector,r.values);
    if(alpha_pair) {
        const auto alpha=alpha_pair->reg;
        alpha.validate();
        if(alpha.bank!=Bank::Scalar || alpha.width!=2 || alpha.first%2)
            throw std::invalid_argument("packed alpha needs an aligned scalar pair");
        for(const auto written:{in.descriptor_d.reg,r.row_delta})
            if(alpha.first<written.first+written.width && written.first<alpha.first+alpha.width)
                throw std::invalid_argument("packed alpha overlaps an output register");
    }
    const auto alias=in.value_alias.reg;
    alias.validate();
    if(alias.bank!=Bank::Vector || r.values.first<alias.first || r.values.first+r.values.width>alias.first+alias.width)
        throw std::invalid_argument("output variant value registers exceed their assembler alias");
    if(!in.tile_m || accumulators.width==0 || accumulators.width%2 ||
       accumulators.width>kPrototypeRegisterBound || accumulators.first>kPrototypeRegisterBound-accumulators.width)
        throw std::invalid_argument("output variant tile width or accumulator range");
}

inline void validate_interior_output_beta(const OutputVariantInputs& in,const OutputVariantRegisters& r,
    const InteriorOutputBeta& beta,const std::optional<BatchReadBinding>& alpha_pair) {
    const auto validate=[](Reg reg,Bank bank,unsigned width) {
        reg.validate();
        if(reg.bank!=bank || reg.width!=width)
            throw std::invalid_argument("beta output register role has wrong shape");
    };
    const auto overlaps=[](Reg a,Reg b) {
        return a.first<b.first+b.width && b.first<a.first+a.width;
    };
    const auto descriptor=beta.bindings.descriptor_c.reg;
    validate(descriptor,Bank::Scalar,4);
    if(descriptor.first%4) throw std::invalid_argument("C descriptor needs an aligned scalar quad");
    for(const auto read:{beta.bindings.beta.reg,beta.bindings.stride_c.reg}) {
        validate(read,Bank::Scalar,1);
        for(const auto written:{descriptor,in.descriptor_d.reg,r.row_delta})
            if(overlaps(read,written)) throw std::invalid_argument("beta or C stride overlaps an output register");
    }
    for(const auto live:{in.descriptor_d.reg,in.stride_d.reg,in.workgroup_m.reg,in.activation.type.reg,
                         in.activation.alpha.reg,in.activation.beta.reg,r.row_delta})
        if(overlaps(descriptor,live)) throw std::invalid_argument("C descriptor overlaps an output register");
    if(alpha_pair && overlaps(descriptor,alpha_pair->reg))
        throw std::invalid_argument("C descriptor overlaps packed alpha");

    validate(beta.row_offset_c,Bank::Vector,1);
    const std::array c_scratch{beta.shared_address_c,beta.values_c[0],beta.values_c[1]};
    for(std::size_t i=0;i<c_scratch.size();++i) {
        const auto dest=c_scratch[i];
        validate(dest,Bank::Vector,1);
        for(const auto live:{r.coordinate_m,r.row_offset_d,beta.row_offset_c,r.shared_address,r.bias_address,
                             r.values,r.bias,r.scale,r.activation_temp})
            if(overlaps(dest,live)) throw std::invalid_argument("C value or address overlaps an output register");
        for(std::size_t j=0;j<i;++j)
            if(overlaps(dest,c_scratch[j])) throw std::invalid_argument("C scratch registers overlap");
    }
    for(const auto dest:{r.shared_address,r.bias_address,r.values,r.bias,r.scale,r.activation_temp})
        if(overlaps(beta.row_offset_c,dest)) throw std::invalid_argument("C row offset overlaps an output register");
}

inline void emit_output_bias_address(ReferenceProgram& out,Reg bias_address,Reg coordinate_m,
    Reg scalar_temp,unsigned tile_m,const BatchReadBinding& workgroup_m,std::string before={}) {
    emit_batch_read_instruction(out,"s_mul_i32",{scalar_temp,tile_m,workgroup_m.full()},
        "// wgp0 * MT0",std::move(before));
    emit_batch_read_instruction(out,"v_sub_u32",{bias_address,coordinate_m,scalar_temp});
    emit_batch_read_instruction(out,"v_lshlrev_b32",{bias_address,{2,HexImmediate{}},bias_address},
        "// Bias address scaled by BPE");
}

inline void emit_output_bias_scale_lds_reads(ReferenceProgram& out,const OutputVariantInputs& in,
    Reg bias_address,Reg bias,Reg scale,bool wait_for_writes,std::string before={}) {
    if(wait_for_writes) {
        emit_batch_read_instruction(out,"s_waitcnt",{BatchReadOperand{"lgkmcnt(0)"}},
            "// Wait for LDS write",std::move(before));
        before.clear();
        out.emit("s_barrier",{},{.comment="// LDS write barrier"});
    }
    out.emit("ds_read_b"+std::to_string(bias.width*32),{bias,bias_address},{.before=std::move(before),.comment="// load Bias",
        .instruction_modifier="offset:"+std::to_string(in.bias_lds_offset)});
    out.emit("ds_read_b"+std::to_string(scale.width*32),{scale,bias_address},{.comment="// load scaleAlpha",
        .instruction_modifier="offset:"+std::to_string(in.scale_lds_offset)});
}

inline void emit_output_bias_scale_reads(ReferenceProgram& out,const OutputVariantInputs& in,
    const OutputVariantRegisters& r,bool initialize,std::string before) {
    if(initialize) {
        emit_output_bias_address(out,r.bias_address,r.coordinate_m,r.row_delta,in.tile_m,in.workgroup_m,
            std::move(before));
        before.clear();
    }
    emit_output_bias_scale_lds_reads(out,in,r.bias_address,r.bias,r.scale,initialize,std::move(before));
}

inline void emit_output_c_load(ReferenceProgram& out,const BatchReadBinding& descriptor_c,
    Reg destination,Reg byte_offset,std::string before={}) {
    const auto descriptor=descriptor_c.full();
    const auto opcode=destination.width==1 ? std::string{"buffer_load_dword"} :
        "buffer_load_dwordx"+std::to_string(destination.width);
    out.emit(opcode,{destination,byte_offset,descriptor.value,std::int64_t{0}},
        {.before=std::move(before),.comment="// load C",.operands={{},{},descriptor.display},
         .instruction_modifier="offen offset:0"});
}

inline void emit_output_beta_fma(ReferenceProgram& out,const BatchReadOperand& value,const OutputBetaValue& beta) {
    emit_batch_read_instruction(out,"v_fmac_f32",{value,beta.old_c,beta.beta.full()},
        "// finalSum = sum*alpha + C*beta");
}

inline void emit_output_scale_and_bias(ReferenceProgram& out,const BatchReadOperand& value,Reg scale,Reg bias,
    const std::optional<OutputBetaValue>& beta={}) {
    emit_batch_read_instruction(out,"v_mul_f32",{value,scale,value},"// *= ScaleAlphaVecVMul");
    if(beta) emit_output_beta_fma(out,value,*beta);
    emit_batch_read_instruction(out,"v_add_f32",{value,bias,value},"// C += bias");
}

inline void emit_output_next_row(ReferenceProgram& out,const BatchReadBinding& descriptor,
    const BatchReadBinding& stride,Reg row_delta,std::string before={}) {
    emit_batch_read_instruction(out,"s_lshl_b32",{row_delta,stride.full(),2},
        "// incToNextRow(1): Scale by BPE",std::move(before));
    emit_batch_read_instruction(out,"s_add_u32",{descriptor.word(0),descriptor.word(0),row_delta},
        "// incToNextRow(1): gra SRD += inc(lower)");
    emit_batch_read_instruction(out,"s_addc_u32",{descriptor.word(1),descriptor.word(1),0},
        "// incToNextRow(1): gra SRD += inc(upper)");
}

inline void emit_output_shared_address(ReferenceProgram& out,Reg address,Reg row_offset,Reg coordinate,
                                       std::string before={}) {
    emit_batch_read_instruction(out,"v_add_lshl_u32",{address,row_offset,coordinate,2},
        "// optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)",
        std::move(before));
}

inline void emit_interior_output_wait(ReferenceProgram& out,bool beta,unsigned element_in_batch) {
    using Op=BatchReadOperand;
    const std::string before="\n/* apply mask, calc new C and issue writes */\n\n";
    if(element_in_batch==0) {
        if(beta) {
            emit_batch_read_instruction(out,"s_waitcnt",{Op{"lgkmcnt(0)"},Op{"vmcnt(1)"}},
                "// vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)",before);
        } else {
            emit_batch_read_instruction(out,"s_waitcnt",{Op{"lgkmcnt(0)"}},
                "// dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)",before);
        }
    } else if(beta) {
        emit_batch_read_instruction(out,"s_waitcnt",{Op{"vmcnt(1)"}},
            "// vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)","\n");
    }
}

inline std::string output_alpha_batch_note(unsigned first) {
    return "\n/* rC *= alpha batchElements=[(0, 0, "+std::to_string(first)+", 0), (0, 0, "+
           std::to_string(first+1)+", 0)] */\n";
}

inline void emit_output_alpha_pair(ReferenceProgram& out,const BatchReadBinding& value_alias,
    Reg values,const BatchReadBinding& alpha_pair,std::string before) {
    const auto alpha=alpha_pair.full();
    const auto index=values.first-value_alias.reg.first;
    const ReferenceRegister packed{std::string(value_alias.alias),index,false,{},true};
    out.emit("v_pk_mul_f32",{values,alpha.value,values},{.before=std::move(before),
        .comment="// *= alpha (pk)",.operands={packed,alpha.display,packed},
        .instruction_modifier="op_sel_hi:[0,1,1]"});
}

inline void emit_output_alpha_pair(ReferenceProgram& out,const BatchReadBinding& value_alias,
    Reg values,const BatchReadBinding& alpha_pair,unsigned first) {
    emit_output_alpha_pair(out,value_alias,values,alpha_pair,output_alpha_batch_note(first));
}

inline void emit_interior_output_batches(ReferenceProgram& out,const OutputVariantInputs& in,
    AccumulatorRange accumulators,const OutputVariantRegisters& r,Activation activation,
    const std::optional<BatchReadBinding>& alpha_pair={},const std::optional<InteriorOutputBeta>& beta={}) {
    const auto element_note=[](unsigned element) {
        return "/* (d1,vc1,d0,vc0)=(0,"+std::to_string(element)+",0,0) */\n";
    };
    for(unsigned batch=0;batch<accumulators.width/2;++batch) {
        const auto first=batch*2;
        auto before=workspace_store_batch_preamble(batch,false,false,beta.has_value())+element_note(first);
        if(beta) {
            const auto& descriptor=beta->bindings.descriptor_c;
            if(batch==0)
                emit_output_shared_address(out,beta->shared_address_c,beta->row_offset_c,r.coordinate_m,std::move(before));
            else
                emit_output_next_row(out,descriptor,beta->bindings.stride_c,r.row_delta,std::move(before));
            before.clear();
            emit_output_c_load(out,descriptor,beta->values_c[0],beta->shared_address_c);
        }
        emit_output_bias_scale_reads(out,in,r,batch==0,std::move(before));
        before=element_note(first+1);
        if(beta) {
            emit_output_next_row(out,beta->bindings.descriptor_c,beta->bindings.stride_c,r.row_delta,std::move(before));
            before.clear();
            emit_output_c_load(out,beta->bindings.descriptor_c,beta->values_c[1],beta->shared_address_c);
        }
        if(batch==0) {
            emit_output_shared_address(out,r.shared_address,r.row_offset_d,r.coordinate_m,std::move(before));
            before.clear();
        }
        emit_workspace_store_value(out,in.value_alias,r.values.part(0),accumulators,first,std::move(before));
        emit_workspace_store_value(out,in.value_alias,r.values.part(1),accumulators,first+1);
        if(alpha_pair) emit_output_alpha_pair(out,in.value_alias,r.values,*alpha_pair,first);
        for(unsigned i=0;i<2;++i) {
            emit_interior_output_wait(out,beta.has_value(),i);
            const auto value=r.values.part(i);
            const BatchReadOperand shown{value,ReferenceRegister{std::string(in.value_alias.alias),
                                                                 value.first-in.value_alias.reg.first}};
            const auto addend=beta?std::optional{OutputBetaValue{beta->values_c[i],beta->bindings.beta}}:std::nullopt;
            emit_output_scale_and_bias(out,shown,r.scale,r.bias,addend);
            emit_output_activation(out,activation,shown,r.activation_temp,in.activation);
            if(first+i!=0) emit_output_next_row(out,in.descriptor_d,in.stride_d,r.row_delta);
            emit_workspace_buffer_store(out,in.descriptor_d,value,r.shared_address);
        }
        emit_batch_read_instruction(out,"s_nop",{0},
            "// 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst");
    }
}

inline void emit_interior_output_variants(ReferenceProgram& out,const OutputVariantInputs& in,
    AccumulatorRange accumulators,const OutputVariantRegisters& r,std::string_view activation_suffix,
    std::string_view output_end,const std::optional<BatchReadBinding>& alpha_pair={},
    const std::optional<InteriorOutputBeta>& beta={}) {
    validate_output_variant(in,accumulators,r,alpha_pair);
    if(beta) validate_interior_output_beta(in,r,*beta,alpha_pair);
    emit_output_activation_dispatch(out,in.activation.type,activation_suffix,
        "\n/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2 */\n");
    const auto activation_end=output_activation_label("End",activation_suffix);
    for(const auto& [activation,name]:output_activation_cases) {
        out.label(output_activation_label(name,activation_suffix));
        emit_interior_output_batches(out,in,accumulators,r,activation,alpha_pair,beta);
        if(activation!=output_activation_cases.back().kind) out.emit("s_branch",{activation_end});
    }
    out.label(activation_end);
    emit_batch_read_instruction(out,"s_branch",{output_end},"// jump to end");
}

inline ReferenceProgram emit_optimized_output(const OutputVariantInputs& in,AccumulatorRange accumulators,
    const OutputVariantRegisters& r,const OptimizedOutputLabels& labels) {
    ReferenceProgram out;
    std::string release;
    for(const auto alias:labels.released_aliases) release+=".set "+std::string(alias)+", UNDEF\n";
    out.label(std::string(labels.partial_output),{.before=std::move(release)});
    out.label(std::string(labels.factor_output));
    out.label(std::string(labels.interior));
    emit_interior_output_variants(out,in,accumulators,r,{},labels.output_end);
    out.label(std::string(labels.output_end));
    out.emit("s_endpgm",{},{.before="\n",.comment="// Kernel End"});
    return out;
}

}
