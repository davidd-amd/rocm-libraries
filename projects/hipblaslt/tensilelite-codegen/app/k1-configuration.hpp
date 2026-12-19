// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"
#include "gemm-launch-fields.hpp"
#include "ordinary-lds-layout.hpp"

namespace tensilelite::app {

inline constexpr auto k1_launch_argument_layout=
    codegen::make_packed_launch_argument_layout(gemm_launch_fields);
inline constexpr kernel::configuration k1_configuration{
    {16,16},32,{16,4,1},{16,16,16},64,k1_launch_argument_layout};
inline constexpr std::array k1_lds_padding_intervals{128u,128u};
inline constexpr auto k1_prefetch=kernel::global_read_prefetch::two_blocks_ahead;
static_assert(codegen::make_ordinary_lds_layout(k1_configuration,k1_lds_padding_intervals)
                  .allocated_bytes==6528);

inline constexpr kernel::request k1_request{
    kernel::target::gfx950,0,k1_configuration,kernel::configuration_id::k1};

constexpr kernel::configuration k1_mfma16_configuration(std::array<unsigned, 2> tile) {
    auto config = k1_configuration;
    config.macro_tile = tile;
    const auto waves = (tile[0] / config.mfma[0]) * (tile[1] / config.mfma[1]);
    config.max_workgroup_size *= waves;
    config.workgroup = {tile[0], config.max_workgroup_size / tile[0], 1};
    return config;
}

inline constexpr kernel::request k1_32x32_mfma16_request{
    kernel::target::gfx950, 17, k1_mfma16_configuration({32, 32}), kernel::configuration_id::k1};
inline constexpr kernel::request k1_16x32_mfma16_request{
    kernel::target::gfx950, 18, k1_mfma16_configuration({16, 32}), kernel::configuration_id::k1};
inline constexpr kernel::request k1_32x16_mfma16_request{
    kernel::target::gfx950, 19, k1_mfma16_configuration({32, 16}), kernel::configuration_id::k1};

inline constexpr auto k1_hhs_launch_argument_layout = [] {
    auto fields = gemm_launch_fields;
    fields[static_cast<std::size_t>(matrix_launch_field::d)].type = codegen::Value::F16Pointer;
    fields[static_cast<std::size_t>(matrix_launch_field::c)].type = codegen::Value::F16Pointer;
    return codegen::make_packed_launch_argument_layout(fields);
}();
static_assert(same_gemm_packet_shape(k1_launch_argument_layout, k1_hhs_launch_argument_layout));

inline constexpr auto k1_gfx90a_hhs_configuration = [] {
    auto config = k1_mfma16_configuration({32, 32});
    config.operands.b = kernel::contiguous_axis::reduction;
    config.cd = kernel::cd_format::f16;
    config.launch_layout = k1_hhs_launch_argument_layout;
    return config;
}();
inline constexpr kernel::request k1_gfx90a_hhs_request{
    kernel::target::gfx90a, 20, k1_gfx90a_hhs_configuration, kernel::configuration_id::k1};

constexpr bool supports_k1_gfx90a_depth64(unsigned solution_index) {
    return solution_index == k1_32x32_mfma16_request.solution_index ||
           solution_index == k1_gfx90a_hhs_request.solution_index;
}

inline constexpr auto k1_32x16_wmma32_configuration = [] {
    auto config = k1_configuration;
    config.macro_tile = {32, 16};
    config.wave_fragments = {2, 1};
    config.prefetch_global_read = kernel::global_read_prefetch::next_block;
    return config;
}();
inline constexpr kernel::request k1_32x16_wmma32_request{
    kernel::target::gfx1250, 14, k1_32x16_wmma32_configuration, kernel::configuration_id::k1};

inline constexpr auto k1_16x32_wmma32_configuration = [] {
    auto config = k1_32x16_wmma32_configuration;
    config.macro_tile = {16, 32};
    config.wave_fragments = {1, 2};
    return config;
}();
inline constexpr auto k1_32x32_wmma32_configuration = [] {
    auto config = k1_32x16_wmma32_configuration;
    config.macro_tile = {32, 32};
    config.wave_fragments = {2, 2};
    return config;
}();
inline constexpr kernel::request k1_16x32_wmma32_request{
    kernel::target::gfx1250, 15, k1_16x32_wmma32_configuration, kernel::configuration_id::k1};
inline constexpr kernel::request k1_32x32_wmma32_request{
    kernel::target::gfx1250, 16, k1_32x32_wmma32_configuration, kernel::configuration_id::k1};

static_assert(k1_launch_argument_layout.slots.size()==29);
static_assert(k1_launch_argument_layout.payload_bytes==140);
static_assert(k1_launch_argument_layout.segment_bytes==144);

}
