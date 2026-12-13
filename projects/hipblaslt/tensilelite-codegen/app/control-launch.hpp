// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../batch-prepad.hpp"
#include "control-configuration.hpp"
#include "k0-entry-composition.hpp"
#include "k0-gsu.hpp"
#include "k0-preamble.hpp"

namespace tensilelite::codegen::control {

inline constexpr auto lds_layout=make_ordinary_lds_layout(app::k0_16x16_configuration);
inline constexpr unsigned tiles_read_per_lane=
    app::k0_16x16_configuration.depth_u*app::k0_16x16_configuration.macro_tile[0]/
    app::k0_16x16_configuration.max_workgroup_size;
inline constexpr std::array scalar_offsets{s(66,tiles_read_per_lane-1),
    s(66+tiles_read_per_lane-1,tiles_read_per_lane-1)};
inline constexpr unsigned compute_buffer_end=18;
inline constexpr auto entry_registers=gfx950_gemm_entry_registers(v(compute_buffer_end+2*tiles_read_per_lane));
inline constexpr Gfx950GemmEntryRegisters entry_aliases{
    v(2),v(3),v(0),v(1),v(4),v(5),entry_registers.serial,1,1,tiles_read_per_lane,tiles_read_per_lane};
inline constexpr std::array staging_registers{v(compute_buffer_end,entry_aliases.staging_words_a),
    v(compute_buffer_end+entry_aliases.staging_words_a,entry_aliases.staging_words_b)};
inline constexpr auto terminal_scalar_scratch=s(scalar_offsets.back().first+scalar_offsets.back().width,4);

inline constexpr ReductionLdsRegisters launch_lds_registers(const RoutedFields& fields) {
    return {entry_registers.serial,v(6,10),s(16),
            {entry_aliases.local_read_a,entry_aliases.local_read_b},
            {entry_aliases.local_write_a,entry_aliases.local_write_b},
            {fields.m,fields.n},k0::tile_counts};
}

inline std::string kernel_symbol(const kernel::configuration& config) {
    auto symbol=std::string(k0::kernel_symbol);
    constexpr std::string_view macro_tile="MT32x32x32",workgroup="WG32_8_1";
    symbol.replace(symbol.find(macro_tile),macro_tile.size(),"MT"+std::to_string(config.macro_tile[0])+
                   "x"+std::to_string(config.macro_tile[1])+"x"+std::to_string(config.depth_u));
    symbol.replace(symbol.find(workgroup),workgroup.size(),"WG"+std::to_string(config.workgroup[0])+
                   "_"+std::to_string(config.workgroup[1])+"_"+std::to_string(config.workgroup[2]));
    return symbol;
}

inline ReferenceMetadata reference_declarations(std::string_view symbol,const kernel::configuration& config) {
    const auto entry=gfx950_gemm_entry_inputs(config.launch_layout,make_ordinary_lds_layout(config).allocated_bytes,true);
    const auto vgprs=entry_registers.serial.first+entry_registers.serial.width;
    const auto sgprs=terminal_scalar_scratch.first+terminal_scalar_scratch.width;
    constexpr unsigned accumulator_alignment=8;
    const auto accumulators=(vgprs+accumulator_alignment-1)&~(accumulator_alignment-1);
    return {{symbol,{sgprs,vgprs,accumulators,4},{},entry.lds_bytes,0,
             config.max_workgroup_size,KernelArgumentPreload{entry.preload_length,entry.preload_offset}},
            3,WavefrontSize::wave64};
}

struct LaunchPrefix {
    KernelEntryBindings entry;
    RoutedArguments ordinary;
    SplitCoordinates split;
    MappedTile tile;
    std::vector<ReferenceAlias> aliases;
};

inline LaunchPrefix write_launch_prefix(std::ostream& out,const kernel::configuration& config) {
    const auto lds=make_ordinary_lds_layout(config);
    const auto inputs=gfx950_gemm_entry_inputs(config.launch_layout,lds.allocated_bytes,true);
    auto entry=emit_kernel_entry(inputs,entry_registers);
    auto route=k0::emit_grouped_route(entry.bindings,config.macro_tile);
    const auto grouped=k0::emit_external_route(route.selected,route.packed_arguments);
    auto ordinary=route.packed_arguments;
    ordinary.route=ArgumentRoute::Ordinary;
    auto grid=k0::emit_launch_grid(entry.bindings,route.selected,ordinary.fields);
    auto split=k0::normalize_split_y(grid.ordinary,entry.bindings);
    auto tile=k0::map_workgroup(grid.ordinary,split.normalized_y,entry.bindings);
    tile.instructions.trailer.clear();
    const auto geometry=k0::ordinary_lds_geometry(config,lds);
    const auto emit_lds=[&](const RoutedFields& fields,std::string pool={}) {
        return emit_reduction_lds_setup(launch_lds_registers(fields),geometry,std::move(pool));
    };

    const auto sections=gfx950_gemm_entry_assignments(config,entry_aliases);
    std::vector<ReferenceAlias> aliases;
    for(const auto& section:sections)
        aliases.insert(aliases.end(),section.aliases.begin(),section.aliases.end());
    const auto symbol=kernel_symbol(config);
    const auto metadata=reference_declarations(symbol,config);
    auto banner=k0::reference_config;
    banner.vgprs=metadata.kernel.registers.vector;
    banner.sgprs=metadata.kernel.registers.scalar;
    banner.subgroup_m=config.workgroup[1];
    banner.subgroup_n=config.workgroup[0];
    write_gemm_preamble(out,metadata,banner,config.launch_layout,entry,sections,aliases);
    const auto render=[&](const ReferenceProgram& program) {
        render_reference_program(out,program,aliases);
    };
    render(grid.xcc.instructions);
    render(entry.ordinary_dispatch);
    render(emit_lds(ordinary.fields).instructions);
    render(grid.ordinary.instructions);
    render(route.selected.instructions);
    render(route.packed_arguments.instructions);
    render(grouped.instructions);
    render(emit_lds(grouped.fields,inputs.ordinary_pool_setup).instructions);
    render(entry.grouped_early_stop);
    render(grid.grouped.instructions);
    render(grouped.join);

    auto tile_aliases=gfx950_gemm_tile_aliases();
    tile_aliases.push_back({"sgprScalarGlobalReadOffsetA",scalar_offsets[0]});
    tile_aliases.push_back({"sgprScalarGlobalReadOffsetB",scalar_offsets[1]});
    render_reference_aliases(out,tile_aliases);
    aliases.insert(aliases.end(),tile_aliases.begin(),tile_aliases.end());
    render(emit_batch_address_prepad(ordinary,entry.bindings.argument_type,s(16),
        {entry_aliases.srd_shift_a*ordinary_element_bytes,entry_aliases.srd_shift_b*ordinary_element_bytes},
        {"sgprArgType","sgprAddressA","sgprAddressB","label_Skip_Address_Prepad_For_Pointer_Array"}));
    render(k0::alpha_guard_reference(ordinary.fields.alpha,ordinary.fields.k,"label_AlphaNonZero",WavefrontSize::wave64));
    k0::write_tile_setup_begin(out);
    render(split.instructions);
    render(tile.instructions);
    return {entry.bindings,std::move(ordinary),std::move(split),std::move(tile),std::move(aliases)};
}

}
