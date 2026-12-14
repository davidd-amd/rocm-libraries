// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"
#include "gsu-partition.hpp"
#include "launch-mapping.hpp"
#include "stagger-traversal.hpp"

namespace tensilelite::kernel::launch {

struct split_traversal_bindings {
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

struct split_traversal {
    codegen::split_partition partition;
    codegen::batch_addresses batch;
};

[[nodiscard]] split_traversal emit_split_traversal(
    const codegen::raw_grid& raw, const codegen::routed_arguments& route,
    const split_traversal_bindings& bindings,
    const codegen::batch_address_registers& batch_registers);

} // namespace tensilelite::kernel::launch
