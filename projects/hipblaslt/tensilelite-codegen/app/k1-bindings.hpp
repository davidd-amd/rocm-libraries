// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../gsu-partition.hpp"
#include "../reduction-main-loop.hpp"
#include "../reduction-prefetch.hpp"
#include "../workspace.hpp"
#include "k0-batch-transport.hpp"
#include "k0-reduction.hpp"
#include "k1-front-bindings.hpp"
#include "k1-output-setup.hpp"

namespace tensilelite::app {

inline codegen::batch_address_registers bind_k1_batch_registers() {
    using namespace codegen;
    auto regs=resolve_k0_batch_registers();
    regs.vector_scratch=make_vector_register_operand(register_index{28});
    regs.store_scratch=make_scalar_register_operand(register_index{66}, register_count{2});
    regs.store_coordinate=make_scalar_register_operand(register_index{68});
    regs.store_guard=make_scalar_register_operand(register_index{69});
    regs.vector_edge_scratch=make_vector_register_operand(register_index{17});
    regs.reads[0].lane_offset.range=make_vector_register_operand(register_index{0}, register_count{2});
    regs.reads[1].lane_offset.range=make_vector_register_operand(register_index{2});
    regs.reads[0].vector_coordinates=batch_vector_read_coordinates{
        make_vector_register_operand(register_index{12}, register_count{2}), make_vector_register_operand(register_index{15})};
    regs.reads[1].vector_coordinates=batch_vector_read_coordinates{
        make_vector_register_operand(register_index{14}), make_vector_register_operand(register_index{16})};
    regs.reads[0].scalar_offsets={};
    regs.reads[1].scalar_offsets={};
    return regs;
}

struct k1_split_bindings {
    codegen::split_coordinate_inputs coordinates;
    codegen::split_coordinate_registers coordinate_registers;
    codegen::workgroup_map_inputs mapping;
    codegen::workgroup_map_registers map_registers;
    codegen::batch_address_inputs batch;
    codegen::split_loop_inputs loop;
    codegen::split_loop_registers loop_registers;
    codegen::stagger_inputs stagger;
    codegen::stagger_registers stagger_registers;
};

inline k1_split_bindings bind_k1_split_traversal(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_argument_fields& fields, const codegen::raw_grid& raw,
    codegen::register_name tiles_x, codegen::register_name tiles_y, const codegen::batch_address_registers& regs) {
    using namespace codegen;
    constexpr auto& config=grouped_gfx950;
    const split_coordinate_inputs coordinates{tiles_y, {entry.gsu, split_argument_encoding::version3, false},
        {"label_GSU", "label_GSUWGMRR", "label_GSUWGMRR_End", "label_GSU_End"}};
    const split_coordinate_registers coordinate_registers{raw.y,
        {"sgprGSUSumIdx", make_scalar_register_operand(register_index{6}, register_count{2})},
        {regs.stores[0].element_shift, regs.stores[1].element_shift}, make_scalar_register_operand(register_index{16}),
        make_vector_register_operand(register_index{12}, register_count{2})};
    const workgroup_map_inputs mapping{entry.wgm, tiles_x, tiles_y, "label_WGMPositive", "label_WGM"};
    const workgroup_map_registers map_registers{raw.x, coordinate_registers.normalized_y,
        make_scalar_register_operand(register_index{16}), make_scalar_register_operand(register_index{17}),
        make_scalar_register_operand(register_index{18}), make_scalar_register_operand(register_index{19}),
        make_scalar_register_operand(register_index{20}), make_vector_register_operand(register_index{12}, register_count{4})};

    auto batch=k0_batch_inputs(entry);
    batch.macro_tile_x=config.tile[0];
    batch.macro_tile_y.value=config.tile[1];
    const auto input_bytes=1u<<batch.input_element_shift;
    for (unsigned i=0;i<2;++i) batch.prepad_bytes[i]=input_bytes*config.global_read_width[i];
    batch.pointer_array_without_offsets=true;
    constexpr unsigned a_subtile_rows=8;
    batch.tile_step={a_subtile_rows, 0};
    batch.edge_margin={0, config.global_read_width[1]};
    batch.mapped_x=map_registers.mapped_x;
    batch.mapped_y=map_registers.mapped_y;
    batch.batch_index=raw.batch;

    const split_loop_inputs loop{{"sgprSizesSum", fields.k}, {batch.tensors[1].leading_stride, fields.stride_b.part(0)},
        {{"label_GSUC_A", "label_GSUC_B"}, {"label_GSUC_A_End", "label_GSUC_B_End"},
         "label_GSU_1", "label_GSUC_TL", "label_GSUC_TL_End"}, config.depth_u, input_bytes};
    const split_loop_registers loop_registers{
        .count={k0_loop_counter, k0_original_loop_counter}, .offset=regs.split_offset,
        .increments={{{"sgprGlobalReadIncsA", make_scalar_register_operand(register_index{64})},
                      {"sgprGlobalReadIncsB", make_scalar_register_operand(register_index{65})}}},
        .offset_division=make_vector_register_operand(register_index{28}, register_count{2}),
        .count_division=make_vector_register_operand(register_index{6}, register_count{2}),
        .tail_division=make_vector_register_operand(register_index{14}, register_count{2}),
        .tail_scratch=make_scalar_register_operand(register_index{66}, register_count{3})};
    const stagger_labels stagger_labels{"label_beginStaggerUIter", "label_endStaggerUIter",
        {"label_StaggerUMapping", "label_StaggerUMapping_1", "label_StaggerUMapping_2", "label_StaggerUMapping_3"},
        "label_staggerInputEnd", {"label_Negative_2", "label_Negative_4"}, {"label_MultiplyDone_3", "label_MultiplyDone_5"}};
    const stagger_inputs stagger{entry.stagger, tiles_x, loop_registers.increments, regs.reads,
        batch.buffer_limit, stagger_labels, 2};
    const stagger_registers stagger_registers{{"sgprStaggerUIter", make_scalar_register_operand(register_index{47})},
        {{{"sgprWrapUA", make_scalar_register_operand(register_index{60}, register_count{2})},
          {"sgprWrapUB", make_scalar_register_operand(register_index{62}, register_count{2})}}},
        make_scalar_register_operand(register_index{16}, register_count{4}),
        make_scalar_register_operand(register_index{66}, register_count{2})};
    return {coordinates, coordinate_registers, mapping, map_registers, batch, loop, loop_registers, stagger, stagger_registers};
}

inline codegen::workspace_layout bind_k1_workspace(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_argument_fields& fields, const codegen::batch_tensor_names& c,
    const std::array<codegen::batch_store_registers, 2>& stores) {
    const auto free=k0_reduction_index_inputs(entry).free_sizes;
    constexpr unsigned fp32_bytes=4;
    return {stores[0].descriptor, stores[1].descriptor, free,
        {c.leading_stride, fields.stride_c.part(0)}, {c.batch_stride, fields.stride_c.part(1)}, fp32_bytes,
        "label_GSU_2", {stores[0].element_shift.name, c.address}};
}

namespace k1_schedule_detail {
using namespace codegen;

inline constexpr std::array staging{
    register_name{"vgprG2LA", make_vector_register_operand(register_index{18}, register_count{4})},
    register_name{"vgprG2LB", make_vector_register_operand(register_index{22}, register_count{4})}};
inline constexpr accumulator_range accumulators{0, 4};
inline constexpr reduction_prefetch_labels prefetch_labels{"label_ShadowInitStart", "label_PrefetchGlobalLastIterEnd",
    "label_NoBranch_0", "label_skipPGR2_1", "label_skipPGR2_2", "label_openLoopL", "label_toPGR1",
    "label_LoopEndL", "label_LoopBeginL"};
inline constexpr reduction_main_loop_labels loop_labels{prefetch_labels.loop_begin, prefetch_labels.loop_end,
    prefetch_labels.one_step, "label_GSU_3", "label_OptNLL_End", "label_toPGR1end_OptNLL"};

} // namespace k1_schedule_detail

inline codegen::reduction_main_loop_registers bind_k1_reduction_loop(
    const codegen::routed_argument_fields& fields, codegen::register_name gsu,
    codegen::register_name tiles_x, codegen::register_name tiles_y, const codegen::mapped_tile& mapped,
    const std::array<codegen::batch_read_registers, 2>& reads, codegen::register_name remaining) {
    using namespace codegen;
    constexpr auto& config=grouped_gfx950;
    constexpr bool priority=k1_entry_inputs.store_priority.has_value();
    constexpr reduction_read_layout local_reads{{16, 256}, {32, 640}, 32, config.tile};
    constexpr std::array<unsigned, 2> write_pitch{544, 0};
    constexpr unsigned buffer_select=0x1000;
    constexpr std::array local_read{
        register_name{"vgprLocalReadAddrA", make_vector_register_operand(register_index{26})},
        register_name{"vgprLocalReadAddrB", make_vector_register_operand(register_index{5})}};
    constexpr std::array local_write{
        register_name{"vgprLocalWriteAddrA", make_vector_register_operand(register_index{3})},
        register_name{"vgprLocalWriteAddrB", make_vector_register_operand(register_index{4})}};
    constexpr std::array operand_pairs{
        reduction_operand_pairs{{"vgprValuA_X0_I0", make_vector_register_operand(register_index{6}, register_count{2})},
            {"vgprValuB_X0_I0", make_vector_register_operand(register_index{10}, register_count{2})},
            {"vgprValuB_X0_I0_D1", make_vector_register_operand(register_index{14}, register_count{2})}},
        reduction_operand_pairs{{"vgprValuA_X1_I0", make_vector_register_operand(register_index{8}, register_count{2})},
            {"vgprValuB_X1_I0", make_vector_register_operand(register_index{12}, register_count{2})},
            {"vgprValuB_X1_I0_D1", make_vector_register_operand(register_index{16}, register_count{2})}}};
    return {reads, local_write, local_read, k1_schedule_detail::staging, operand_pairs, remaining, gsu,
        {"sgprAlpha", fields.alpha}, {"sgprBeta", fields.beta}, {"sgprSizeI", fields.m}, {"sgprSizeJ", fields.n},
        {"sgprSizesSum", fields.k}, tiles_x, tiles_y, mapped.x, mapped.y, make_scalar_register_operand(register_index{8}),
        make_scalar_register_operand(register_index{66}, register_count{2}), config.mfma, config.operand_order,
        local_reads, write_pitch, config.tile, config.depth_u, static_cast<unsigned>(config.workgroup.threads()),
        buffer_select, priority};
}

inline codegen::reduction_prefetch_registers bind_k1_prefetch_registers(
    const codegen::reduction_main_loop_registers& loop) {
    using namespace codegen;
    const auto& pairs=loop.operands;
    return {loop.reads, loop.write_address, loop.read_address, loop.staging, {pairs[0].a, pairs[1].a},
        {pairs[0].b, pairs[1].b}, {pairs[0].b_high, pairs[1].b_high}, loop.loop_counter,
        make_scalar_register_operand(register_index{66}, register_count{2}),
        make_scalar_register_operand(register_index{68})};
}

inline codegen::reduction_prefetch_layout bind_k1_prefetch_layout(const codegen::reduction_main_loop_registers& loop) {
    const auto& reads=loop.local_reads;
    return {loop.local_write_pitch, reads.step_bytes, reads.b_lane_bytes, loop.buffer_select_bit,
        reads.step_elements, reads.tile, loop.workgroup_threads, loop.emit_priority};
}

inline codegen::output_setup bind_k1_output(codegen::register_name srd_c, codegen::register_name srd_d,
    codegen::register_name gsu, codegen::accumulator_range accumulators) {
    using namespace codegen;
    if (srd_c.name!="sgprSrdC" || srd_c.range.bank!=operand_bank::scalar || srd_c.range.first!=20 ||
        srd_c.range.width!=4 || srd_d.name!="sgprSrdD" || gsu.name!="sgprGSU")
        throw std::invalid_argument("K1 output descriptor bindings");
    return {{}, accumulators, k1_setup_detail::k1_lanes, {srd_c, srd_d}, k1_setup_detail::k1_epilogue};
}

} // namespace tensilelite::app
