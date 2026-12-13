// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-front.hpp"
#include "k0-split-partition.hpp"
#include "../reduction-prefetch.hpp"
#include "../workspace.hpp"

namespace tensilelite::app {

struct k1_address_setup {
    codegen::split_partition partition;
    codegen::batch_addresses batch;
    codegen::workspace_slice workspace;
};

inline k1_address_setup emit_k1_address_setup(const k0_front& front) {
    using namespace codegen;
    constexpr auto& config=grouped_gfx950;
    const auto& [entry,route,raw,x_tiles,y_tiles]=front;
    const auto& f=route.fields;
    auto regs=resolve_k0_batch_registers();
    regs.vector_scratch=make_vector_register_operand(register_index{28});
    regs.store_scratch=make_scalar_register_operand(register_index{66},register_count{2});
    regs.store_coordinate=make_scalar_register_operand(register_index{68});
    regs.store_guard=make_scalar_register_operand(register_index{69});
    regs.vector_edge_scratch=make_vector_register_operand(register_index{17});
    regs.reads[0].lane_offset.range=make_vector_register_operand(register_index{0},register_count{2});
    regs.reads[1].lane_offset.range=make_vector_register_operand(register_index{2});
    regs.reads[0].vector_coordinates=batch_vector_read_coordinates{make_vector_register_operand(register_index{12},register_count{2}),make_vector_register_operand(register_index{15})};
    regs.reads[1].vector_coordinates=batch_vector_read_coordinates{make_vector_register_operand(register_index{14}),make_vector_register_operand(register_index{16})};
    regs.reads[0].scalar_offsets={};
    regs.reads[1].scalar_offsets={};

    auto coordinates=emit_split_coordinates(raw,{y_tiles,{entry.gsu,split_argument_encoding::version3,false},
        {"label_GSU","label_GSUWGMRR","label_GSUWGMRR_End","label_GSU_End"}},
        {raw.y,{"sgprGSUSumIdx",make_scalar_register_operand(register_index{6},register_count{2})},{regs.stores[0].element_shift,regs.stores[1].element_shift},make_scalar_register_operand(register_index{16}),make_vector_register_operand(register_index{12},register_count{2})});
    auto mapped=emit_workgroup_mapping(coordinates.raw_x,coordinates.normalized_y,coordinates.batch,
        {entry.wgm,x_tiles,y_tiles,"label_WGMPositive","label_WGM"},
        {coordinates.raw_x,coordinates.normalized_y.binding,make_scalar_register_operand(register_index{16}),make_scalar_register_operand(register_index{17}),make_scalar_register_operand(register_index{18}),make_scalar_register_operand(register_index{19}),make_scalar_register_operand(register_index{20}),make_vector_register_operand(register_index{12},register_count{4})});

    auto in=k0_batch_inputs(entry);
    in.macro_tile_x=config.tile[0];
    in.macro_tile_y.value=config.tile[1];
    const auto input_bytes=1u<<in.input_element_shift;
    for (unsigned i=0;i<2;++i) in.prepad_bytes[i]=input_bytes*config.global_read_width[i];
    in.pointer_array_without_offsets=true;
    in.tile_step={8,0}; // A advances by one resolved LSPA between vector reads.
    in.edge_margin={0,config.global_read_width[1]};
    in.mapped_x=mapped.x;
    in.mapped_y=mapped.y;
    in.batch_index=mapped.batch;
    auto batch=emit_batch_addresses(route,in,regs);

    const split_loop_inputs loop_inputs{{"sgprSizesSum",f.k},{in.tensors[1].leading_stride,f.stride_b.part(0)},
        {{"label_GSUC_A","label_GSUC_B"},{"label_GSUC_A_End","label_GSUC_B_End"},"label_GSU_1","label_GSUC_TL","label_GSUC_TL_End"},
        config.depth_u,input_bytes};
    const split_loop_registers loop_registers{{k0_loop_counter,k0_original_loop_counter},regs.split_offset,
        {{{"sgprGlobalReadIncsA",make_scalar_register_operand(register_index{64})},{"sgprGlobalReadIncsB",make_scalar_register_operand(register_index{65})}}},make_vector_register_operand(register_index{28},register_count{2}),make_vector_register_operand(register_index{6},register_count{2}),make_vector_register_operand(register_index{14},register_count{2}),make_scalar_register_operand(register_index{66},register_count{3})};
    auto loop=emit_split_loop(coordinates,loop_inputs,loop_registers);
    const stagger_inputs stagger_inputs{entry.stagger,x_tiles,loop.increments,batch.reads,in.buffer_limit,
        {"label_beginStaggerUIter","label_endStaggerUIter",
         {"label_StaggerUMapping","label_StaggerUMapping_1","label_StaggerUMapping_2","label_StaggerUMapping_3"},
         "label_staggerInputEnd",{"label_Negative_2","label_Negative_4"},{"label_MultiplyDone_3","label_MultiplyDone_5"}},2};
    const stagger_registers stagger_registers{{"sgprStaggerUIter",make_scalar_register_operand(register_index{47})},
        {{{"sgprWrapUA",make_scalar_register_operand(register_index{60},register_count{2})},{"sgprWrapUB",make_scalar_register_operand(register_index{62},register_count{2})}}},make_scalar_register_operand(register_index{16},register_count{4}),make_scalar_register_operand(register_index{66},register_count{2})};
    auto partition=compose_split_partition(std::move(coordinates),std::move(mapped),std::move(loop),
        stagger_inputs,stagger_registers);
    const auto free=k0_reduction_index_inputs(entry).free_sizes;
    const auto& c=in.tensors[2];
    const workspace_layout layout{batch.stores[0].descriptor,batch.stores[1].descriptor,free,
        {c.leading_stride,f.stride_c.part(0)},{c.batch_stride,f.stride_c.part(1)},4,
        "label_GSU_2",{batch.stores[0].element_shift.name,c.address}};
    auto slice=emit_workspace_address(workspace_partition(partition),layout,{make_scalar_register_operand(register_index{66},register_count{2}),make_scalar_register_operand(register_index{68},register_count{2})});
    return {std::move(partition),std::move(batch),std::move(slice)};
}

inline void append_k1_address_prefix(k0_source& out,const k1_address_setup& setup,const k0_reference_layout_data& layout) {
    const auto& [p,batch,workspace]=setup;
    out.append("TL-05","prepad",batch.prepad);
    out.append("TL-14d","alpha_zero_guard",layout.alpha_guard);
    out.append("TL-14d","begin_tile",layout.begin_tile);
    out.append("TL-09","split_coordinates",p.coordinates.instructions);
    out.append("TL-08a","workgroup_mapping",p.mapped.instructions);
    out.append("TL-05","a_tile_addresses",batch.a_tile);
    out.append("TL-09","split_a_offset",p.loop.start_offsets[0]);
    out.append("TL-05","a_descriptor_and_b_tile",batch.a_descriptor_b_tile);
    out.append("TL-09","split_b_offset",p.loop.start_offsets[1]);
    out.append("TL-05","b_descriptor_and_read_offsets",batch.b_descriptor_offsets);
    out.append("TL-09","read_increments",p.loop.read_increments);
    out.append("TL-09","full_step_count",p.loop.full_count);
    out.append("TL-08b","stagger_initialize",p.stagger.initialize);
    using namespace codegen;
    constexpr std::array staging{register_name{"vgprG2LA",make_vector_register_operand(register_index{18},register_count{4})},register_name{"vgprG2LB",make_vector_register_operand(register_index{22},register_count{4})}};
    const auto prefetch=emit_initial_reduction_prefetch(batch.reads,staging,p.loop.count.remaining,
        "label_ShadowInitStart",k1_entry_inputs.store_priority.has_value());
    out.append("TL-07","initial_global_prefetch",prefetch.first_load);
    out.append("TL-08b","initial_advance",p.stagger.first_advance);
    out.append("TL-14d","end_tile",layout.end_tile);
    out.append("TL-07","shadow_init",prefetch.shadow_entry);
    out.append("TL-05","cd_descriptors",batch.cd);
    out.append("TL-10","workspace_descriptor",workspace.instructions);
}

} // namespace tensilelite::app
