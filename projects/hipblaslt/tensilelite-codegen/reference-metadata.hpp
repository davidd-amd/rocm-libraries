// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "descriptor.hpp"
#include "entry.hpp"

namespace tensilelite::codegen {
struct ReferenceMetadata {
    KernelDescriptor kernel;
    unsigned kernel_args_version;
    WavefrontSize wavefront;
};

inline void emit_reference_metadata(std::ostream& out,const ReferenceMetadata& metadata,const auto& layout) {
    validate_descriptor(metadata.kernel,layout);
    const auto wavefront=static_cast<unsigned>(metadata.wavefront);
    if(wavefront!=32 && wavefront!=64)
        throw std::invalid_argument("metadata wavefront size");
    const auto& kernel=metadata.kernel;
    out<<".amdgpu_metadata\n---\ncustom.config:\n  InternalSupportParams:\n"
       <<"    KernArgsVersion: "<<metadata.kernel_args_version<<'\n'
       <<"amdhsa.version:\n  - 1\n  - 1\namdhsa.kernels:\n"
       <<"  - .name: "<<kernel.symbol<<'\n'
       <<"    .symbol: '"<<kernel.symbol<<".kd'\n"
       <<"    .language:                   OpenCL C\n    .language_version:\n      - 2\n      - 0\n";
    argument_metadata(out,layout,ArgumentMetadataStyle::Reference);
    const auto property=[&](std::string_view key,unsigned value) {
        metadata_key(out,key,33);
        out<<value<<'\n';
    };
    property("    .group_segment_fixed_size:",kernel.group_segment_bytes);
    property("    .kernarg_segment_align:",layout.segment_alignment);
    property("    .kernarg_segment_size:",layout.segment_bytes);
    property("    .max_flat_workgroup_size:",kernel.max_workgroup_size);
    property("    .private_segment_fixed_size:",kernel.private_segment_bytes);
    property("    .sgpr_count:",kernel.registers.scalar);
    property("    .sgpr_spill_count:",0);
    property("    .vgpr_count:",kernel.registers.vector);
    property("    .vgpr_spill_count:",0);
    property("    .wavefront_size:",wavefront);
    out<<"...\n.end_amdgpu_metadata\n";
}
}
