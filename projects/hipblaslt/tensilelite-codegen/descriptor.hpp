// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "resources.hpp"
#include "target-architecture.hpp"

#include <optional>

namespace tensilelite::codegen {
struct entry_registers {
    bool workgroup_x=true, workgroup_y=true, workgroup_z=true;
    unsigned workitem_id=0;
};
struct kernarg_preload {
    unsigned dwords, dword_offset;
};

struct kernel_descriptor {
    std::string_view symbol;
    resource_usage registers;
    entry_registers entry{};
    unsigned group_segment_bytes=0, private_segment_bytes=0, max_workgroup_size=256;
    declaration_style style=declaration_style::probe;
    std::optional<kernarg_preload> preload=std::nullopt;
    unsigned kernargs_version=0, wavefront=64;
    amdgpu_target target=gfx950_target;
};

inline constexpr unsigned kernarg_pointer_sgprs = 2;

inline void validate_descriptor(const kernel_descriptor& descriptor, const auto& layout) {
    const auto symbol=descriptor.symbol;
    const auto letter=[](char c) { return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_'; };
    if(symbol.empty() || !letter(symbol.front())) throw std::invalid_argument("kernel symbol");
    for(char c:symbol)
        if(!letter(c) && !(c>='0' && c<='9')) throw std::invalid_argument("kernel symbol");
    validate_argument_layout(layout);
    const auto& caps = descriptor.target.descriptor();
    const auto& r=descriptor.registers;
    const auto& entry=descriptor.entry;
    unsigned user_sgprs = kernarg_pointer_sgprs;
    if (descriptor.preload) {
        const auto [dwords, offset]=*descriptor.preload;
        const auto segment_dwords=layout.segment_bytes/4;
        if (!dwords || dwords > caps.kernarg_preload_dwords
            || offset > segment_dwords || dwords > segment_dwords - offset)
            throw std::invalid_argument("descriptor kernarg preload");
        user_sgprs+=dwords;
    }
    const unsigned scalar_entry=user_sgprs+unsigned(entry.workgroup_x)+unsigned(entry.workgroup_y)+
        unsigned(entry.workgroup_z);
    if (entry.workitem_id > 2 || r.scalar < scalar_entry || r.scalar > caps.scalar_register_limit
        || r.vector < entry.workitem_id + 1 || r.vector > caps.vector_register_limit
        || r.accumulator_count > caps.vector_register_limit)
        throw std::invalid_argument("descriptor register resources");
    if (caps.accumulators == accumulator_file::unified) {
        // The offset is in the VGPR bank. The descriptor's next-free field
        // also counts the AGPRs, so it can exceed the size of either bank.
        if (r.accumulator_offset < 4 || r.accumulator_offset % 4 || r.accumulator_offset < r.vector
            || r.accumulator_offset > caps.vector_register_limit)
            throw std::invalid_argument("descriptor register resources");
    } else if (r.accumulator_offset || (caps.accumulators == accumulator_file::none && r.accumulator_count)) {
        throw std::invalid_argument("descriptor register resources");
    }
    if (!supports_wavefront(caps.waves, descriptor.wavefront))
        throw std::invalid_argument("descriptor wavefront is unsupported on this target");
    if(!descriptor.max_workgroup_size || descriptor.max_workgroup_size>256)
        throw std::invalid_argument("prototype workgroup bound");
}
// The full writer can put its configuration banner between these two declarations.
inline void emit_launch_descriptor(std::ostream& out, const kernel_descriptor& descriptor, const auto& layout) {
    validate_descriptor(descriptor, layout);
    const auto& caps = descriptor.target.descriptor();
    const auto& usage=descriptor.registers;
    const auto& entry=descriptor.entry;
    const bool reference=descriptor.style==declaration_style::tensile;
    out << ".amdhsa_kernel " << descriptor.symbol << "\n  .amdhsa_user_sgpr_kernarg_segment_ptr 1\n";
    if (!reference) out << "  .amdhsa_kernarg_size " << layout.segment_bytes << '\n';
    if (caps.accumulators == accumulator_file::unified)
        out << "  .amdhsa_accum_offset " << usage.accumulator_offset << (reference ? " // accvgpr offset\n":"\n");
    const auto next_vgpr = caps.accumulators == accumulator_file::unified
        ? usage.accumulator_offset + usage.accumulator_count
        : std::max(usage.vector, usage.accumulator_count);
    out << "  .amdhsa_next_free_vgpr " << next_vgpr
        << (reference ? " // vgprs\n":"\n")
        << "  .amdhsa_next_free_sgpr " << usage.scalar << (reference ? " // sgprs\n":"\n")
        << "  .amdhsa_group_segment_fixed_size " << descriptor.group_segment_bytes
        << (reference ? " // lds bytes\n":"\n");
    if (caps.waves == wavefront_mode::selectable) {
        const bool wave32 = descriptor.wavefront == 32;
        out << "  .amdhsa_wavefront_size32 " << unsigned(wave32);
        if (reference)
            out << (wave32 ? " // 32-thread wavefronts" : " // 64-thread wavefronts");
        out << '\n';
    }
    out << "  .amdhsa_private_segment_fixed_size " << descriptor.private_segment_bytes << '\n'
        << "  .amdhsa_system_sgpr_workgroup_id_x " << unsigned(entry.workgroup_x) << '\n'
        << "  .amdhsa_system_sgpr_workgroup_id_y " << unsigned(entry.workgroup_y) << '\n'
        << "  .amdhsa_system_sgpr_workgroup_id_z " << unsigned(entry.workgroup_z) << '\n'
        << "  .amdhsa_system_vgpr_workitem_id " << entry.workitem_id << '\n'
        << "  .amdhsa_float_denorm_mode_32 3\n  .amdhsa_float_denorm_mode_16_64 3\n";
    if (descriptor.preload) {
        const auto [dwords, offset]=*descriptor.preload;
        out << "  .amdhsa_user_sgpr_count " << kernarg_pointer_sgprs + dwords << '\n'
            << "  .amdhsa_user_sgpr_kernarg_preload_length " << dwords << '\n'
            << "  .amdhsa_user_sgpr_kernarg_preload_offset " << offset << '\n';
    }
    out << ".end_amdhsa_kernel\n";
}
inline void emit_launch_metadata(std::ostream& out, const kernel_descriptor& descriptor, const auto& layout) {
    validate_descriptor(descriptor, layout);
    const auto name=descriptor.symbol;
    const auto& usage=descriptor.registers;
    const bool reference=descriptor.style==declaration_style::tensile;
    out << ".amdgpu_metadata\n---\n";
    if (descriptor.kernargs_version)
        out << "custom.config:\n  InternalSupportParams:\n    KernArgsVersion: " << descriptor.kernargs_version << '\n';
    out << (reference ? "amdhsa.version:\n  - 1\n  - 1\n":"amdhsa.version: [1, 1]\n")
        << "amdhsa.kernels:\n  - .name: " << name << "\n    .symbol: '" << name << ".kd'\n";
    if (reference)
        out << "    .language:                   OpenCL C\n    .language_version:\n      - 2\n      - 0\n";
    argument_metadata(out, layout, descriptor.style);
    const auto column=reference ? 33u:0u;
    metadata_value(out, "    .group_segment_fixed_size", descriptor.group_segment_bytes, column);
    metadata_value(out, "    .kernarg_segment_align", layout.segment_alignment, column);
    metadata_value(out, "    .kernarg_segment_size", layout.segment_bytes, column);
    metadata_value(out, "    .max_flat_workgroup_size", descriptor.max_workgroup_size, column);
    metadata_value(out, "    .private_segment_fixed_size", descriptor.private_segment_bytes, column);
    if (!reference && descriptor.target.descriptor().accumulators != accumulator_file::none)
        metadata_value(out, "    .agpr_count", usage.accumulator_count);
    metadata_value(out, "    .sgpr_count", usage.scalar, column);
    metadata_value(out, "    .sgpr_spill_count", 0, column);
    metadata_value(out, "    .vgpr_count", usage.vector, column);
    metadata_value(out, "    .vgpr_spill_count", 0, column);
    metadata_value(out, "    .wavefront_size", descriptor.wavefront, column);
    out << "...\n.end_amdgpu_metadata\n";
}
inline void emit_descriptor(std::ostream& out, const kernel_descriptor& descriptor, const auto& layout) {
    validate_descriptor(descriptor, layout);
    out << ".section .rodata,#alloc\n.p2align 6\n";
    emit_launch_descriptor(out, descriptor, layout);
    emit_launch_metadata(out, descriptor, layout);
}
inline void emit_kernel(std::ostream& out, const instruction_sequence& body, const auto& layout, const kernel_descriptor& descriptor) {
    validate_descriptor(descriptor, layout);
    const auto observed=resources(body, 0, 0);
    if(descriptor.registers.scalar<observed.scalar || descriptor.registers.vector<observed.vector)
        throw std::invalid_argument("body exceeds declared register resources");
    const auto name=descriptor.symbol;
    emit_target_directive(out, descriptor.target);
    out<<".text\n.globl "<<name
       <<"\n.p2align 8\n.type "<<name<<",@function\n"<<name<<":\n"<<body
       <<".size "<<name<<", .-"<<name<<"\n";
    emit_descriptor(out, descriptor, layout);
}
}
