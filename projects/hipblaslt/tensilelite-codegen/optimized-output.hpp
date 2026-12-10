// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-activation.hpp"
#include "output-staging.hpp"

namespace tensilelite::codegen {

struct OptimizedOutputLabels {
    std::array<std::string_view,3> stores;
    std::array<std::string_view,6> activation;
    std::string_view activation_end,store_end;
};

struct OptimizedOutputInputs {
    RegisterName mapped_x, stride_d; // Single read-only SGPRs.
    OptimizedOutputLabels labels;
};

struct OptimizedOutputRegisters {
    // The result alias contains both VGPRs. Store uses them unaliased;
    // element operations spell their offsets relative to the alias.
    RegisterName value_base;
    Reg value_pair;
    Reg d_address,lds_address,bias,scale,activation; // Five single VGPRs.
    Reg scratch; // One SGPR. Reused for the M origin and D row increments.
};

namespace optimized_output_detail {

using reduction_detail::Writer;
using batch_detail::hex;
using batch_detail::named;
using batch_detail::no_overlap;
using batch_detail::shape;

inline void validate(const OutputSetup& setup,const OptimizedOutputInputs& in,const OptimizedOutputRegisters& r) {
    const auto& o=setup.lanes;
    const std::array vec_live{o.m,o.n,o.c_row,o.d_row};
    const std::array vec_scratch{r.d_address,r.lds_address,r.bias,r.scale,r.activation};
    for (auto live:vec_live) shape(live,Bank::Vector,1);
    for (auto tmp:vec_scratch) shape(tmp,Bank::Vector,1);
    shape(r.value_pair,Bank::Vector,2);
    r.value_base.range.validate();
    if (r.value_base.range.bank!=Bank::Vector || r.value_pair.first<r.value_base.range.first ||
        r.value_pair.first+2>r.value_base.range.first+r.value_base.range.width)
        throw std::invalid_argument("output value alias must contain the result pair");
    no_overlap(vec_scratch,vec_live);
    no_overlap(std::array{r.value_pair},vec_scratch);
    no_overlap(std::array{r.value_pair},vec_live);
    shape(in.mapped_x.range,Bank::Scalar,1);
    shape(in.stride_d.range,Bank::Scalar,1);
    shape(r.scratch,Bank::Scalar,1);
    no_overlap(std::array{r.scratch},std::array{in.mapped_x.range,in.stride_d.range,
        setup.store_descriptors[1].range,setup.epilogue.activation_alpha.range,
        setup.epilogue.activation_beta.range,setup.epilogue.activation_type.range});
}

inline void batch_heading(Writer& w,unsigned batch) {
    w.comment("optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0");
    w.blank();
    w.assembly.sections.emplace_back(ReferenceDeclarations{reference_detail::divider});
    w.comment("Global Write Batch #"+std::to_string(batch)+" (d1,d0,vc1,vc0) =");
    auto line="   (0,0,"+std::to_string(2*batch)+",0:vw1); (0,0,"+std::to_string(2*batch+1)+",0:vw1)";
    line.resize(38,' ');
    w.comment(std::move(line));
    w.assembly.sections.emplace_back(ReferenceDeclarations{reference_detail::divider});
    w.block("calc coords, apply mask, and issue loads (if necessary)");
}

inline void row_increment(Writer& w,RegisterName d,RegisterName stride,Reg scratch) {
    const auto lo=named(d,0,1,true),hi=named(d,1);
    w.op("incToNextRow(1): Scale by BPE","s_lshl_b32",scratch,named(stride),2);
    w.op("incToNextRow(1): gra SRD += inc(lower)","s_add_u32",lo,lo,scratch);
    w.op("incToNextRow(1): gra SRD += inc(upper)","s_addc_u32",hi,hi,0);
}

inline void store_variant(Writer& w,const OutputSetup& setup,OutputLdsOffsets lds,const OptimizedOutputInputs& in,
    const OptimizedOutputRegisters& r,Activation activation) {
    const auto& o=setup.lanes;
    const auto& e=setup.epilogue;
    const auto d=setup.store_descriptors[1];
    const auto alias_offset=r.value_pair.first-r.value_base.range.first;
    for (unsigned batch=0;batch<2;++batch) {
        batch_heading(w,batch);
        const unsigned first=2*batch;
        w.comment("(d1,vc1,d0,vc0)=(0,"+std::to_string(first)+",0,0)");
        if (batch==0) {
            w.op("wgp0 * MT0","s_mul_i32",r.scratch,32,named(in.mapped_x));
            w.op("","v_sub_u32",r.lds_address,o.m,r.scratch);
            w.op("Bias address scaled by BPE","v_lshlrev_b32",r.lds_address,hex(2),r.lds_address);
            w.wait("Wait for LDS write");
            w.op("LDS write barrier","s_barrier");
        }
        w.memory({lds.bias},"load Bias","ds_read_b32",r.bias,r.lds_address);
        w.memory({lds.scale},"load scaleAlpha","ds_read_b32",r.scale,r.lds_address);
        w.comment("(d1,vc1,d0,vc0)=(0,"+std::to_string(first+1)+",0,0)");
        if (batch==0) {
            const auto comment="optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. "
                "BSHERE:coord0=0, coord0Vgpr="+std::to_string(o.m.first)+" (multiple bpe)";
            w.op(comment,"v_add_lshl_u32",r.d_address,o.d_row,o.m,2);
        }
        for (unsigned i=0;i<2;++i) {
            const auto element=first+i;
            const auto accumulator="acc"+std::to_string(setup.accumulators.first+element);
            w.op("copy acc to vreg["+std::to_string(element)+"]","v_accvgpr_read_b32",
                named(r.value_base,alias_offset+i,1,true),std::string_view(accumulator));
        }
        w.block("apply mask, calc new C and issue writes");
        w.blank();
        w.wait("dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)");
        for (unsigned i=0;i<2;++i) {
            const auto value=named(r.value_base,alias_offset+i,1,true);
            w.op("*= ScaleAlphaVecVMul","v_mul_f32",value,r.scale,value);
            w.op("C += bias","v_add_f32",value,r.bias,value);
            emit_reference_activation(w,activation,value,r.activation,e.activation_alpha,e.activation_beta);
            if (first+i) row_increment(w,d,in.stride_d,r.scratch);
            w.memory({0,true},"store D","buffer_store_dword",r.value_pair.part(i),r.d_address,named(d,0,4),0);
        }
        w.op("1 wait state required when next inst writes vgprs held by previous dwordx4 store inst","s_nop",0);
    }
}

} // namespace optimized_output_detail

inline KernelAssembly emit_optimized_output_stores(const OutputSetup& setup,OutputLdsOffsets lds,
    const OptimizedOutputInputs& in,const OptimizedOutputRegisters& r) {
    using namespace optimized_output_detail;
    validate(setup,in,r);
    Writer w;
    for (auto label:in.labels.stores) w.label(label);
    w.block("edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2");
    emit_reference_activation_dispatch(w,setup.epilogue.activation_type,in.labels.activation);
    for (unsigned i=0;i<output_activation_order.size();++i) {
        w.label(in.labels.activation[i]);
        store_variant(w,setup,lds,in,r,output_activation_order[i]);
        if (i+1<output_activation_order.size()) w.branch("s_branch",in.labels.activation_end);
    }
    w.label(in.labels.activation_end);
    w.op("jump to end","s_branch",in.labels.store_end);
    w.label(in.labels.store_end);
    w.blank();
    w.op("Kernel End","s_endpgm");
    return std::move(w.assembly);
}

} // namespace tensilelite::codegen
