// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-execution-policy.hpp"
#include "k0-output-setup.hpp"
#include "k0-workspace.hpp"

namespace tensilelite::app {

inline k0_reduction emit_k0_reduction(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_arguments& route, const codegen::batch_addresses& batch,
    codegen::accumulator_range accumulators, codegen::register_name count=k0_loop_counter,
    codegen::register_name original_count=k0_original_loop_counter,
    const codegen::kernel_configuration& config=ordinary_gfx950, k0_execution_policy execution={}) {
    using namespace codegen;
    constexpr reduction_prefetch_labels prefetch_labels{"label_ShadowInitStart", "label_PrefetchGlobalLastIterEnd",
        "label_NoBranch_0", "label_skipPGR2_1", "label_skipPGR2_2", "label_openLoopL", "label_toPGR1",
        "label_LoopEndL", "label_LoopBeginL"};
    constexpr reduction_main_loop_labels main_labels{prefetch_labels.loop_begin, prefetch_labels.loop_end,
        prefetch_labels.one_step, "label_GSU_3", "label_OptNLL_End", "label_toPGR1end_OptNLL"};
    auto b=bind_k0_reduction(entry, route, batch.reads, accumulators, count, original_count, config);
    b.loop.fp16_mfma_spelling = execution.fp16_mfma_spelling;
    b.tail_layout.fp16_mfma_spelling = execution.fp16_mfma_spelling;
    b.tail_layout.load_notes = execution.load_notes;
    auto ordinary=emit_reduction_indices(b.indices, b.index_registers, false);
    auto grouped=emit_reduction_indices(b.indices, b.index_registers, true);
    auto prefetch=emit_reduction_prefetch(b.prefetch, prefetch_labels, b.prefetch_layout, accumulators);
    auto loop=emit_reduction_main_loop(b.loop, main_labels, accumulators);
    auto no_load=emit_reduction_no_load(b.tail, b.tail_layout);
    auto tail_guard=emit_reduction_tail_guard(b.tail);
    auto tail=emit_reduction_tail(b.tail, b.tail_layout);
    return {{{std::move(ordinary.instructions), std::move(grouped.instructions), std::move(prefetch.first_load),
        std::move(prefetch.shadow_entry), std::move(prefetch.staging), std::move(loop.main), std::move(loop.ordinary_no_load),
        std::move(no_load), std::move(tail_guard), std::move(tail)}},
        k0_reduction_aliases(b), accumulators, ordinary.tile_count_x, ordinary.tile_count_y};
}

inline k0_split_traversal emit_k0_split_traversal(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_arguments& route, const codegen::raw_grid& raw,
    codegen::register_name tiles_x, codegen::register_name tiles_y,
    const codegen::batch_address_registers& batch_registers, codegen::accumulator_range accumulators,
    const codegen::kernel_configuration& config=ordinary_gfx950,
    k0_source_profile profile=k0_source_profile::historical, k0_execution_policy execution={}) {
    using namespace codegen;
    const auto bindings=bind_k0_split_traversal(entry, route, raw, tiles_x, tiles_y, batch_registers, config, profile);
    auto coordinates=emit_split_coordinates(raw, bindings.coordinates, bindings.coordinate_registers);
    auto mapped=emit_workgroup_mapping(coordinates.raw_x, coordinates.normalized_y, coordinates.batch,
        bindings.mapping, bindings.map_registers);
    auto batch=emit_batch_addresses(route, bindings.batch, batch_registers);
    auto loop=emit_split_loop(coordinates, bindings.loop, bindings.loop_registers);
    auto partition=compose_split_partition(std::move(coordinates), std::move(mapped), std::move(loop),
        bindings.stagger, bindings.stagger_registers);
    auto reduction=emit_k0_reduction(entry, route, batch, accumulators,
        partition.loop.count.remaining, partition.loop.count.original, config, execution);
    return {std::move(partition), std::move(batch), std::move(reduction)};
}

inline k0_output_setup emit_k0_output_setup(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_arguments& route, const k0_split_traversal& traversal,
    const codegen::batch_address_inputs& batch,
    const codegen::kernel_configuration& config=ordinary_gfx950,
    codegen::reference_memory_cache d_store_cache=codegen::reference_memory_cache::none,
    codegen::activation_transcendental_wait transcendental_wait=codegen::activation_transcendental_wait::required) {
    using namespace codegen;
    auto bindings=bind_k0_output_setup(entry, route, traversal, batch, config);
    bindings.stores.d_store_cache=d_store_cache;
    bindings.stores.transcendental_wait=transcendental_wait;
    const auto accumulators=traversal.reduction.accumulators;
    auto ordinary=emit_output_setup(accumulators, bindings.ordinary, bindings.setup_registers, output_setup_entry::ordinary);
    auto optimized=emit_output_setup(accumulators, bindings.optimized, bindings.setup_registers, output_setup_entry::optimized);
    auto ordinary_staging=emit_output_staging(ordinary, bindings.ordinary_staging, bindings.staging_registers,
        output_staging_entry::after_workspace_join);
    auto optimized_staging=emit_output_staging(optimized, bindings.optimized_staging, bindings.staging_registers,
        output_staging_entry::optimized);
    auto optimized_stores=emit_optimized_output_stores(optimized, optimized_staging.lds, bindings.stores, bindings.store_registers);
    return {std::move(ordinary), std::move(optimized), std::move(ordinary_staging),
        std::move(optimized_staging), std::move(optimized_stores), config.tile};
}

struct k0_workspace {
    codegen::workspace_slice slice;
    codegen::kernel_assembly stores;
};

inline k0_workspace emit_k0_workspace(const k0_split_traversal& traversal, const codegen::routed_arguments& route,
    const codegen::batch_address_inputs& batch, codegen::register_name tiles_x, codegen::register_name tiles_y,
    codegen::register_name free_sizes, codegen::output_lanes lanes, std::array<unsigned, 2> tile=ordinary_gfx950.tile,
    codegen::workspace_address_registers scratch={
        codegen::make_scalar_register_operand(codegen::register_index{72}, codegen::register_count{2}),
        codegen::make_scalar_register_operand(codegen::register_index{74}, codegen::register_count{2})},
    codegen::reference_memory_cache d_store_cache=codegen::reference_memory_cache::none) {
    auto bindings=bind_k0_workspace(traversal, route, batch, tiles_x, tiles_y, free_sizes, lanes, tile);
    bindings.stores.d_store_cache=d_store_cache;
    auto slice=codegen::emit_workspace_address(bindings.partition, bindings.layout, scratch);
    auto stores=codegen::emit_workspace_store(slice, traversal.reduction.accumulators, bindings.stores, bindings.registers);
    return {std::move(slice), std::move(stores)};
}

} // namespace tensilelite::app
