// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../workspace-address.hpp"
#include "gfx950-gemm-output-batch.hpp"
#include "k1-reduction.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr OutputBatchRegisters pre_main_output_registers{
    s(20,4),s(16,4),s(66,2),s(68),s(69),s(8),s(9)};

inline ReferenceProgram emit_initial_prefetch_advance() {
    return emit_stagger_advance(stagger_inputs,{s(16,2),s(18)},StaggerAdvanceSite::InitialPrefetch);
}

inline OutputBatchAddresses emit_pre_main_output(const RoutedArguments& args,const KernelEntryBindings& entry) {
    const OutputBatchInputs inputs{entry.argument_type,entry.split_config,entry.workgroups.part(1),
        entry.workgroups.part(2),app::k1_configuration.macro_tile[1],0xfffff000,0x20000,
        std::nullopt,true};
    return emit_batch_output_addresses(args,inputs,pre_main_output_registers,gfx950_gemm_output_batch_names);
}

inline WorkspaceSlice emit_pre_main_workspace(const OutputBatchAddresses& descriptors,
                                               const RoutedFields& fields,const KernelEntryBindings& entry) {
    const auto& names=gfx950_gemm_output_batch_names;
    constexpr std::string_view sizes="sgprSizesFree";
    const WorkspaceAddressInputs inputs{{entry.split_config,names.split_config},{s(6),"sgprGSUSumIdx"},
        {{{fields.m,output_reference_register(sizes,0,true)},
          {fields.n,output_reference_register(sizes,1)},
          {fields.batch_count,output_reference_register(sizes,2)}}},
        {{{fields.stride_c0,names.c.tile_stride},{fields.stride_c1,names.c.batch_stride}}},
        2,k0_gsu_encoding,names.d.srd,"label_GSU_2",{names.c.log2_bytes,names.c.base}};
    return emit_workspace_address(descriptors,inputs,{s(66,2),s(68,2)});
}

inline WorkspaceSlice write_pre_main(std::ostream& out,const RoutedArguments& args,
                                     const KernelEntryBindings& entry,std::span<const ReferenceAlias> aliases) {
    render_reference_program(out,emit_initial_prefetch_advance(),aliases);
    render_reference_banner(out,"End setupNewTile");
    render_reference_program(out,emit_shadow_init("label_ShadowInitStart",1),aliases);
    const auto descriptors=emit_pre_main_output(args,entry);
    render_reference_program(out,descriptors.instructions,aliases);
    auto workspace=emit_pre_main_workspace(descriptors,args.fields,entry);
    render_reference_program(out,workspace.instructions,aliases);
    return workspace;
}

}
