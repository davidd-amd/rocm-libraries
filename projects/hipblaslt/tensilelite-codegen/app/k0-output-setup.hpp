// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-external-arguments.hpp"
#include "k0-split-partition.hpp"
#include "../optimized-output.hpp"

namespace tensilelite::app {

struct k0_output_setup {
    codegen::output_setup ordinary,optimized;
    codegen::output_staging ordinary_staging,optimized_staging;
    codegen::kernel_assembly optimized_stores;
    std::array<unsigned,2> tile;
};

inline k0_output_setup emit_k0_output_setup(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_arguments& route,const k0_split_traversal& traversal,
    const codegen::batch_address_inputs& batch,
    const codegen::kernel_configuration& config=ordinary_gfx950) {
    using namespace codegen;
    const auto& [p,addresses,reduction]=traversal;
    const register_name stride_c{batch.tensors[2].leading_stride,route.fields.stride_c.part(0)};
    const register_name stride_d{batch.tensors[3].leading_stride,route.fields.stride_d.part(0)};
    const auto& read=addresses.reads;
    output_setup_inputs inputs{{entry.serial,p.mapped.x,p.mapped.y,stride_c,stride_d,config.tile},
        entry.argument_base,entry.arg_type,entry.gsu,{addresses.stores[0].descriptor,addresses.stores[1].descriptor},
        output_setup_loads(k0_launch_argument_layout,k0_external_record),
        {"label_Summation_End_7","label_LoadExternalEpilogueStruct_1","label_LoadExternalEpilogueStructEnd_1","label_GSU_4"},
        {entry.wgm.name,k0_loop_counter.name,k0_original_loop_counter.name,batch.tensors[0].address,
         batch.tensors[1].address,"sgprStridesA","sgprStridesB",p.stagger.wrap_target.name,
         read[0].descriptor.name,read[1].descriptor.name,read[0].shadow_limit.name,read[1].shadow_limit.name,
         "sgprWrapUA","sgprWrapUB",p.loop.increments[0].name,p.loop.increments[1].name,
         read[0].scalar_offsets.name,read[1].scalar_offsets.name},p.coordinates.argument.encoding,batch.argument_type_bits};
    constexpr output_setup_registers registers{{{v(0),v(1),v(2),v(3)},v(4),v(5),s(8)},
        {{"sgprAddressScaleAlphaVec",s(48,2)},{"sgprAddressBias",s(50,2)},{"sgprBiasType",s(52)},{"sgprBiasStride",s(53)},
         {"sgpractivationAlpha",s(54)},{"sgpractivationBeta",s(55)},{"sgprActivationType",s(56)},
         {"sgprSrdScaleAlphaVec",s(28,4)},{"sgprSrdBias",s(32,4)}}};
    auto ordinary=emit_output_setup(reduction.accumulators,inputs,registers,output_setup_entry::ordinary);
    inputs.labels={"label_Summation_End_OptNLL","label_LoadExternalEpilogueStruct",
        "label_LoadExternalEpilogueStructEnd","unused_split_join"};
    auto optimized=emit_output_setup(reduction.accumulators,inputs,registers,output_setup_entry::optimized);

    output_staging_inputs stage{entry.serial,p.mapped.x,p.mapped.y,p.mapped.batch,
        {batch.extent_aliases[0],route.fields.m},batch.srd_control,
        {"label_Load_Biasf32_0_1","label_Load_Biasf16_0_1","label_Load_Bias_End_1"},config.tile,
        {0,static_cast<unsigned>(config.workgroup.threads())*4,config.epilogue_lds_base},
        config.workgroup.threads()>config.wavefront};
    constexpr output_staging_registers staging{v(4),v(5),v(6),v(7),v(8),s(8)};
    auto ordinary_staging=emit_output_staging(ordinary,stage,staging,output_staging_entry::after_workspace_join);
    stage.labels={"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"};
    auto optimized_staging=emit_output_staging(optimized,stage,staging,output_staging_entry::optimized);
    const optimized_output_inputs opt{p.mapped.x,stride_d,
        {{"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB","label_GW_B0_FD0_VW1_OptNLL_MB_Then"},
         "","label_GW_End"}};
    constexpr optimized_output_registers store{{"vgprValuC",v(0,26)},v(10,2),v(7),v(9),v(12),v(13),v(4),s(12)};
    auto optimized_stores=emit_optimized_output_stores(optimized,optimized_staging.lds,opt,store);
    return {std::move(ordinary),std::move(optimized),std::move(ordinary_staging),
        std::move(optimized_staging),std::move(optimized_stores),config.tile};
}

} // namespace tensilelite::app
