// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "resources.hpp"
#include <optional>
namespace tensilelite::codegen {
struct EntryRegisters {
    bool workgroup_x=true,workgroup_y=true,workgroup_z=true;
    unsigned workitem_id=0;
};
struct KernelArgumentPreload {
    unsigned word_count,first_word;
};
enum class DescriptorStyle { Compact, Reference };
struct KernelDescriptor {
    std::string_view symbol;
    ResourceUsage registers;
    EntryRegisters entry{};
    unsigned group_segment_bytes=0,private_segment_bytes=0,max_workgroup_size=256;
    std::optional<KernelArgumentPreload> kernarg_preload{};
};
constexpr void validate_descriptor(const KernelDescriptor& descriptor,const auto& layout) {
    const auto symbol=descriptor.symbol;
    const auto letter=[](char c) { return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_'; };
    if(symbol.empty() || !letter(symbol.front())) throw std::invalid_argument("kernel symbol");
    for(char c:symbol)
        if(!letter(c) && !(c>='0' && c<='9')) throw std::invalid_argument("kernel symbol");
    validate_argument_layout(layout);
    const auto& r=descriptor.registers;
    const auto& entry=descriptor.entry;
    const unsigned scalar_entry=2+unsigned(entry.workgroup_x)+unsigned(entry.workgroup_y)+unsigned(entry.workgroup_z);
    if(entry.workitem_id>2 || r.scalar<scalar_entry || r.scalar>kPrototypeRegisterBound ||
       r.vector<entry.workitem_id+1 || r.vector>kPrototypeRegisterBound ||
       r.accumulator_offset<4 || r.accumulator_offset%4 || r.accumulator_offset<r.vector ||
       r.accumulator_count>kPrototypeRegisterBound ||
       r.accumulator_offset>kPrototypeRegisterBound-r.accumulator_count)
        throw std::invalid_argument("descriptor register resources");
    if(!descriptor.max_workgroup_size || descriptor.max_workgroup_size>256)
        throw std::invalid_argument("prototype workgroup bound");
    if(const auto preload=descriptor.kernarg_preload) {
        constexpr unsigned gfx950_preload_limit=16;
        constexpr unsigned preload_offset_limit=511;
        const unsigned argument_words=layout.segment_bytes/4;
        if(!preload->word_count || preload->word_count>gfx950_preload_limit ||
           preload->first_word>preload_offset_limit || preload->first_word>argument_words ||
           preload->word_count>argument_words-preload->first_word || r.scalar<scalar_entry+preload->word_count)
            throw std::invalid_argument("kernarg preload length, offset or register resources");
    }
}
inline void emit_descriptor_directives(std::ostream& out,const KernelDescriptor& descriptor,
                                       const auto& layout,DescriptorStyle style) {
    validate_descriptor(descriptor,layout);
    const auto& usage=descriptor.registers;
    const auto& entry=descriptor.entry;
    const bool reference=style==DescriptorStyle::Reference;
    out<<".amdhsa_kernel "<<descriptor.symbol<<'\n'
       <<"  .amdhsa_user_sgpr_kernarg_segment_ptr 1\n";
    if(!reference)
        out<<"  .amdhsa_kernarg_size "<<layout.segment_bytes<<'\n';
    out<<"  .amdhsa_accum_offset "<<usage.accumulator_offset<<(reference?" // accvgpr offset":"")<<'\n'
       <<"  .amdhsa_next_free_vgpr "<<usage.accumulator_offset+usage.accumulator_count
       <<(reference?" // vgprs":"")<<'\n'
       <<"  .amdhsa_next_free_sgpr "<<usage.scalar<<(reference?" // sgprs":"")<<'\n'
       <<"  .amdhsa_group_segment_fixed_size "<<descriptor.group_segment_bytes
       <<(reference?" // lds bytes":"")<<'\n'
       <<"  .amdhsa_private_segment_fixed_size "<<descriptor.private_segment_bytes<<'\n'
       <<"  .amdhsa_system_sgpr_workgroup_id_x "<<unsigned(entry.workgroup_x)<<'\n'
       <<"  .amdhsa_system_sgpr_workgroup_id_y "<<unsigned(entry.workgroup_y)<<'\n'
       <<"  .amdhsa_system_sgpr_workgroup_id_z "<<unsigned(entry.workgroup_z)<<'\n'
       <<"  .amdhsa_system_vgpr_workitem_id "<<entry.workitem_id<<'\n'
       <<"  .amdhsa_float_denorm_mode_32 3\n"
       <<"  .amdhsa_float_denorm_mode_16_64 3\n";
    if(const auto preload=descriptor.kernarg_preload)
        out<<"  .amdhsa_user_sgpr_count "<<2+preload->word_count<<'\n'
           <<"  .amdhsa_user_sgpr_kernarg_preload_length "<<preload->word_count<<'\n'
           <<"  .amdhsa_user_sgpr_kernarg_preload_offset "<<preload->first_word<<'\n';
    out<<".end_amdhsa_kernel\n";
}
inline void emit_descriptor(std::ostream& out,const KernelDescriptor& descriptor,const auto& layout) {
    validate_descriptor(descriptor,layout);
    const auto name=descriptor.symbol;
    const auto& usage=descriptor.registers;
    out<<".section .rodata,#alloc\n.p2align 6\n";
    emit_descriptor_directives(out,descriptor,layout,DescriptorStyle::Compact);
    out<<".amdgpu_metadata\n---\namdhsa.version: [1, 1]\namdhsa.kernels:\n"
       <<"  - .name: "<<name<<"\n    .symbol: '"<<name<<".kd'\n";
    argument_metadata(out,layout);
    out<<"    .group_segment_fixed_size: "<<descriptor.group_segment_bytes<<"\n"
       <<"    .kernarg_segment_align: "<<layout.segment_alignment<<"\n"
       <<"    .kernarg_segment_size: "<<layout.segment_bytes<<"\n"
       <<"    .max_flat_workgroup_size: "<<descriptor.max_workgroup_size<<"\n"
       <<"    .private_segment_fixed_size: "<<descriptor.private_segment_bytes<<"\n"
       <<"    .agpr_count: "<<usage.accumulator_count<<"\n"
       <<"    .sgpr_count: "<<usage.scalar<<"\n    .sgpr_spill_count: 0\n    .vgpr_count: "<<usage.vector<<"\n"
       <<"    .vgpr_spill_count: 0\n    .wavefront_size: 64\n...\n.end_amdgpu_metadata\n";
}
inline void emit_kernel(std::ostream& out,const Sequence& body,const auto& layout,const KernelDescriptor& descriptor) {
    validate_descriptor(descriptor,layout);
    const auto observed=resources(body,0,0);
    if(descriptor.registers.scalar<observed.scalar || descriptor.registers.vector<observed.vector)
        throw std::invalid_argument("body exceeds declared register resources");
    const auto name=descriptor.symbol;
    out<<".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl "<<name
       <<"\n.p2align 8\n.type "<<name<<",@function\n"<<name<<":\n"<<body
       <<".size "<<name<<", .-"<<name<<"\n";
    emit_descriptor(out,descriptor,layout);
}
}
