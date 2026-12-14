// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-batch-transport.hpp"
#include "kernel-configurations.hpp"
#include "../probe.hpp"
#include "../reduction-indices.hpp"
#include "../reduction-prefetch.hpp"
#include "../reduction-tail.hpp"

namespace tensilelite::app {

struct k0_reduction {
    std::array<codegen::kernel_assembly, 10> spans;
    codegen::kernel_assembly aliases;
    codegen::accumulator_range accumulators;
    codegen::register_name tiles_x, tiles_y;
};

inline constexpr codegen::register_name k0_loop_counter{"sgprLoopCounterL", codegen::make_scalar_register_operand(codegen::register_index{12})};
inline constexpr codegen::register_name k0_original_loop_counter{"sgprOrigLoopCounter", codegen::make_scalar_register_operand(codegen::register_index{13})};

inline codegen::accumulator_range allocate_k0_reduction_accumulators() {
    using namespace codegen;
    const auto pins=reference_probe_register_pins(compute_probe_mode::compute);
    const auto found=std::find_if(pins.begin(), pins.end(), [](const auto& pin) {
        return pin.role==probe_register_role::accumulators;
    });
    if (found==pins.end()) throw std::invalid_argument("K0 reduction has no accumulator pin");
    constexpr auto pool=k0_entry_inputs.agpr_pool;
    if (found->first!=pool.first) throw std::invalid_argument("K0 accumulator pin disagrees with entry pool");
    const std::array roles{register_role{"accumulators", register_bank::agpr, pool.count, 4, {0, 1}, found->first}};
    return allocate_registers(roles, {102, 128, 128}).accumulator("accumulators");
}

struct k0_reduction_bindings {
    codegen::reduction_index_inputs indices;
    codegen::reduction_index_registers index_registers;
    codegen::reduction_prefetch_registers prefetch;
    codegen::reduction_prefetch_layout prefetch_layout;
    codegen::reduction_main_loop_registers loop;
    codegen::reduction_tail_bindings tail;
    codegen::reduction_tail_layout tail_layout;
};

inline k0_reduction_bindings bind_k0_reduction(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_arguments& route, const std::array<codegen::batch_read_registers, 2>& tensor_reads,
    codegen::accumulator_range accumulators, codegen::register_name count=k0_loop_counter,
    codegen::register_name original_count=k0_original_loop_counter,
    const codegen::kernel_configuration& config=ordinary_gfx950) {
    using namespace codegen;
    const auto geometry=resolve_k0_reduction_geometry(config);
    const auto index_inputs=configure_k0_indices(entry, config);
    const auto index_registers=k0_reduction_index_registers();
    const auto& read=index_registers.read;
    const auto& write=index_registers.write;
    const std::array staging{
        register_name{"vgprG2LA", geometry.staging(0)}, register_name{"vgprG2LB", geometry.staging(1)}};
    const auto scratch=geometry.scalar_scratch();
    const auto scratch_pair=make_scalar_register_operand(register_index{scratch.first}, register_count{2});
    constexpr std::array operands{
        reduction_operand_pairs{{"vgprValuA_X0_I0", make_vector_register_operand(register_index{6}, register_count{2})}, {"vgprValuB_X0_I0", make_vector_register_operand(register_index{10}, register_count{2})}, {"vgprValuB_X0_I0_D1", make_vector_register_operand(register_index{14}, register_count{2})}},
        reduction_operand_pairs{{"vgprValuA_X1_I0", make_vector_register_operand(register_index{8}, register_count{2})}, {"vgprValuB_X1_I0", make_vector_register_operand(register_index{12}, register_count{2})}, {"vgprValuB_X1_I0_D1", make_vector_register_operand(register_index{16}, register_count{2})}}};
    const reduction_prefetch_registers prefetch_regs{tensor_reads, write, read, staging,
        {operands[0].a, operands[1].a}, {operands[0].b, operands[1].b}, {operands[0].b_high, operands[1].b_high},
        count, scratch_pair, scratch.part(2)};
    const auto& fields=route.fields;
    const reduction_main_loop_registers loop_regs{tensor_reads, write, read, staging, operands, count, entry.gsu,
        {"sgprAlpha", fields.alpha}, {"sgprBeta", fields.beta}, {"sgprSizeI", fields.m}, {"sgprSizeJ", fields.n},
        {"sgprSizesSum", fields.k}, index_registers.tile_count[0], index_registers.tile_count[1],
        {"sgprWorkGroup0", entry.workgroups.range.part(0)}, {"sgprWorkGroup1", entry.workgroups.range.part(1)},
        make_scalar_register_operand(register_index{8}), scratch_pair, config.mfma, config.operand_order, geometry.local_reads,
        geometry.write_pitch, config.tile, config.depth_u, geometry.workgroup_threads, geometry.buffer_select_bit};
    const reduction_tail_bindings tail_regs{tensor_reads, read, write, count, original_count, {"sgprSizeL", fields.k},
        entry.serial, make_vector_register_operand(register_index{6}, register_count{4}), make_vector_register_operand(register_index{10}, register_count{4}), make_vector_register_operand(register_index{14}, register_count{4}), make_scalar_register_operand(register_index{8}), scratch_pair, scratch.part(2),
        make_vector_register_operand(register_index{18}), make_vector_register_operand(register_index{19}), make_vector_register_operand(register_index{20}, register_count{2}), accumulators};
    const auto& reads=geometry.local_reads;
    const reduction_prefetch_layout prefetch_layout{geometry.write_pitch, reads.step_bytes, reads.b_lane_bytes,
        geometry.buffer_select_bit, reads.step_elements, reads.tile, geometry.workgroup_threads};
    return {index_inputs, index_registers, prefetch_regs, prefetch_layout, loop_regs, tail_regs,
        {reads, geometry.write_pitch, geometry.buffer_select_bit}};
}

inline codegen::kernel_assembly k0_reduction_aliases(const k0_reduction_bindings& b) {
    using namespace codegen;
    const auto& loop=b.loop;
    const auto& tail=b.tail;
    kernel_assembly aliases;
    const auto bind=[&](const register_name& item) {
        aliases.sections.emplace_back(reference_alias{item.name, item.range});
    };
    for (const auto& role:{tail.serial, b.indices.free_sizes, loop.loop_counter, tail.original_loop_counter,
            loop.gsu, loop.alpha, loop.beta, loop.m, loop.n, loop.k,
            loop.tile_count_x, loop.tile_count_y, loop.mapped_x, loop.mapped_y, tail.size_l})
        bind(role);
    for (unsigned input=0;input<2;++input) {
        const auto& incoming=loop.reads[input];
        const auto& operands=loop.operands[input];
        for (const auto& role:{incoming.descriptor, incoming.lane_offset, incoming.scalar_offsets,
                loop.read_address[input], loop.write_address[input], loop.staging[input], operands.a, operands.b, operands.b_high})
            bind(role);
        const auto tile=b.indices.macro_tile[input];
        aliases.sections.emplace_back(reference_alias{tile.name, reference_integer{tile.value}});
    }
    return aliases;
}

} // namespace tensilelite::app
