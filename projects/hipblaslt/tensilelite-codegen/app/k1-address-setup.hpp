// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-bindings.hpp"
#include "k1-front.hpp"

namespace tensilelite::app {

struct k1_address_setup {
    codegen::split_partition partition;
    codegen::batch_addresses batch;
    codegen::workspace_slice workspace;
};

inline k1_address_setup emit_k1_address_setup(const k0_front& front) {
    using namespace codegen;
    const auto& [entry, route, raw, x_tiles, y_tiles]=front;
    const auto registers=bind_k1_batch_registers();
    const auto bindings=bind_k1_split_traversal(entry, route.fields, raw, x_tiles, y_tiles, registers);
    auto coordinates=emit_split_coordinates(raw, bindings.coordinates, bindings.coordinate_registers);
    auto mapped=emit_workgroup_mapping(coordinates.raw_x, coordinates.normalized_y, coordinates.batch,
        bindings.mapping, bindings.map_registers);
    auto batch=emit_batch_addresses(route, bindings.batch, registers);
    auto loop=emit_split_loop(coordinates, bindings.loop, bindings.loop_registers);
    auto partition=compose_split_partition(std::move(coordinates), std::move(mapped), std::move(loop),
        bindings.stagger, bindings.stagger_registers);
    const auto layout=bind_k1_workspace(entry, route.fields, bindings.batch.tensors[2], batch.stores);
    auto slice=emit_workspace_address(workspace_partition(partition), layout,
        {make_scalar_register_operand(register_index{66}, register_count{2}),
         make_scalar_register_operand(register_index{68}, register_count{2})});
    return {std::move(partition), std::move(batch), std::move(slice)};
}

inline void append_k1_address_prefix(k0_source& out, const k1_address_setup& setup, const k0_reference_layout_data& layout) {
    const auto& [p, batch, workspace]=setup;
    out.append("TL-05", "prepad", batch.prepad);
    out.append("TL-14d", "alpha_zero_guard", layout.alpha_guard);
    out.append("TL-14d", "begin_tile", layout.begin_tile);
    out.append("TL-09", "split_coordinates", p.coordinates.instructions);
    out.append("TL-08a", "workgroup_mapping", p.mapped.instructions);
    out.append("TL-05", "a_tile_addresses", batch.a_tile);
    out.append("TL-09", "split_a_offset", p.loop.start_offsets[0]);
    out.append("TL-05", "a_descriptor_and_b_tile", batch.a_descriptor_b_tile);
    out.append("TL-09", "split_b_offset", p.loop.start_offsets[1]);
    out.append("TL-05", "b_descriptor_and_read_offsets", batch.b_descriptor_offsets);
    out.append("TL-09", "read_increments", p.loop.read_increments);
    out.append("TL-09", "full_step_count", p.loop.full_count);
    out.append("TL-08b", "stagger_initialize", p.stagger.initialize);
    const auto prefetch=codegen::emit_initial_reduction_prefetch(batch.reads, k1_schedule_detail::staging,
        p.loop.count.remaining, k1_schedule_detail::prefetch_labels.shadow_init, k1_entry_inputs.store_priority.has_value());
    out.append("TL-07", "initial_global_prefetch", prefetch.first_load);
    out.append("TL-08b", "initial_advance", p.stagger.first_advance);
    out.append("TL-14d", "end_tile", layout.end_tile);
    out.append("TL-07", "shadow_init", prefetch.shadow_entry);
    out.append("TL-05", "cd_descriptors", batch.cd);
    out.append("TL-10", "workspace_descriptor", workspace.instructions);
}

} // namespace tensilelite::app
