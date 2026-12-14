// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-front.hpp"
#include "k0-grouped-wave-search.hpp"

namespace tensilelite::app {

inline k0_front emit_reference_front(std::ostream& out, const k0_reference_layout_data& layout,
    std::vector<k0_region>* regions, const codegen::kernel_configuration& config,
    const codegen::kernel_descriptor& descriptor, const auto& launch, const codegen::kernel_entry& entry,
    codegen::reduction_index_inputs index_inputs, const codegen::reduction_index_registers& index_registers,
    codegen::argument_form ordinary_form, k0_source_profile profile=k0_source_profile::historical,
    std::optional<codegen::register_operand> wave_scratch=std::nullopt) {
    using namespace codegen;
    using k0_front_detail::check_alias;
    const auto& e=entry.bindings;
    const auto b=bind_k0_front_grid(e, index_inputs, index_registers, profile);
    const auto ordinary_indices=emit_reduction_indices(b.indices, index_registers, false);
    const auto grouped_indices=emit_reduction_indices(b.indices, index_registers, true);
    const auto xcc=emit_xcc_remap(b.xcc, b.xcc_registers);
    const auto masked_split_count=make_scalar_register_operand(register_index{17});
    const auto ordinary=emit_grid_decode(b.grid, masked_split_count, b.registers,
        ordinary_grid_exit{k0_grouped_labels.route_join});
    const auto grouped=emit_grid_decode(b.grid, masked_split_count, b.registers,
        grouped_grid_exit{index_inputs.free_sizes, "label_EarlyStop_if_wg_exceed", "label_NoEarlyStop_wgExceed"});

    auto route=k0_ordinary_routed_arguments(e, ordinary_form);
    const auto allocated=resolve_k0_grouped_registers(e);
    const auto& record=external_layout(config.arguments);
    const grouped_strides strides{k0_packed_record.record_bytes(), record.record_bytes};
    const auto scalar_policy = profile == k0_source_profile::product
        ? grouped_scalar_selection_policy{argument_type_bit_layout::internal_flags, k0_wave_grouped_labels.has_tile}
        : grouped_scalar_selection_policy{};
    const auto selected=wave_scratch
        ? emit_k0_product_grouped_selection(e, strides, allocated.selection, *wave_scratch, config.tile,
            (wave_scratch->width-grouped_wave_search::temporary_words)/grouped_wave_search::dimension_words)
        : emit_grouped_selection(e, strides, allocated.selection, k0_grouped_labels, config.tile, scalar_policy);
    const auto packed=emit_grouped_arguments(selected, k0_packed_record, allocated.packed);
    const auto external=emit_external_arguments(selected, selected.table_base, record,
        k0_external_registers(allocated.packed.fields));
    k0_front_detail::check_route_join(layout.entry_aliases, route.fields, packed.fields, external.fields);
    for (auto binding:{ordinary.x, ordinary.y, ordinary.batch, e.argument_base, e.wgm, e.stagger, e.gsu, e.arg_type, e.serial,
            ordinary_indices.tile_count_x, ordinary_indices.tile_count_y, grouped_indices.tile_count_x, grouped_indices.tile_count_y})
        check_alias(layout.entry_aliases, binding);

    k0_source source(out, regions);
    source.append("TL-14d", "heading", layout.heading);
    source.write("TL-04b", "launch_descriptor", [&](std::ostream& stream) {
        emit_launch_descriptor(stream, descriptor, launch);
    });
    source.append("TL-14d", "configuration", layout.config);
    source.write("TL-04b", "kernel_metadata", [&](std::ostream& stream) {
        emit_launch_metadata(stream, descriptor, launch);
    });
    source.append("TL-14d", "entry_aliases", layout.entry_aliases);
    source.write("TL-03a", "entry_prologues", [&](std::ostream& stream) {
        for (const auto* section:{&entry.legacy, &entry.preload, &entry.common})
            stream << render_reference_assembly(*section);
    });
    source.append("TL-08a", "xcc_remap", xcc);
    source.append("TL-03a", "ordinary_dispatch", entry.dispatch);
    source.append("TL-07", "ordinary_lds_indices", ordinary_indices.instructions);
    source.append("TL-08a", "ordinary_grid_decode", ordinary.instructions);
    source.write("TL-03", "grouped_selection_and_packed_loads", [&](std::ostream& stream) {
        stream << render_reference_assembly(selected.instructions) << render_reference_assembly(packed.instructions);
    });
    source.append("TL-04a", "external_loads", external.instructions);
    source.append("TL-07", "grouped_lds_indices", grouped_indices.instructions);
    source.append("TL-03a", "grouped_early_stop", entry.grouped_early_stop);
    source.append("TL-08a", "grouped_grid_decode", grouped.instructions);
    source.append("TL-03", "argument_route_join", emit_grouped_route_join(selected.labels));
    source.append("TL-14d", "route_join_aliases", layout.join_aliases);
    return {e, std::move(route), {{}, ordinary.x, ordinary.y, ordinary.batch}, ordinary_indices.tile_count_x, ordinary_indices.tile_count_y};
}

inline k0_front emit_k0_front(std::ostream& out, const k0_reference_layout_data& layout, std::vector<k0_region>* regions=nullptr,
    const codegen::kernel_configuration& config=ordinary_gfx950,
    std::string_view symbol=k0_reference_symbol, k0_source_profile profile=k0_source_profile::historical,
    std::optional<codegen::register_operand> wave_scratch=std::nullopt,
    codegen::amdgpu_target target=codegen::gfx950_target) {
    const auto bindings=bind_k0_front_entry(config, symbol, target);
    const auto entry=codegen::emit_kernel_entry(bindings.inputs, bindings.registers);
    return emit_reference_front(out, layout, regions, config, bindings.descriptor,
        k0_launch_argument_layout, entry, configure_k0_indices(entry.bindings, config),
        k0_reduction_index_registers(), codegen::argument_form::pointer_array, profile, wave_scratch);
}

} // namespace tensilelite::app
