// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../launch-grid.hpp"
#include "../reduction-lds-setup.hpp"
#include "k0-grouped.hpp"
#include "k1-grouped.hpp"
#include "k1-preamble.hpp"

namespace tensilelite::app {

inline constexpr codegen::ReductionLdsGeometry k1_lds_geometry{
    64,k1_configuration.mfma[1],1,2,k1_configuration.depth_u,1,k1_configuration.macro_tile,
    {{{32,4,64,0,128,8,0,8,codegen::WaveSeparatedLdsLoad{8,2,4}},
      {1,64,64,0,128,32,1152,2,codegen::WaveSeparatedLdsLoad{32,1,8}}}}};

}

namespace tensilelite::codegen::k1 {

struct LaunchSetup {
    ReductionLdsSetup ordinary_lds, grouped_lds;
    RawGrid ordinary_grid, grouped_grid;
};

inline ReductionLdsRegisters launch_lds_registers(const RoutedFields& fields) {
    return {entry_registers.serial,v(6,10),s(16),
            {entry_aliases.local_read_a,entry_aliases.local_read_b},
            {entry_aliases.local_write_a,entry_aliases.local_write_b},
            {fields.m,fields.n},k0::tile_counts};
}

inline LaunchSetup make_launch_setup(const EntryPreamble& preamble,const RoutedFields& ordinary,
                                    const RoutedArguments& grouped) {
    const auto& entry=preamble.bindings;
    const auto inputs=[&](Reg flattened) {
        return GridInputs{{flattened,"sgprWorkGroup0"},{k0::tile_counts[0],"sgprNumWorkGroups0"},
                          {k0::tile_counts[1],"sgprNumWorkGroups1"},{entry.split_config,"sgprGSU"}};
    };
    const GridDecodeRegisters scratch{{entry.workgroups.part(1),"sgprWorkGroup1"},
        {entry.workgroups.part(2),"sgprWorkGroup2"},s(16),s(17),v(12),v(13)};
    return {
        emit_reduction_lds_setup(launch_lds_registers(ordinary),app::k1_lds_geometry),
        emit_reduction_lds_setup(launch_lds_registers(grouped.fields),app::k1_lds_geometry,preamble.grouped_pool_setup),
        emit_grid_decode(inputs(entry.workgroups.part(0)),scratch,OrdinaryGridExit{k0::grouped_names().route_join}),
        emit_grid_decode(inputs(grouped.local_workgroup),scratch,
            GroupedGridExit{{grouped.fields.batch_count,ReferenceRegister{"sgprSizesFree",2}},
                            "label_EarlyStop_if_wg_exceed","label_NoEarlyStop_wgExceed"})};
}

inline void write_ordinary_launch_setup(std::ostream& out,const LaunchSetup& launch,const EntryPreamble& entry) {
    render_reference_program(out,launch.ordinary_lds.instructions,entry.aliases);
    render_reference_program(out,launch.ordinary_grid.instructions,entry.aliases);
}

inline void write_grouped_launch_setup(std::ostream& out,const LaunchSetup& launch,const EntryPreamble& entry,
                                      const RoutedArguments& grouped) {
    render_reference_program(out,launch.grouped_lds.instructions,entry.aliases);
    render_reference_program(out,entry.grouped_early_stop,entry.aliases);
    render_reference_program(out,launch.grouped_grid.instructions,entry.aliases);
    render_reference_program(out,grouped.join,entry.aliases);
}

}
