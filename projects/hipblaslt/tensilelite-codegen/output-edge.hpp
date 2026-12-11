// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-variant.hpp"

#include <optional>
#include <utility>

namespace tensilelite::codegen {

struct OutputEdgeInputs {
    OutputVariantInputs output;
    BatchReadBinding alpha,stride_c;
    std::array<BatchReadBinding,2> extents;
    BatchReadOperand buffer_oob;
};

struct OutputEdgeRegisters {
    std::array<Reg,2> coordinates,row_offsets,masks;
    Reg buffer_oob,values,bias,scale,activation_temp;
    std::array<Reg,2> byte_offsets,bias_addresses;
};

struct OutputEdgeLabels {
    std::string_view interior_end,edge_m,edge_n,activation_suffix,end;
};

struct OutputEdgeBetaInputs {
    BatchReadBinding descriptor_c,beta;
    std::array<Reg,2> c_values;
};

inline void validate_output_edge(const OutputEdgeInputs& in,AccumulatorRange accumulators,
                                 const OutputEdgeRegisters& r,const OutputEdgeBetaInputs* beta) {
    const OutputVariantRegisters shared{r.coordinates[0],r.row_offsets[1],r.masks[0].part(0),
        r.byte_offsets[0],r.bias_addresses[0],r.values,r.bias,r.scale,r.activation_temp};
    validate_output_variant(in.output,accumulators,shared);
    const std::array scalar{r.masks[0],r.masks[1],in.output.descriptor_d.reg,in.output.stride_d.reg,
        in.output.workgroup_m.reg,in.output.activation.type.reg,in.output.activation.alpha.reg,
        in.output.activation.beta.reg,in.alpha.reg,in.stride_c.reg,in.extents[0].reg,in.extents[1].reg,
        beta?beta->descriptor_c.reg:Reg{},beta?beta->beta.reg:Reg{}};
    constexpr std::array scalar_widths{2u,2u,4u,1u,1u,1u,1u,1u,1u,1u,1u,1u,4u,1u};
    const std::array vector{r.coordinates[0],r.coordinates[1],r.row_offsets[0],r.row_offsets[1],
        r.buffer_oob,r.values,r.bias,r.scale,r.activation_temp,
        r.byte_offsets[0],r.byte_offsets[1],r.bias_addresses[0],r.bias_addresses[1],
        beta?beta->c_values[0]:Reg{},beta?beta->c_values[1]:Reg{}};
    constexpr std::array vector_widths{1u,1u,1u,1u,1u,2u,1u,1u,1u,1u,1u,1u,1u,1u,1u};
    const auto validate=[](std::span<const Reg> regs,Bank bank,std::span<const unsigned> widths) {
        for(std::size_t i=0;i<regs.size();++i) {
            const auto reg=regs[i];
            reg.validate();
            if(reg.bank!=bank || reg.width!=widths[i] || (bank==Bank::Scalar && reg.first%reg.width))
                throw std::invalid_argument("edge output register shape");
            for(std::size_t j=0;j<i;++j)
                if(reg.first<regs[j].first+regs[j].width && regs[j].first<reg.first+reg.width)
                    throw std::invalid_argument("edge output live registers overlap");
        }
    };
    const auto skipped=beta?0u:2u;
    validate(std::span(scalar).first(scalar.size()-skipped),Bank::Scalar,scalar_widths);
    validate(std::span(vector).first(vector.size()-skipped),Bank::Vector,vector_widths);
}

inline void emit_output_next_edge_row(ReferenceProgram& out,Reg coordinate_n,const std::array<Reg,2>& row_offsets,
    BatchReadBinding stride_c,BatchReadBinding stride_d,std::string before={}) {
    emit_batch_read_instruction(out,"v_add_co_u32",{coordinate_n,BatchReadOperand{"vcc"},coordinate_n,1},
        "// coord1.1: coord1Vgpr += d1*sg1*VW + vc1",std::move(before));
    emit_batch_read_instruction(out,"v_add_u32",{row_offsets[0],row_offsets[0],stride_c.full()},
        "// ROWINC- Move cinRowPtr to next row","\n/* Fix for UseInitialStridesCD, emitAddressSetupCode */\n");
    emit_batch_read_instruction(out,"v_add_u32",{row_offsets[1],row_offsets[1],stride_d.full()},
        "// Move coutRowPtrD to next row");
}

inline void emit_edge_output_batches(ReferenceProgram& out,const OutputEdgeInputs& in,
    AccumulatorRange accumulators,const OutputEdgeRegisters& r,Activation activation,const OutputEdgeBetaInputs* beta) {
    using Op=BatchReadOperand;
    const auto& output=in.output;
    const auto value_at=[&](unsigned member) {
        const auto reg=r.values.part(member);
        return BatchReadOperand{reg,ReferenceRegister{std::string(output.value_alias.alias),
                                                     reg.first-output.value_alias.reg.first}};
    };
    for(unsigned batch=0;batch<accumulators.width/2;++batch) {
        const auto first=batch*2;
        emit_batch_read_instruction(out,"v_mov_b32",{r.buffer_oob,in.buffer_oob},{},
            workspace_store_batch_preamble(batch,true,false,beta!=nullptr));
        for(unsigned member=0;member<2;++member) {
            const auto element=first+member;
            std::string before="/* (d1,vc1,d0,vc0)=(0,"+std::to_string(element)+",0,0) */\n";
            if(element!=0)
                emit_output_next_edge_row(out,r.coordinates[1],r.row_offsets,in.stride_c,output.stride_d,
                                          std::exchange(before,{}));
            emit_output_bounds_mask(out,r.coordinates,in.extents,r.masks,std::move(before));

            const auto offset=r.byte_offsets[member];
            if(beta) {
                emit_output_masked_offset(out,offset,r.row_offsets[0],r.coordinates[0],
                                          r.masks[1],r.buffer_oob,2,"C");
                emit_output_c_load(out,beta->descriptor_c,beta->c_values[member],offset);
            }
            const auto bias_address=r.bias_addresses[member];
            emit_output_bias_address(out,bias_address,r.coordinates[0],r.masks[0].part(0),
                                     output.tile_m,output.workgroup_m);
            if(member==0)
                emit_output_bias_scale_lds_reads(out,output,bias_address,r.bias,r.scale,batch==0);
            emit_output_masked_offset(out,offset,r.row_offsets[1],r.coordinates[0],r.masks[1],r.buffer_oob,2);
        }
        for(unsigned member=0;member<2;++member)
            emit_workspace_store_value(out,output.value_alias,r.values.part(member),accumulators,first+member);
        for(unsigned member=0;member<2;++member) {
            const auto value=value_at(member);
            emit_batch_read_instruction(out,"v_mul_f32",{value,in.alpha.full(),value},"// *= alpha",
                                        member==0?output_alpha_batch_note(first):std::string{});
        }
        emit_batch_read_instruction(out,"s_waitcnt",{beta?Op{0}:Op{"lgkmcnt(0)"}},
            beta?"// wait for Beta, Bias LDS, ScaleAlphaVec":"// wait for Bias LDS, ScaleAlphaVec");
        std::string before="\n/* apply mask, calc new C and issue writes */\n";
        for(unsigned member=0;member<2;++member) {
            const auto value=value_at(member);
            const auto scale_and_bias=out.formats.size();
            const auto old_c=beta?std::optional{OutputBetaValue{beta->c_values[member],beta->beta}}:std::nullopt;
            emit_output_scale_and_bias(out,value,r.scale,r.bias,old_c);
            out.formats[scale_and_bias].before=std::exchange(before,{});
            emit_output_activation(out,activation,value,r.activation_temp,output.activation);
            emit_workspace_buffer_store(out,output.descriptor_d,r.values.part(member),r.byte_offsets[member]);
        }
        emit_batch_read_instruction(out,"s_nop",{0},
            "// 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst");
    }
}

inline void emit_edge_output(ReferenceProgram& out,const OutputEdgeInputs& in,AccumulatorRange accumulators,
    const OutputEdgeRegisters& r,const OutputEdgeLabels& labels,const OutputEdgeBetaInputs* beta) {
    validate_output_edge(in,accumulators,r,beta);
    for(const auto label:{labels.interior_end,labels.edge_m,labels.edge_n}) out.label(std::string(label));
    emit_output_activation_dispatch(out,in.output.activation.type,labels.activation_suffix,
        "\n/* edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch=2 */\n");
    const auto activation_end=output_activation_label("End",labels.activation_suffix);
    for(const auto& [activation,name]:output_activation_cases) {
        out.label(output_activation_label(name,labels.activation_suffix));
        emit_edge_output_batches(out,in,accumulators,r,activation,beta);
        if(activation!=output_activation_cases.back().kind) out.emit("s_branch",{activation_end});
    }
    out.label(activation_end);
    emit_batch_read_instruction(out,"s_branch",{labels.end},"// jump to end");
}

inline void emit_beta_zero_edge(ReferenceProgram& out,const OutputEdgeInputs& in,AccumulatorRange accumulators,
    const OutputEdgeRegisters& r,const OutputEdgeLabels& labels) {
    emit_edge_output(out,in,accumulators,r,labels,nullptr);
}

inline void emit_beta_active_edge(ReferenceProgram& out,const OutputEdgeInputs& in,AccumulatorRange accumulators,
    const OutputEdgeRegisters& r,const OutputEdgeLabels& labels,const OutputEdgeBetaInputs& beta) {
    emit_edge_output(out,in,accumulators,r,labels,&beta);
}
}
