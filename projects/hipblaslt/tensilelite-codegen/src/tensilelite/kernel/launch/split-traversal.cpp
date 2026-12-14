// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "split-traversal.hpp"

#include <utility>

namespace tensilelite::kernel::launch {

split_traversal emit_split_traversal(
    const codegen::raw_grid& raw, const codegen::routed_arguments& route,
    const split_traversal_bindings& bindings,
    const codegen::batch_address_registers& batch_registers) {
    auto coordinates = codegen::emit_split_coordinates(raw, bindings.coordinates, bindings.coordinate_registers);
    auto mapped = codegen::emit_workgroup_mapping(
        coordinates.raw_x, coordinates.normalized_y, coordinates.batch, bindings.mapping, bindings.map_registers);
    auto batch = codegen::emit_batch_addresses(route, bindings.batch, batch_registers);
    auto loop = codegen::emit_split_loop(coordinates, bindings.loop, bindings.loop_registers);
    return {
        codegen::compose_split_partition(std::move(coordinates), std::move(mapped), std::move(loop),
                                         bindings.stagger, bindings.stagger_registers),
        std::move(batch),
    };
}

} // namespace tensilelite::kernel::launch
