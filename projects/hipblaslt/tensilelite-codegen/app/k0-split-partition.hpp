// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../gsu-partition.hpp"
#include "k0-reduction.hpp"
#include "k0-source.hpp"

namespace tensilelite::app {

struct k0_split_traversal {
    codegen::split_partition partition;
    codegen::batch_addresses addresses;
    k0_reduction reduction;
};

inline k0_split_traversal emit_k0_split_traversal(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_arguments& route,const codegen::raw_grid& raw,
    codegen::register_name tiles_x,codegen::register_name tiles_y,
    const codegen::batch_address_registers& batch_registers,codegen::accumulator_range accumulators,
    const codegen::kernel_configuration& config=ordinary_gfx950,
    k0_source_profile profile=k0_source_profile::historical) {
    using namespace codegen;
    const bool product=profile==k0_source_profile::product;
    const auto geometry=resolve_k0_reduction_geometry(config);
    const auto scratch=geometry.scalar_scratch().first;
    const auto division=product ? uniform_division::full_width_u32 : uniform_division::historical_f32;
    const split_coordinate_inputs coordinate_inputs{tiles_y,{entry.gsu,split_argument_encoding::version3,false,division},
        {"label_GSU","label_GSUWGMRR","label_GSUWGMRR_End","label_GSU_End"}};
    const split_coordinate_registers coordinate_registers{raw.y,{"sgprGSUSumIdx",make_scalar_register_operand(register_index{6},register_count{2})},
        {batch_registers.stores[0].element_shift,batch_registers.stores[1].element_shift},make_scalar_register_operand(register_index{16}),make_vector_register_operand(register_index{12},register_count{2})};
    auto coordinates=emit_split_coordinates(raw,coordinate_inputs,coordinate_registers);
    auto mapped=emit_workgroup_mapping(coordinates.raw_x,coordinates.normalized_y,coordinates.batch,
        {entry.wgm,tiles_x,tiles_y,"label_WGMPositive","label_WGM"},
        {coordinates.raw_x,coordinates.normalized_y.binding,make_scalar_register_operand(register_index{16}),make_scalar_register_operand(register_index{17}),make_scalar_register_operand(register_index{18}),make_scalar_register_operand(register_index{19}),make_scalar_register_operand(register_index{20}),make_vector_register_operand(register_index{12},register_count{4})});

    auto batch_inputs=k0_batch_inputs(entry,profile);
    batch_inputs.macro_tile_x=config.tile[0];
    batch_inputs.macro_tile_y.value=config.tile[1];
    batch_inputs.scalar_offset_steps=geometry.scalar_steps;
    batch_inputs.mapped_x=mapped.x;
    batch_inputs.mapped_y=mapped.y;
    batch_inputs.batch_index=mapped.batch;
    auto batch=emit_batch_addresses(route,batch_inputs,batch_registers);
    const split_loop_inputs loop_inputs{{"sgprSizesSum",route.fields.k},
        {batch_inputs.tensors[1].leading_stride,route.fields.stride_b.part(0)},
        {{"label_GSUC_A","label_GSUC_B"},{"label_GSUC_A_End","label_GSUC_B_End"},
            "label_GSU_1","label_GSUC_TL","label_GSUC_TL_End"},config.depth_u,1u<<batch_inputs.input_element_shift};
    const split_loop_registers loop_registers{{k0_loop_counter,k0_original_loop_counter},batch_registers.split_offset,
        {{{"sgprGlobalReadIncsA",make_scalar_register_operand(register_index{64})},{"sgprGlobalReadIncsB",make_scalar_register_operand(register_index{65})}}},
        make_vector_register_operand(register_index{12},register_count{2}),make_vector_register_operand(register_index{6},register_count{2}),make_vector_register_operand(register_index{6+geometry.loads[0]+geometry.loads[1]},register_count{2}),make_scalar_register_operand(register_index{scratch},register_count{3})};
    auto loop=emit_split_loop(coordinates,loop_inputs,loop_registers);

    const stagger_labels stagger_labels{"label_beginStaggerUIter","label_endStaggerUIter",
        {"label_StaggerUMapping","label_StaggerUMapping_1","label_StaggerUMapping_2","label_StaggerUMapping_3"},
        "label_staggerInputEnd",{"label_Negative_2","label_Negative_4"},
        {"label_MultiplyDone_3","label_MultiplyDone_5"}};
    const stagger_inputs stagger_inputs{entry.stagger,tiles_x,loop.increments,batch.reads,
        batch_inputs.buffer_limit,stagger_labels,2,product ? stagger_decode::preserve_packed : stagger_decode::historical_in_place};
    const stagger_registers stagger_registers{{"sgprStaggerUIter",make_scalar_register_operand(register_index{47})},
        {{{"sgprWrapUA",make_scalar_register_operand(register_index{60},register_count{2})},{"sgprWrapUB",make_scalar_register_operand(register_index{62},register_count{2})}}},make_scalar_register_operand(register_index{16},register_count{4}),make_scalar_register_operand(register_index{scratch},register_count{2})};
    auto partition=compose_split_partition(std::move(coordinates),std::move(mapped),std::move(loop),
        stagger_inputs,stagger_registers);
    auto reduction=emit_k0_reduction(entry,route,batch,accumulators,
        partition.loop.count.remaining,partition.loop.count.original,config);
    return {std::move(partition),std::move(batch),std::move(reduction)};
}

} // namespace tensilelite::app
