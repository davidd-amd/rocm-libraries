// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../launch-xcc.hpp"
#include "../reference-metadata.hpp"
#include "gfx950-gemm-entry.hpp"
#include "gfx950-gemm-reference-entry.hpp"
#include "k1-configuration.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr unsigned lds_bytes=6528;
inline constexpr auto entry_registers=gfx950_gemm_entry_registers(v(27));
inline constexpr Gfx950GemmEntryRegisters entry_aliases{
    v(3),v(4),v(0,2),v(2),v(26),v(5),entry_registers.serial,4,8};
inline constexpr ReferenceConfig banner{
    44,4,70,4,1,app::k1_configuration.workgroup[1],app::k1_configuration.workgroup[0],
    1,1,entry_aliases.srd_shift_a,entry_aliases.srd_shift_b,false,false,false};

inline ReferenceMetadata reference_declarations(std::string_view symbol,
    const kernel::configuration& config=app::k1_configuration) {
    const auto layout=config.launch_layout;
    const auto entry=gfx950_gemm_entry_inputs(layout,lds_bytes,false);
    return {
        {symbol,{banner.sgprs,banner.vgprs,48,banner.accumulators},{},lds_bytes,0,
         config.max_workgroup_size,KernelArgumentPreload{entry.preload_length,entry.preload_offset}},
        3,WavefrontSize::wave64};
}

inline void write_declarations(std::ostream& out,std::string_view symbol) {
    const auto layout=app::k1_configuration.launch_layout;
    const auto metadata=reference_declarations(symbol);
    validate_descriptor(metadata.kernel,layout);
    render_reference_header(out,{std::string(symbol),"amdgcn-amd-amdhsa--gfx950"});
    emit_descriptor_directives(out,metadata.kernel,layout,DescriptorStyle::Reference);
    render_reference_config(out,banner);
    emit_reference_metadata(out,metadata,layout);
}

struct EntryPreamble {
    KernelEntryBindings bindings;
    std::vector<ReferenceAlias> aliases;
    std::string grouped_pool_setup;
    ReferenceProgram grouped_early_stop;
};

inline EntryPreamble write_entry_preamble(std::ostream& out,std::string_view symbol) {
    const auto inputs=gfx950_gemm_entry_inputs(app::k1_configuration.launch_layout,lds_bytes,false);
    auto entry=emit_kernel_entry(inputs,entry_registers);
    const auto sections=gfx950_gemm_entry_assignments(app::k1_configuration,entry_aliases);
    EntryPreamble preamble{entry.bindings,{},inputs.ordinary_pool_setup,std::move(entry.grouped_early_stop)};
    for(const auto& section:sections)
        preamble.aliases.insert(preamble.aliases.end(),section.aliases.begin(),section.aliases.end());
    write_declarations(out,symbol);
    out<<symbol<<":\n";
    render_reference_sections(out,sections);
    const auto& bindings=entry.bindings;
    const auto xcc=emit_xcc_redistribution(
        {{bindings.workgroups.part(0),"sgprWorkGroup0"},{bindings.wgm,"sgprWGM"},bindings.num_workgroups},
        {s(49),s(50),s(51),s(52),s(53),v(12,4)});
    const std::array<const ReferenceProgram*,5> regions{
        &entry.ordinary,&entry.preload,&entry.common,&xcc.instructions,&entry.ordinary_dispatch};
    for(const auto* region:regions)
        render_reference_program(out,*region,preamble.aliases);
    return preamble;
}

}
