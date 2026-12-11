// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../gsu-partition.hpp"
#include "k0-reduction.hpp"
#include "k0-source.hpp"

namespace tensilelite::app {

struct K0SplitTraversal {
    codegen::SplitPartition partition;
    codegen::BatchAddresses addresses;
    K0Reduction reduction;
};

inline K0SplitTraversal emit_k0_split_traversal(const codegen::KernelEntryBindings& entry,
    const codegen::RoutedArguments& route,const codegen::RawGrid& raw,
    codegen::RegisterName tiles_x,codegen::RegisterName tiles_y,
    const codegen::BatchAddressRegisters& batch_registers,codegen::AccumulatorRange accumulators,
    const codegen::KernelConfiguration& config=ordinary_gfx950,
    K0SourceProfile profile=K0SourceProfile::historical) {
    using namespace codegen;
    const bool product=profile==K0SourceProfile::product;
    const auto geometry=resolve_k0_reduction_geometry(config);
    const auto scratch=geometry.scalar_scratch().first;
    const auto division=product ? UniformDivision::full_width_u32 : UniformDivision::historical_f32;
    const SplitCoordinateInputs coordinate_inputs{tiles_y,{entry.gsu,SplitEncoding::Version3,false,division},
        {"label_GSU","label_GSUWGMRR","label_GSUWGMRR_End","label_GSU_End"}};
    const SplitCoordinateRegisters coordinate_registers{raw.y,{"sgprGSUSumIdx",s(6,2)},
        {batch_registers.stores[0].element_shift,batch_registers.stores[1].element_shift},s(16),v(12,2)};
    auto coordinates=emit_split_coordinates(raw,coordinate_inputs,coordinate_registers);
    auto mapped=emit_workgroup_mapping(coordinates.raw_x,coordinates.normalized_y,coordinates.batch,
        {entry.wgm,tiles_x,tiles_y,"label_WGMPositive","label_WGM"},
        {coordinates.raw_x,coordinates.normalized_y.binding,s(16),s(17),s(18),s(19),s(20),v(12,4)});

    auto batch_inputs=k0_batch_inputs(entry,profile);
    batch_inputs.macro_tile_x=config.tile[0];
    batch_inputs.macro_tile_y.value=config.tile[1];
    batch_inputs.scalar_offset_steps=geometry.scalar_steps;
    batch_inputs.mapped_x=mapped.x;
    batch_inputs.mapped_y=mapped.y;
    batch_inputs.batch_index=mapped.batch;
    auto batch=emit_batch_addresses(route,batch_inputs,batch_registers);
    const SplitLoopInputs loop_inputs{{"sgprSizesSum",route.fields.k},
        {batch_inputs.tensors[1].leading_stride,route.fields.stride_b.part(0)},
        {{"label_GSUC_A","label_GSUC_B"},{"label_GSUC_A_End","label_GSUC_B_End"},
            "label_GSU_1","label_GSUC_TL","label_GSUC_TL_End"},config.depth_u,1u<<batch_inputs.input_element_shift};
    const SplitLoopRegisters loop_registers{{k0_loop_counter,k0_original_loop_counter},batch_registers.split_offset,
        {{{"sgprGlobalReadIncsA",s(64)},{"sgprGlobalReadIncsB",s(65)}}},
        v(12,2),v(6,2),v(6+geometry.loads[0]+geometry.loads[1],2),s(scratch,3)};
    auto loop=emit_split_loop(coordinates,loop_inputs,loop_registers);

    const StaggerLabels stagger_labels{"label_beginStaggerUIter","label_endStaggerUIter",
        {"label_StaggerUMapping","label_StaggerUMapping_1","label_StaggerUMapping_2","label_StaggerUMapping_3"},
        "label_staggerInputEnd",{"label_Negative_2","label_Negative_4"},
        {"label_MultiplyDone_3","label_MultiplyDone_5"}};
    const StaggerInputs stagger_inputs{entry.stagger,tiles_x,loop.increments,batch.reads,
        batch_inputs.buffer_limit,stagger_labels,2,product ? StaggerDecode::preserve_packed : StaggerDecode::historical_in_place};
    const StaggerRegisters stagger_registers{{"sgprStaggerUIter",s(47)},
        {{{"sgprWrapUA",s(60,2)},{"sgprWrapUB",s(62,2)}}},s(16,4),s(scratch,2)};
    auto partition=compose_split_partition(std::move(coordinates),std::move(mapped),std::move(loop),
        stagger_inputs,stagger_registers);
    auto reduction=emit_k0_reduction(entry,route,batch,accumulators,
        partition.loop.count.remaining,partition.loop.count.original,config);
    return {std::move(partition),std::move(batch),std::move(reduction)};
}

} // namespace tensilelite::app
