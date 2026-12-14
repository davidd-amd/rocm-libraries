// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-composition.hpp"
#include "k0-output-composition.hpp"
#include "kernel-front-composition.hpp"

namespace tensilelite::app {

inline codegen::ordinary_output emit_k0_body(k0_source& s, const k0_front& front, const k0_reference_layout_data& layout,
    const codegen::kernel_configuration& config=ordinary_gfx950,
    k0_source_profile profile=k0_source_profile::historical,
    codegen::reference_memory_cache d_store_cache=codegen::reference_memory_cache::none,
    k0_execution_policy execution={}) {
    using namespace codegen;
    const auto& e=front.entry;
    const auto& route=front.route;
    const auto geometry=resolve_k0_reduction_geometry(config);
    const auto scratch=geometry.scalar_scratch().first;
    const auto traversal=emit_k0_split_traversal(e, route, front.grid, front.tiles_x, front.tiles_y,
        resolve_k0_batch_registers(geometry), allocate_k0_reduction_accumulators(), config, profile, execution);
    const auto& [partition, addresses, reduction]=traversal;
    const auto& [coordinates, mapped, loop, stagger]=partition;
    const auto& r=reduction.spans;
    const auto batch=k0_batch_inputs(e, profile);
    const auto output=emit_k0_output_setup(e, route, traversal, batch, config, d_store_cache, execution.transcendental_wait);
    auto ordinary=emit_k0_ordinary_output(route, traversal, output, d_store_cache, execution.transcendental_wait);
    const auto workspace=emit_k0_workspace(traversal, route, batch, front.tiles_x, front.tiles_y,
        k0_reduction_index_inputs(e).free_sizes, ordinary.setup.lanes, config.tile,
        {codegen::make_scalar_register_operand(codegen::register_index{scratch}, codegen::register_count{2}),
         codegen::make_scalar_register_operand(codegen::register_index{scratch+2}, codegen::register_count{2})},
        d_store_cache);

    s.append("TL-05", "prepad", addresses.prepad);
    s.append("TL-14d", "alpha_zero_guard", layout.alpha_guard);
    s.append("TL-14d", "begin_tile", layout.begin_tile);
    s.append("TL-09", "split_coordinates", coordinates.instructions);
    s.append("TL-08a", "workgroup_mapping", mapped.instructions);
    s.append("TL-05", "a_tile_addresses", addresses.a_tile);
    s.append("TL-09", "split_a_offset", loop.start_offsets[0]);
    s.append("TL-05", "a_descriptor_and_b_tile", addresses.a_descriptor_b_tile);
    s.append("TL-09", "split_b_offset", loop.start_offsets[1]);
    s.append("TL-05", "b_descriptor_and_read_offsets", addresses.b_descriptor_offsets);
    s.append("TL-09", "read_increments", loop.read_increments);
    s.append("TL-09", "full_step_count", loop.full_count);
    s.append("TL-08b", "stagger_initialize", stagger.initialize);
    s.append("TL-07", "initial_global_prefetch", r[2]);
    s.append("TL-08b", "initial_advance", stagger.first_advance);
    s.append("TL-14d", "end_tile", layout.end_tile);
    s.append("TL-07", "shadow_init", r[3]);
    s.append("TL-05", "cd_descriptors", addresses.cd);
    s.append("TL-10", "workspace_descriptor", workspace.slice.instructions);
    s.append("TL-07", "reduction_prefetch_and_open_loop", r[4]);
    s.append("TL-08b", "scheduled_main_loop_advance", stagger.scheduled_advance[0]);
    s.append("TL-07", "reduction_main_loop", r[5]);
    s.append("TL-08b", "scheduled_no_load_advance", stagger.scheduled_advance[1]);
    s.append("TL-07", "reduction_no_load_and_optimized_guard", r[6]);
    s.write("TL-07a", "optimized_output", [&](std::ostream& out) {
        for (const auto* section:{&output.optimized.instructions, &output.optimized_staging.instructions,
                &output.optimized_stores})
            out << render_reference_assembly(*section);
    });
    s.append("TL-07", "reduction_no_load_and_tail_setup", r[7]);
    s.append("TL-09", "split_tail", loop.tail);
    s.append("TL-07", "tail_guard", r[8]);
    s.append("TL-08b", "stagger_tail_restore", stagger.tail_restore);
    s.append("TL-07", "reduction_tail", r[9]);
    s.append("TL-07a", "ordinary_output_setup", ordinary.setup.instructions);
    s.append("TL-10", "split_stores_and_join", workspace.stores);
    s.append("TL-07a", "ordinary_scale_bias_staging", ordinary.staging.instructions);
    return ordinary;
}

} // namespace tensilelite::app
