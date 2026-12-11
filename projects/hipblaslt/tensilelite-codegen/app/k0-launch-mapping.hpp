// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../launch-grid.hpp"
#include "../launch-wgm.hpp"
#include "../launch-xcc.hpp"
#include "k0-grouped.hpp"

namespace tensilelite::codegen::k0 {

struct LaunchGridPrograms {
    XccRedistribution xcc;
    RawGrid ordinary, grouped;
};

inline LaunchGridPrograms emit_launch_grid(const KernelEntryBindings& entry,const GroupedSelection& selected,
                                           const RoutedFields& fields) {
    constexpr std::string_view workgroup_x="sgprWorkGroup0";
    const auto names=grouped_names();
    auto xcc=emit_xcc_redistribution({{entry.workgroups.part(0),workgroup_x},{entry.wgm,"sgprWGM"},
                                      entry.num_workgroups},{s(49),s(50),s(51),s(52),s(53),v(12,4)});
    const auto inputs=[&](Reg flattened) {
        return GridInputs{{flattened,workgroup_x},{tile_counts[0],"sgprNumWorkGroups0"},
                          {tile_counts[1],"sgprNumWorkGroups1"},{entry.split_config,"sgprGSU"}};
    };
    const GridDecodeRegisters scratch{{entry.workgroups.part(1),"sgprWorkGroup1"},
        {entry.workgroups.part(2),"sgprWorkGroup2"},s(16),s(17),v(12),v(13)};
    auto ordinary=emit_grid_decode(inputs(xcc.flattened),scratch,OrdinaryGridExit{names.route_join});
    auto grouped=emit_grid_decode(inputs(selected.local_workgroup),scratch,
        GroupedGridExit{{fields.batch_count,ReferenceRegister{"sgprSizesFree",2}},
                        "label_EarlyStop_if_wg_exceed","label_NoEarlyStop_wgExceed"});
    return {std::move(xcc),std::move(ordinary),std::move(grouped)};
}

inline MappedTile map_workgroup(const RawGrid& grid,NormalizedTileY normalized_y,const KernelEntryBindings& entry) {
    const WorkgroupMapInputs inputs{entry.wgm,tile_counts[0],tile_counts[1],
        {"sgprWorkGroup0","sgprWorkGroup1","sgprNumWorkGroups0","sgprNumWorkGroups1","sgprWGM",
         "label_WGMPositive","label_WGM"}};
    constexpr WorkgroupMapRegisters scratch{s(16),s(17),s(18),s(19),s(20),v(12,2),v(14,2)};
    return emit_workgroup_mapping(grid.raw_x,normalized_y,grid.batch,inputs,scratch);
}

}
