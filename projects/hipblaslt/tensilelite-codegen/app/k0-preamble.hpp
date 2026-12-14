// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-reference-declarations.hpp"
#include "k0-symbol.hpp"

namespace tensilelite::codegen {

inline void write_gemm_preamble(std::ostream& out,const ReferenceMetadata& metadata,const ReferenceConfig& banner,
                                layout_view layout,const KernelEntry& entry,std::span<const ReferenceSection> sections,
                                std::span<const ReferenceAlias> aliases) {
    const auto symbol=metadata.kernel.symbol;
    render_reference_header(out,{std::string(symbol),"amdgcn-amd-amdhsa--gfx950"});
    emit_descriptor_directives(out,metadata.kernel,layout,DescriptorStyle::Reference);
    render_reference_config(out,banner);
    emit_reference_metadata(out,metadata,layout);
    out<<symbol<<":\n";
    render_reference_sections(out,sections);
    for(const auto* region:{&entry.ordinary,&entry.preload,&entry.common})
        render_reference_program(out,*region,aliases);
}

namespace k0 {

inline void write_preamble(std::ostream& out,std::string_view symbol,const KernelEntry& entry,
                           std::span<const ReferenceAlias> aliases,
                           const kernel::configuration& config=app::k0_configuration) {
    auto banner=reference_config;
    banner.subgroup_m=config.workgroup[1];
    banner.subgroup_n=config.workgroup[0];
    write_gemm_preamble(out,reference_declarations(symbol,config),banner,config.launch_layout,entry,
                        entry_assignments(config),aliases);
}
}
}
