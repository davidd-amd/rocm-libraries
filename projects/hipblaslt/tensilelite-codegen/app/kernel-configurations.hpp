// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../descriptor.hpp"
#include "../kernel-configuration.hpp"
#include "../reduction-indices.hpp"
#include "k0-external-arguments.hpp"

#include <span>

namespace tensilelite::app {

inline constexpr codegen::kernel_configuration ordinary_gfx950{
    {32, 32}, {2, 2}, {1, 1}, {32, 8, 1}, {}, 64, 32, 1, 12672, 0, {76, 27, 32, 4},
    codegen::matrix_layout_order::ba, codegen::launch_abi::ordinary_offsets, true, false};
inline constexpr codegen::kernel_configuration grouped_gfx950{
    {16, 16}, {1, 1}, {4, 8}, {16, 4, 1}, {}, 64, 32, 4, 6528, 1280, {70, 44, 48, 4},
    codegen::matrix_layout_order::ab, codegen::launch_abi::grouped_external, false, true};
static_assert(codegen::validate_configuration(ordinary_gfx950).empty());
static_assert(codegen::validate_configuration(grouped_gfx950).empty());

inline constexpr auto grouped_gfx950_launch=[] {
    // K1 keeps the same launch fields and offsets up to activationType.
    std::array<codegen::launch_argument, 29> fields{};
    std::copy_n(k0_launch_fields.begin(), fields.size(), fields.begin());
    return codegen::make_packed_launch_argument_layout(fields);
}();
static_assert(grouped_gfx950_launch.payload_bytes==140 && grouped_gfx950_launch.segment_bytes==144);

inline constexpr auto grouped_gfx950_external=[] {
    auto layout=k0_external_record;
    layout.record_bytes=196;
    codegen::validate_external_record_layout(layout);
    return layout;
}();

inline constexpr const codegen::external_record_layout& external_layout(codegen::launch_abi abi) {
    switch (abi) {
    case codegen::launch_abi::ordinary_offsets: return k0_external_record;
    case codegen::launch_abi::grouped_external: return grouped_gfx950_external;
    }
    throw std::invalid_argument("unsupported argument layout");
}

inline constexpr codegen::kernel_descriptor configure_descriptor(
    codegen::kernel_descriptor descriptor, const codegen::kernel_configuration& config) {
    descriptor.registers=config.registers;
    descriptor.group_segment_bytes=config.lds_bytes;
    descriptor.wavefront=config.wavefront;
    descriptor.max_workgroup_size=static_cast<unsigned>(config.workgroup.threads());
    return descriptor;
}

inline codegen::reduction_index_inputs configure_indices(codegen::reduction_index_inputs inputs,
    const codegen::kernel_configuration& config) {
    inputs.wave_size=config.wavefront;
    inputs.mfma_n=config.mfma.n;
    for (unsigned i=0;i<2;++i) inputs.macro_tile[i].value=config.tile[i];
    inputs.waves_per_axis=config.wave_group;
    inputs.waves_per_lsu=static_cast<unsigned>(config.workgroup.threads()/config.wavefront);
    return inputs;
}

} // namespace tensilelite::app
