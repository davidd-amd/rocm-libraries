// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"
#include "gsu-encoding.hpp"
#include "output-batch-addresses.hpp"

namespace tensilelite::codegen {

struct WorkspaceAddressInputs {
    BatchReadBinding packed_gsu,split_index;
    std::array<BatchReadOperand,3> sizes;
    std::array<BatchReadBinding,2> strides_c;
    unsigned log2_element_bytes;
    GsuEncoding encoding;
    std::string_view descriptor_d_alias,done_label;
    std::array<std::string_view,2> released_aliases{};
};

struct WorkspaceAddressRegisters {
    // The two aligned scalar pairs can be released after address generation.
    Reg displacement_pair,products_pair;
};

struct WorkspaceSlice {
    ReferenceProgram instructions;
    Reg descriptor_c,descriptor_d;
};

inline void validate_workspace_address(const OutputBatchAddresses& descriptors,
    const WorkspaceAddressInputs& in,const WorkspaceAddressRegisters& scratch) {
    const auto live=std::array{descriptors.c,descriptors.d,scratch.displacement_pair,scratch.products_pair,
        in.packed_gsu.reg,in.split_index.reg,in.strides_c[0].reg,in.strides_c[1].reg};
    constexpr std::array widths{4u,4u,2u,2u,1u,1u,1u,1u};
    for(std::size_t i=0;i<live.size();++i) {
        const auto reg=live[i];
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=widths[i] || reg.first%reg.width)
            throw std::invalid_argument("workspace address register shape");
        for(std::size_t j=0;j<i;++j)
            if(reg.first<live[j].first+live[j].width && live[j].first<reg.first+reg.width)
                throw std::invalid_argument("workspace address register roles overlap");
    }
    for(const auto& operand:in.sizes) {
        const auto* size=std::get_if<Reg>(&operand.value);
        if(!size || size->bank!=Bank::Scalar || size->width!=1)
            throw std::invalid_argument("workspace dimensions need scalar words");
        size->validate();
        for(const auto reg:live)
            if(size->first>=reg.first && size->first<reg.first+reg.width)
                throw std::invalid_argument("workspace dimension overlaps a live register");
    }
    const auto mask=in.encoding.count_mask;
    if(!mask || (mask&(mask+1)) || (mask&(in.encoding.coalesced_k|in.encoding.round_robin_workgroups)))
        throw std::invalid_argument("workspace split count mask is invalid");
    if(in.log2_element_bytes>=32 || in.done_label.empty())
        throw std::invalid_argument("workspace layout requires an element shift and a join label");
}

inline WorkspaceSlice emit_workspace_address(const OutputBatchAddresses& descriptors,
    const WorkspaceAddressInputs& in,const WorkspaceAddressRegisters& scratch) {
    validate_workspace_address(descriptors,in,scratch);

    using Op=BatchReadOperand;
    ReferenceProgram out;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(comment),std::move(before));
    };
    const auto word=[](BatchReadBinding binding) {
        return Op{binding.reg,output_reference_register(binding.alias)};
    };
    const auto disp=scratch.displacement_pair,products=scratch.products_pair;
    const auto low=disp.part(0),high=disp.part(1),product_low=products.part(0),product_high=products.part(1);
    const auto index=word(in.split_index);
    const auto mask=Op{in.encoding.count_mask,HexImmediate{}};
    emit("s_and_b32",{low,word(in.packed_gsu),mask},"// Restore GSU");
    emit("s_cmp_eq_u32",{low,1},"// GSU == 1 ?");
    emit("s_cbranch_scc1",{Op{in.done_label}},"// branch if GSU == 1");
    emit("s_mul_hi_u32",{high,in.sizes[0],index},"// Free0",
         "// GSU Output Buffer offset: Free0 + (Free1-1)*StrideC1J + (Free2-1)*StrideCK * GSUIdx * bpe%s\n");
    emit("s_mul_i32",{low,in.sizes[0],index},"// Free0");

    for(unsigned axis=1;axis<in.sizes.size();++axis) {
        const auto comment="// Free"+std::to_string(axis);
        const auto stride=word(in.strides_c[axis-1]);
        emit("s_sub_u32",{product_low,in.sizes[axis],1},comment);
        emit("s_mul_i32",{product_low,product_low,index},comment);
        emit("s_mul_hi_u32",{product_high,product_low,stride},comment);
        emit("s_mul_i32",{product_low,product_low,stride},comment);
        emit("s_add_u32",{low,low,product_low},comment);
        emit("s_addc_u32",{high,high,product_high},comment);
    }

    emit("s_lshl_b64",{disp,disp,in.log2_element_bytes},"// scale by bpe");
    const auto lo=Op{descriptors.d.part(0),output_reference_register(in.descriptor_d_alias,0,true)};
    const auto hi=Op{descriptors.d.part(1),output_reference_register(in.descriptor_d_alias,1)};
    emit("s_add_u32",{lo,lo,low},"// add lo GSU offset to SRD");
    emit("s_addc_u32",{hi,hi,high},"// add hi GSU offset to SRD");
    out.label(std::string(in.done_label));
    for(const auto alias:in.released_aliases)
        if(!alias.empty())
            out.trailer+=".set "+std::string(alias)+", UNDEF\n";
    out.trailer+='\n';

    return {std::move(out),descriptors.c,descriptors.d};
}
}
