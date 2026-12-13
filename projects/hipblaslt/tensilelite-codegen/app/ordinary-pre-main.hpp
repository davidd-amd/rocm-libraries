// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "ordinary-launch.hpp"
#include "k0-workspace-address.hpp"

namespace tensilelite::codegen::ordinary {

struct PreMain {
    k0::SplitPartition split;
    k0::BatchAddresses bases;
    k0::StaggerTraversal stagger;
    OutputBatchAddresses descriptors;
    WorkspaceSlice workspace;
};

inline PreMain emit_pre_main(const RawGrid& grid,const KernelEntryBindings& entry,const RoutedArguments& args,
    std::span<const ReferenceAlias> aliases,const kernel::configuration& config,const LaunchBindings& bindings,
    TileCountLowering lower_full_tile_count) {
    constexpr BatchReadScratch read_scratch{s(16,2),s(18,2),s(20),v(12)};
    const auto scalar_scratch=bindings.terminal_scalar_scratch;
    const auto staged_b=bindings.tail_staging[1];
    const auto tail_divide=v(staged_b.first+staged_b.width,2);
    const auto scalar_pair=s(scalar_scratch.first,2);
    const auto address_scratch=s(scalar_scratch.first+2,2);
    auto split=k0::emit_split_partition(grid,entry,args.fields,read_scratch,config.depth_u,
        {s(16),v(6),v(7),scalar_scratch.part(0),scalar_scratch.part(1),scalar_scratch.part(2),
         tail_divide.part(0),tail_divide.part(1)},lower_full_tile_count);

    const k0::BatchReadLanes lanes{{v(6),v(8)},{v(7),v(9)},
        {config.max_workgroup_size/config.depth_u,config.max_workgroup_size/config.macro_tile[1]}};
    const OutputBatchRegisters shadow{s(20,4),s(16,4),scalar_pair,address_scratch.part(0),
        address_scratch.part(1),s(8),s(9)};
    const std::array prepad_bytes{bindings.aliases.srd_shift_a*ordinary_element_bytes,
                                  bindings.aliases.srd_shift_b*ordinary_element_bytes};
    auto bases=k0::emit_batch_addresses(args,entry,read_scratch,{split.tile.y,split.tile.batch},config,
                                       {aliases,lanes,shadow,prepad_bytes});
    auto stagger=k0::emit_stagger_traversal(split.tile,bases,split.traversal,split.traversal.consumed_tail_steps,
                                           aliases,bindings.entry.stagger,scalar_pair);
    const OutputBatchAddresses descriptors{{},bases.descriptors[2],bases.descriptors[3]};
    auto workspace=k0::emit_workspace_address(split,args.fields,descriptors,{scalar_pair,address_scratch});
    return {std::move(split),std::move(bases),std::move(stagger),descriptors,std::move(workspace)};
}

}
