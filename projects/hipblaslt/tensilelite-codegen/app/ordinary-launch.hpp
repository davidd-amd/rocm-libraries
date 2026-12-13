// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-launch-mapping.hpp"
#include "k0-preamble.hpp"
#include "k0-reduction-lds.hpp"

namespace tensilelite::codegen::ordinary {

struct LaunchBindings {
    OrdinaryLdsLayout lds;
    Gfx950GemmEntryRegisters aliases;
    KernelEntryRegisters entry;
    std::array<Reg,2> scalar_offsets,staging,tail_staging;
    Reg terminal_scalar_scratch;
};

constexpr LaunchBindings launch_bindings(const kernel::configuration& config) {
    if(!config.max_workgroup_size)
        throw std::invalid_argument("ordinary launch requires a nonzero workgroup size");
    std::array<unsigned,2> words{};
    for(unsigned side=0;side<words.size();++side) {
        const auto elements=config.depth_u*config.macro_tile[side];
        words[side]=elements/config.max_workgroup_size;
        if(elements%config.max_workgroup_size || (words[side]!=4 && words[side]!=8))
            throw std::invalid_argument("ordinary scalar loads require four or eight transfers per lane");
    }

    constexpr unsigned staging_first=gfx950_value_register_first+gfx950_value_register_count;
    const std::array staging{v(staging_first,words[0]),v(staging_first+words[0],words[1])};
    const auto serial=v(staging.back().first+staging.back().width);
    const std::array tail_staging{v(gfx950_value_register_first,words[0]),
        v(gfx950_value_register_first+words[0],words[1])};

    constexpr unsigned scalar_offset_first=66;
    const std::array offsets{s(scalar_offset_first,words[0]-1),s(scalar_offset_first+words[0]-1,words[1]-1)};
    return {make_ordinary_lds_layout(config),{v(2),v(3),v(0),v(1),v(4),v(5),serial,1,1,words[0],words[1]},
            gfx950_gemm_entry_registers(serial),offsets,staging,tail_staging,
            s(offsets.back().first+offsets.back().width,4)};
}

constexpr ReductionLdsRegisters launch_lds_registers(const RoutedFields& fields,const LaunchBindings& bindings) {
    const auto& aliases=bindings.aliases;
    return {bindings.entry.serial,v(6,10),s(16),{aliases.local_read_a,aliases.local_read_b},
            {aliases.local_write_a,aliases.local_write_b},{fields.m,fields.n},k0::tile_counts};
}

inline std::string kernel_symbol(const kernel::configuration& config) {
    constexpr std::string_view macro_tile="MT32x32x32",workgroup="WG32_8_1";
    constexpr auto tile_pos=k0::kernel_symbol.find(macro_tile), group_pos=k0::kernel_symbol.find(workgroup);
    static_assert(tile_pos<group_pos && group_pos!=std::string_view::npos);

    auto symbol=std::string(k0::kernel_symbol);
    symbol.replace(group_pos,workgroup.size(),"WG"+std::to_string(config.workgroup[0])+
                   "_"+std::to_string(config.workgroup[1])+"_"+std::to_string(config.workgroup[2]));
    symbol.replace(tile_pos,macro_tile.size(),"MT"+std::to_string(config.macro_tile[0])+
                   "x"+std::to_string(config.macro_tile[1])+"x"+std::to_string(config.depth_u));
    return symbol;
}

inline ReferenceMetadata reference_declarations(std::string_view symbol,const kernel::configuration& config,
                                                const LaunchBindings& bindings) {
    const auto entry=gfx950_gemm_entry_inputs(config.launch_layout,bindings.lds.allocated_bytes,true);
    const auto vgprs=bindings.entry.serial.first+bindings.entry.serial.width;
    const auto sgprs=bindings.terminal_scalar_scratch.first+bindings.terminal_scalar_scratch.width;
    constexpr unsigned accumulator_alignment=8;
    const auto accumulator_base=(vgprs+accumulator_alignment-1)&~(accumulator_alignment-1);
    return {{symbol,{sgprs,vgprs,accumulator_base,k0::reference_config.accumulators},{},entry.lds_bytes,0,
             config.max_workgroup_size,KernelArgumentPreload{entry.preload_length,entry.preload_offset}},
            3,WavefrontSize::wave64};
}

struct LaunchPrograms {
    KernelEntry entry;
    RoutedArguments ordinary,grouped;
    k0::GroupedRoute route;
    k0::LaunchGridPrograms grid;
    ReferenceProgram ordinary_lds,grouped_lds;
    std::vector<ReferenceSection> entry_sections;
    std::vector<ReferenceAlias> tile_aliases,aliases;
};

inline LaunchPrograms emit_launch(const kernel::configuration& config,const LaunchBindings& bindings) {
    const auto inputs=gfx950_gemm_entry_inputs(config.launch_layout,bindings.lds.allocated_bytes,true);
    auto entry=emit_kernel_entry(inputs,bindings.entry);
    auto route=k0::emit_grouped_route(entry.bindings,config.macro_tile);
    auto grouped=k0::emit_external_route(route.selected,route.packed_arguments);
    auto ordinary=route.packed_arguments;
    ordinary.route=ArgumentRoute::Ordinary;
    auto grid=k0::emit_launch_grid(entry.bindings,route.selected,ordinary.fields);

    const auto geometry=k0::ordinary_lds_geometry(config,bindings.lds);
    auto ordinary_lds=emit_reduction_lds_setup(launch_lds_registers(ordinary.fields,bindings),geometry);
    auto grouped_lds=emit_reduction_lds_setup(launch_lds_registers(grouped.fields,bindings),geometry,
                                            inputs.ordinary_pool_setup);

    auto sections=gfx950_gemm_entry_assignments(config,bindings.aliases);
    auto tile_aliases=gfx950_gemm_tile_aliases();
    tile_aliases.push_back({"sgprScalarGlobalReadOffsetA",bindings.scalar_offsets[0]});
    tile_aliases.push_back({"sgprScalarGlobalReadOffsetB",bindings.scalar_offsets[1]});
    std::vector<ReferenceAlias> aliases;
    for(const auto& section:sections)
        aliases.insert(aliases.end(),section.aliases.begin(),section.aliases.end());
    aliases.insert(aliases.end(),tile_aliases.begin(),tile_aliases.end());

    return {std::move(entry),std::move(ordinary),std::move(grouped),std::move(route),std::move(grid),
            std::move(ordinary_lds.instructions),std::move(grouped_lds.instructions),std::move(sections),
            std::move(tile_aliases),std::move(aliases)};
}

inline void write_launch_preamble(std::ostream& out,const kernel::configuration& config,
                                  const LaunchPrograms& launch,const ReferenceMetadata& metadata,
                                  std::streamoff* body_start=nullptr) {
    auto banner=k0::reference_config;
    banner.vgprs=metadata.kernel.registers.vector;
    banner.sgprs=metadata.kernel.registers.scalar;
    banner.subgroup_m=config.workgroup[1];
    banner.subgroup_n=config.workgroup[0];
    write_gemm_preamble(out,metadata,banner,config.launch_layout,launch.entry,launch.entry_sections,
                        launch.aliases,body_start);
}

}
