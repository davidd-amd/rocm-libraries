// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "control-launch.hpp"
#include "k0-workspace-address.hpp"

namespace tensilelite::codegen::control {

inline constexpr BatchReadScratch read_scratch{s(16,2),s(18,2),s(20),v(12)};
inline constexpr auto scratch_first=terminal_scalar_scratch.first;
inline constexpr SplitCountScratch split_count_scratch{
    s(16),v(6),v(7),s(scratch_first),s(scratch_first+1),s(scratch_first+2),v(22),v(23)};
inline constexpr OutputBatchRegisters shadow_registers{
    s(20,4),s(16,4),s(scratch_first,2),s(scratch_first+2),s(scratch_first+3),s(8),s(9)};

struct PreMain {
    OutputBatchAddresses descriptors;
    WorkspaceSlice workspace;
};

inline PreMain write_pre_main(std::ostream& out,const KernelEntryBindings& entry,const RoutedArguments& ordinary,
    const k0::SplitPartition& split,std::span<const ReferenceAlias> aliases,const kernel::configuration& config) {
    constexpr k0::BatchReadLanes lanes{{v(6),v(8)},{v(7),v(9)},{2,4}};
    const auto reads=k0::emit_batch_read_regions(ordinary,read_scratch,config,aliases,lanes);
    auto descriptors=k0::emit_k0_output_batch(ordinary,entry,{split.tile.y,split.tile.batch},config,shadow_registers);
    const k0::BatchAddresses addresses{{},
        {reads.descriptors[0],reads.descriptors[1],descriptors.c,descriptors.d},
        reads.vector_offsets,reads.scalar_offsets,split.tile.batch};
    const auto stagger=k0::emit_stagger_traversal(split.tile,addresses,split.traversal,split.traversal.consumed_tail_steps);
    const std::array tensors{
        PrefetchTensor{{staging_registers[0],"vgprG2LA"},
            {reads.vector_offsets[0],"vgprGlobalReadOffsetA"},{reads.descriptors[0],"sgprSrdA"},
            {reads.scalar_offsets[0],"sgprScalarGlobalReadOffsetA"}},
        PrefetchTensor{{staging_registers[1],"vgprG2LB"},
            {reads.vector_offsets[1],"vgprGlobalReadOffsetB"},{reads.descriptors[1],"sgprSrdB"},
            {reads.scalar_offsets[1],"sgprScalarGlobalReadOffsetB"}}};
    auto workspace=k0::emit_workspace_address(split,ordinary.fields,descriptors,{s(scratch_first,2),s(scratch_first+2,2)});
    const auto render=[&](const ReferenceProgram& program) { render_reference_program(out,program,aliases); };
    out<<'\n';
    for(const auto* program:{&reads.start_a,&split.read_offsets[0],&reads.finish_a_start_b,&split.read_offsets[1],
                             &reads.finish_b_and_offsets,&split.increments,&split.counts.full_count,
                             &stagger.initialization})
        render(*program);
    constexpr std::string_view shadow="label_ShadowInitStart";
    render(emit_first_prefetch(tensors,split.traversal.full_steps,shadow));
    render(stagger.first_prefetch_advance);
    render_reference_banner(out,"End setupNewTile");
    render(emit_shadow_init(shadow,1));
    render(descriptors.instructions);
    render(workspace.instructions);
    return {std::move(descriptors),std::move(workspace)};
}

}
