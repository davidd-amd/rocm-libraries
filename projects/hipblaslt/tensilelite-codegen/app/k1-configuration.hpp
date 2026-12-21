// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"
#include "k1-grouped.hpp"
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

constexpr kernel::configuration k1_matrix_configuration(std::array<unsigned, 2> tile,
                                                        std::array<unsigned, 3> matrix,
                                                        kernel::fragment_grid fragments = {}) {
    auto config = k1_configuration;
    config.macro_tile = tile;
    config.mfma = matrix;
    config.wave_fragments = fragments;
    const auto waves = (tile[0] / (matrix[0] * fragments.rows)) *
                       (tile[1] / (matrix[1] * fragments.columns));
    config.max_workgroup_size *= waves;
    const auto workgroup_x = tile[0] / fragments.rows;
    config.workgroup = {workgroup_x, config.max_workgroup_size / workgroup_x, 1};
    return config;
}

constexpr kernel::configuration k1_mfma16_configuration(std::array<unsigned, 2> tile,
                                                           kernel::fragment_grid fragments = {}) {
    return k1_matrix_configuration(tile, k1_configuration.mfma, fragments);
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

constexpr bool is_k1_gfx942_rectangular_tile(std::array<unsigned, 2> tile) {
    return tile == std::array{64u, 16u} || tile == std::array{16u, 64u};
}

constexpr codegen::layout_view k1_full_launch_layout(kernel::cd_format cd) {
    return cd == kernel::cd_format::f16 ? k1_hhs_launch_argument_layout : k1_launch_argument_layout;
}

inline constexpr auto k1_gfx90a_hhs_configuration = [] {
    auto config = k1_mfma16_configuration({32, 32});
    config.operands.b = kernel::contiguous_axis::reduction;
    config.cd = kernel::cd_format::f16;
    config.launch_layout = k1_hhs_launch_argument_layout;
    return config;
}();
inline constexpr kernel::request k1_gfx90a_hhs_request{
    kernel::target::gfx90a, 20, k1_gfx90a_hhs_configuration, kernel::configuration_id::k1};

constexpr auto k1_compact_launch_layout(codegen::Value cd) {
    auto fields = gemm_base_launch_fields;
    fields[static_cast<std::size_t>(matrix_launch_field::d)].type = cd;
    fields[static_cast<std::size_t>(matrix_launch_field::c)].type = cd;
    return codegen::make_packed_launch_argument_layout(fields);
}
inline constexpr auto k1_hss_compact_layout = k1_compact_launch_layout(codegen::Value::F32Pointer);
inline constexpr auto k1_hhs_compact_layout = k1_compact_launch_layout(codegen::Value::F16Pointer);
static_assert(k1_hss_compact_layout.segment_bytes == 104);
static_assert(same_gemm_packet_shape(k1_hss_compact_layout, k1_hhs_compact_layout));
static_assert(k1_hss_compact_layout.slots.size() == 22);

constexpr auto k1_gfx90a_compact_configuration(kernel::cd_format cd, codegen::layout_view layout) {
    auto config = k1_gfx90a_hhs_configuration;
    config.cd = cd;
    config.launch_layout = layout;
    config.epilogue = kernel::epilogue_fields::alpha_beta;
    return config;
}
inline constexpr auto k1_gfx90a_hss_compact_configuration =
    k1_gfx90a_compact_configuration(kernel::cd_format::f32, k1_hss_compact_layout);
inline constexpr auto k1_gfx90a_hhs_compact_configuration =
    k1_gfx90a_compact_configuration(kernel::cd_format::f16, k1_hhs_compact_layout);
inline constexpr kernel::request k1_gfx90a_hss_compact_request{
    kernel::target::gfx90a, 21, k1_gfx90a_hss_compact_configuration, kernel::configuration_id::k1};
inline constexpr kernel::request k1_gfx90a_hhs_compact_request{
    kernel::target::gfx90a, 22, k1_gfx90a_hhs_compact_configuration, kernel::configuration_id::k1};

struct named_k1_request {
    std::string_view name;
    kernel::request request;
};

inline constexpr auto k1_gfx942_register128_rotate_configuration = [] {
    auto config = k1_configuration;
    config.prefetch_global_read = k1_prefetch;
    config.operand_copy = kernel::lds_operand_copy::register_128;
    config.alternate_operand_registers = true;
    return config;
}();
inline constexpr named_k1_request k1_gfx942_register128_rotate_request{"k1-register128-pgr2-rotate",
    {kernel::target::gfx942, 64, k1_gfx942_register128_rotate_configuration, kernel::configuration_id::k1}};

constexpr named_k1_request make_k1_grouped_request(std::string_view name, unsigned index,
    kernel::target processor, kernel::configuration config, kernel::cd_format cd, bool compact) {
    config.cd = cd;
    if (compact) {
        config.epilogue = kernel::epilogue_fields::alpha_beta;
        config.launch_layout = cd == kernel::cd_format::f16 ? k1_hhs_compact_layout : k1_hss_compact_layout;
    } else {
        config.launch_layout = k1_full_launch_layout(cd);
    }
    return {name, {processor, index, config, kernel::configuration_id::k1}};
}

constexpr named_k1_request make_k1_gfx90a_grouped_request(std::string_view name, unsigned index,
    kernel::configuration config, kernel::cd_format cd, bool compact) {
    return make_k1_grouped_request(name, index, kernel::target::gfx90a, config, cd, compact);
}

constexpr named_k1_request k1_gfx90a_16x64_profile(std::string_view name, unsigned index,
    unsigned depth, kernel::cd_format cd, bool compact,
    kernel::operand_layout operands = {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}) {
    auto config = k1_mfma16_configuration({16, 64});
    config.depth_u = depth;
    config.operands = operands;
    return make_k1_gfx90a_grouped_request(name, index, config, cd, compact);
}

inline constexpr auto k1_64x64_mfma32_configuration = k1_matrix_configuration({64, 64}, {32, 32, 8});
inline constexpr auto k1_gfx90a_depth128_configuration = [] {
    auto config = k1_configuration;
    config.depth_u = 128;
    config.operands.b = kernel::contiguous_axis::reduction;
    return config;
}();

constexpr kernel::configuration k1_gfx90a_fragmented_configuration(std::array<unsigned, 2> tile,
    kernel::fragment_grid fragments, unsigned depth) {
    auto config = k1_matrix_configuration(tile, {16, 16, 16}, fragments);
    config.depth_u = depth;
    config.operands.b = kernel::contiguous_axis::reduction;
    return config;
}

inline constexpr auto k1_gfx90a_128x32_configuration = [] {
    auto config = k1_matrix_configuration({128, 32}, {32, 32, 8});
    config.depth_u = 64;
    config.operands = {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
    return config;
}();

constexpr kernel::configuration k1_gfx90a_single_bank_configuration(std::array<unsigned, 2> tile,
    kernel::fragment_grid fragments) {
    auto config = k1_gfx90a_fragmented_configuration(tile, fragments, 64);
    config.lds_staging = kernel::lds_staging_geometry{config.depth_u, 1};
    return config;
}

constexpr kernel::configuration k1_gfx90a_single_bank_write64_configuration(std::array<unsigned, 2> tile,
    kernel::fragment_grid fragments) {
    auto config = k1_gfx90a_single_bank_configuration(tile, fragments);
    config.operand_copy = kernel::lds_operand_copy::scalar_store_64;
    return config;
}

constexpr kernel::configuration k1_gfx90a_wide_a_write64_configuration(std::array<unsigned, 2> tile,
    kernel::fragment_grid fragments) {
    auto config = k1_gfx90a_single_bank_write64_configuration(tile, fragments);
    config.operand_copy = kernel::lds_operand_copy::wide_a_store_64;
    return config;
}

constexpr kernel::configuration k1_gfx90a_wide_ab_configuration(std::array<unsigned, 2> tile,
    kernel::fragment_grid fragments) {
    auto config = k1_gfx90a_single_bank_write64_configuration(tile, fragments);
    config.operand_copy = kernel::lds_operand_copy::wide_ab_k_major_b;
    return config;
}

constexpr kernel::configuration k1_paired_lds_configuration(kernel::configuration config) {
    config.lds_staging = kernel::lds_staging_geometry{config.depth_u, 1};
    config.operand_copy = kernel::lds_operand_copy::wide_ab_paired_lds;
    config.lds_a_padding_bytes = 16;
    return config;
}

constexpr kernel::configuration k1_gfx90a_paired_lds_configuration(std::array<unsigned, 2> tile,
    kernel::fragment_grid fragments) {
    return k1_paired_lds_configuration(k1_gfx90a_fragmented_configuration(tile, fragments, 64));
}

constexpr kernel::configuration k1_gfx90a_paired_bounded_lds_configuration(std::array<unsigned, 2> tile,
    kernel::fragment_grid fragments, kernel::output_element_loop output_loop = kernel::output_element_loop::counted,
    bool fragment_phis = false, bool alternate_queue_registers = false) {
    auto config = k1_gfx90a_paired_lds_configuration(tile, fragments);
    config.bounded_global_a = true;
    config.bounded_global_b = true;
    config.output_loop = output_loop;
    config.fragment_accumulator_phis = fragment_phis;
    config.alternate_operand_registers = alternate_queue_registers;
    return config;
}

inline constexpr std::array k1_gfx90a_grouped_requests{
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-compact-k-k", 76, 32, kernel::cd_format::f16, true),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-compact-k-k-depth64", 77, 64, kernel::cd_format::f16, true),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-compact-k-k", 78, 32, kernel::cd_format::f32, true),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-compact-k-k-depth64", 79, 64, kernel::cd_format::f32, true),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-k-k", 80, 32, kernel::cd_format::f16, false),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-k-k-depth64", 81, 64, kernel::cd_format::f16, false),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-k-k", 82, 32, kernel::cd_format::f32, false),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-k-k-depth64", 83, 64, kernel::cd_format::f32, false),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-compact-a-m-b-k", 84, 32, kernel::cd_format::f16, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-compact-a-m-b-k-depth64", 85, 64, kernel::cd_format::f16, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-compact-a-m-b-k", 86, 32, kernel::cd_format::f32, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-compact-a-m-b-k-depth64", 87, 64, kernel::cd_format::f32, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-a-m-b-k", 88, 32, kernel::cd_format::f16, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-a-m-b-k-depth64", 89, 64, kernel::cd_format::f16, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-a-m-b-k", 90, 32, kernel::cd_format::f32, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-a-m-b-k-depth64", 91, 64, kernel::cd_format::f32, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-compact-a-m-b-n", 92, 32, kernel::cd_format::f16, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-compact-a-m-b-n-depth64", 93, 64, kernel::cd_format::f16, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-compact-a-m-b-n", 94, 32, kernel::cd_format::f32, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-compact-a-m-b-n-depth64", 95, 64, kernel::cd_format::f32, true,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-a-m-b-n", 96, 32, kernel::cd_format::f16, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-hhs-a-m-b-n-depth64", 97, 64, kernel::cd_format::f16, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-a-m-b-n", 98, 32, kernel::cd_format::f32, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    k1_gfx90a_16x64_profile("k1-16x64-mfma16-a-m-b-n-depth64", 99, 64, kernel::cd_format::f32, false,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    make_k1_gfx90a_grouped_request("k1-16x16-mfma16-k-k-depth128-hhs", 100, k1_gfx90a_depth128_configuration,
        kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-16x16-mfma16-k-k-depth128", 101, k1_gfx90a_depth128_configuration,
        kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-64x64-mfma-32x32x8-hhs-compact", 102, k1_64x64_mfma32_configuration,
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-64x64-mfma-32x32x8-compact", 103, k1_64x64_mfma32_configuration,
        kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-64x64-mfma-32x32x8-hhs", 104, k1_64x64_mfma32_configuration,
        kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-64x64-mfma-32x32x8", 105, k1_64x64_mfma32_configuration,
        kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-16x16-mfma16-k-k-depth128-hhs-compact", 106, k1_gfx90a_depth128_configuration,
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x16-mfma16-k-k-depth128-compact", 107, k1_gfx90a_depth128_configuration,
        kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact", 108,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 32), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-compact", 109,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 32), kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs", 110,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 32), kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k", 111,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 32), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64", 112,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 64), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-compact-depth64", 113,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 64), kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-depth64", 114,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 64), kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-depth64", 115,
        k1_gfx90a_fragmented_configuration({128, 16}, {2, 1}, 64), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact", 116,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 32), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-compact", 117,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 32), kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs", 118,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 32), kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k", 119,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 32), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64", 120,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 64), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-compact-depth64", 121,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 64), kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-depth64", 122,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 64), kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-depth64", 123,
        k1_gfx90a_fragmented_configuration({16, 128}, {1, 2}, 64), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-128x32-mfma-32x32x8-a-m-b-k-hhs-compact", 124, k1_gfx90a_128x32_configuration,
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x32-mfma-32x32x8-a-m-b-k-hhs", 125, k1_gfx90a_128x32_configuration,
        kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-128x32-mfma-32x32x8-a-m-b-k-compact", 126, k1_gfx90a_128x32_configuration,
        kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-128x32-mfma-32x32x8-a-m-b-k", 127, k1_gfx90a_128x32_configuration,
        kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1", 128,
        k1_gfx90a_single_bank_configuration({128, 16}, {2, 1}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-compact-depth64-lds1", 129,
        k1_gfx90a_single_bank_configuration({128, 16}, {2, 1}), kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-depth64-lds1", 130,
        k1_gfx90a_single_bank_configuration({128, 16}, {2, 1}), kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-depth64-lds1", 131,
        k1_gfx90a_single_bank_configuration({128, 16}, {2, 1}), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1", 132,
        k1_gfx90a_single_bank_configuration({16, 128}, {1, 2}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-compact-depth64-lds1", 133,
        k1_gfx90a_single_bank_configuration({16, 128}, {1, 2}), kernel::cd_format::f32, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-depth64-lds1", 134,
        k1_gfx90a_single_bank_configuration({16, 128}, {1, 2}), kernel::cd_format::f16, false),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-depth64-lds1", 135,
        k1_gfx90a_single_bank_configuration({16, 128}, {1, 2}), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-write64", 136,
        k1_gfx90a_single_bank_write64_configuration({128, 16}, {2, 1}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-write64", 137,
        k1_gfx90a_single_bank_write64_configuration({16, 128}, {1, 2}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-write64-wide-a", 138,
        k1_gfx90a_wide_a_write64_configuration({128, 16}, {2, 1}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-write64-wide-a", 139,
        k1_gfx90a_wide_a_write64_configuration({16, 128}, {1, 2}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-wide-ab-k-major-b", 142,
        k1_gfx90a_wide_ab_configuration({128, 16}, {2, 1}),
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-wide-ab-k-major-b", 143,
        k1_gfx90a_wide_ab_configuration({16, 128}, {1, 2}),
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128", 194,
        k1_gfx90a_paired_lds_configuration({128, 16}, {2, 1}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128", 195,
        k1_gfx90a_paired_lds_configuration({16, 128}, {1, 2}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-depth64-lds1-paired-read128", 196,
        k1_gfx90a_paired_lds_configuration({128, 16}, {2, 1}), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-depth64-lds1-paired-read128", 197,
        k1_gfx90a_paired_lds_configuration({16, 128}, {1, 2}), kernel::cd_format::f32, false),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32", 198,
        k1_gfx90a_paired_bounded_lds_configuration({128, 16}, {2, 1}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32", 199,
        k1_gfx90a_paired_bounded_lds_configuration({16, 128}, {1, 2}), kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32-unroll", 200,
        k1_gfx90a_paired_bounded_lds_configuration({128, 16}, {2, 1}, kernel::output_element_loop::full_unroll),
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32-unroll", 201,
        k1_gfx90a_paired_bounded_lds_configuration({16, 128}, {1, 2}, kernel::output_element_loop::full_unroll),
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32-unroll-phi", 202,
        k1_gfx90a_paired_bounded_lds_configuration({128, 16}, {2, 1}, kernel::output_element_loop::full_unroll, true),
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32-unroll-phi", 203,
        k1_gfx90a_paired_bounded_lds_configuration({16, 128}, {1, 2}, kernel::output_element_loop::full_unroll, true),
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-128x16-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32-unroll-phi-rotate", 204,
        k1_gfx90a_paired_bounded_lds_configuration({128, 16}, {2, 1}, kernel::output_element_loop::full_unroll, true, true),
        kernel::cd_format::f16, true),
    make_k1_gfx90a_grouped_request("k1-16x128-mfma16-k-k-hhs-compact-depth64-lds1-paired-read128-offset32-unroll-phi-rotate", 205,
        k1_gfx90a_paired_bounded_lds_configuration({16, 128}, {1, 2}, kernel::output_element_loop::full_unroll, true, true),
        kernel::cd_format::f16, true),
};

constexpr const named_k1_request* k1_gfx90a_grouped_request(unsigned index) {
    for (const auto& profile : k1_gfx90a_grouped_requests)
        if (profile.request.solution_index == index)
            return &profile;
    return nullptr;
}

constexpr named_k1_request k1_gfx942_compact_request(std::string_view name, unsigned index,
                                                       std::array<unsigned, 2> tile, kernel::cd_format cd) {
    auto config = k1_mfma16_configuration(tile);
    config.operands = {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
    config.cd = cd;
    config.launch_layout = cd == kernel::cd_format::f16 ? k1_hhs_compact_layout : k1_hss_compact_layout;
    config.epilogue = kernel::epilogue_fields::alpha_beta;
    return {name, {kernel::target::gfx942, index, config, kernel::configuration_id::k1}};
}
inline constexpr std::array k1_gfx942_compact_requests{
    k1_gfx942_compact_request("k1-32x32-mfma16-compact", 21, {32, 32}, kernel::cd_format::f32),
    k1_gfx942_compact_request("k1-32x32-mfma16-hhs-compact", 22, {32, 32}, kernel::cd_format::f16),
    k1_gfx942_compact_request("k1-16x16-mfma16-compact", 23, {16, 16}, kernel::cd_format::f32),
    k1_gfx942_compact_request("k1-16x16-mfma16-hhs-compact", 24, {16, 16}, kernel::cd_format::f16),
    k1_gfx942_compact_request("k1-32x16-mfma16-compact", 25, {32, 16}, kernel::cd_format::f32),
    k1_gfx942_compact_request("k1-32x16-mfma16-hhs-compact", 26, {32, 16}, kernel::cd_format::f16),
    k1_gfx942_compact_request("k1-64x16-mfma16-compact", 29, {64, 16}, kernel::cd_format::f32),
    k1_gfx942_compact_request("k1-64x16-mfma16-hhs-compact", 30, {64, 16}, kernel::cd_format::f16),
    k1_gfx942_compact_request("k1-16x64-mfma16-compact", 31, {16, 64}, kernel::cd_format::f32),
    k1_gfx942_compact_request("k1-16x64-mfma16-hhs-compact", 32, {16, 64}, kernel::cd_format::f16),
};

inline constexpr std::array k1_gfx942_full_rectangular_requests{
    named_k1_request{"k1-64x16-mfma16", {kernel::target::gfx942, 27,
        k1_mfma16_configuration({64, 16}), kernel::configuration_id::k1}},
    named_k1_request{"k1-16x64-mfma16", {kernel::target::gfx942, 28,
        k1_mfma16_configuration({16, 64}), kernel::configuration_id::k1}},
};

inline constexpr auto k1_bbs_launch_argument_layout = [] {
    auto fields = gemm_launch_fields;
    for (const auto field : {matrix_launch_field::a, matrix_launch_field::b,
                             matrix_launch_field::c, matrix_launch_field::d})
        fields[static_cast<std::size_t>(field)].type = codegen::Value::BF16Pointer;
    return codegen::make_packed_launch_argument_layout(fields);
}();
static_assert(same_gemm_packet_shape(k1_launch_argument_layout, k1_bbs_launch_argument_layout));

constexpr kernel::configuration make_k1_gfx942_bbs_configuration(std::array<unsigned, 2> tile, unsigned depth,
    kernel::contiguous_axis b = kernel::contiguous_axis::reduction, kernel::fragment_grid fragments = {},
    std::array<unsigned, 3> matrix = k1_configuration.mfma) {
    auto config = k1_matrix_configuration(tile, matrix, fragments);
    config.depth_u = depth;
    config.operands.b = b;
    config.ab = kernel::ab_format::bf16;
    config.cd = kernel::cd_format::bf16;
    config.enable_bf16_bias = true;
    config.prefetch_global_read = k1_prefetch;
    config.launch_layout = k1_bbs_launch_argument_layout;
    return config;
}
inline constexpr auto k1_gfx942_bbs_configuration = make_k1_gfx942_bbs_configuration({32, 16}, 128);
inline constexpr named_k1_request k1_gfx942_bbs_request{"k1-32x16-mfma16-bbs",
    {kernel::target::gfx942, 33, k1_gfx942_bbs_configuration, kernel::configuration_id::k1}};

constexpr named_k1_request k1_gfx942_bbs_profile(std::string_view name, unsigned index,
    std::array<unsigned, 2> tile, unsigned depth, kernel::contiguous_axis b = kernel::contiguous_axis::reduction,
    kernel::fragment_grid fragments = {}) {
    return {name, {kernel::target::gfx942, index, make_k1_gfx942_bbs_configuration(tile, depth, b, fragments),
                  kernel::configuration_id::k1}};
}

inline constexpr auto k1_gfx942_16x32_bbs_request =
    k1_gfx942_bbs_profile("k1-16x32-mfma16-bbs", 125, {16, 32}, 128);

inline constexpr auto k1_gfx942_64x32_bbs_request =
    k1_gfx942_bbs_profile("k1-64x32-mfma16-bbs-k-n-depth64", 127, {64, 32}, 64,
                           kernel::contiguous_axis::free, {1, 2});

inline constexpr auto k1_gfx942_16x128_bbs_depth32_request =
    k1_gfx942_bbs_profile("k1-16x128-mfma16-bbs-k-n-depth32", 130, {16, 128}, 32,
                           kernel::contiguous_axis::free, {1, 2});
inline constexpr auto k1_gfx942_16x128_bbs_depth64_request =
    k1_gfx942_bbs_profile("k1-16x128-mfma16-bbs-k-n-depth64", 131, {16, 128}, 64,
                           kernel::contiguous_axis::free, {1, 2});

inline constexpr auto k1_gfx942_64x32_bbs_depth128_request =
    k1_gfx942_bbs_profile("k1-64x32-mfma16-bbs-k-n-depth128", 134, {64, 32}, 128,
                           kernel::contiguous_axis::free, {1, 2});
inline constexpr auto k1_gfx942_32x64_bbs_depth128_request =
    k1_gfx942_bbs_profile("k1-32x64-mfma16-bbs-k-n-depth128", 135, {32, 64}, 128,
                           kernel::contiguous_axis::free, {1, 2});

inline constexpr auto k1_gfx942_64x32_bbs_kk_depth128_request =
    k1_gfx942_bbs_profile("k1-64x32-mfma16-bbs-k-k-depth128", 143, {64, 32}, 128,
                           kernel::contiguous_axis::reduction, {1, 2});

inline constexpr auto k1_gfx942_16x256_bbs_request =
    k1_gfx942_bbs_profile("k1-16x256-mfma16-bbs-k-n-depth32", 145, {16, 256}, 32,
                           kernel::contiguous_axis::free, {1, 4});

inline constexpr auto k1_gfx942_48x256_bbs_kn_request =
    k1_gfx942_bbs_profile("k1-48x256-mfma16-bbs-k-n-depth32", 151, {48, 256}, 32,
                           kernel::contiguous_axis::free, {3, 4});

inline constexpr auto k1_gfx942_16x192_bbs_kn_request =
    k1_gfx942_bbs_profile("k1-16x192-mfma16-bbs-k-n-depth32", 155, {16, 192}, 32,
                           kernel::contiguous_axis::free, {1, 3});

inline constexpr auto k1_gfx942_48x128_bbs_kn_request =
    k1_gfx942_bbs_profile("k1-48x128-mfma16-bbs-k-n-depth32", 167, {48, 128}, 32,
        kernel::contiguous_axis::free, {3, 2});

inline constexpr auto k1_gfx942_96x32_bbs_kn_request =
    k1_gfx942_bbs_profile("k1-96x32-mfma16-bbs-k-n-depth64", 176, {96, 32}, 64,
        kernel::contiguous_axis::free, {3, 1});

inline constexpr auto k1_gfx942_row93_bbs_paired_request = [] {
    auto selection = k1_gfx942_bbs_profile("k1-64x48-mfma16-bbs-k-k-depth128-paired-read128",
        213, {64, 48}, 128, kernel::contiguous_axis::reduction, {1, 3});
    auto& config = *selection.request.options;
    config = k1_paired_lds_configuration(config);
    config.launch = kernel::launch_restriction::grouped_single_split;
    return selection;
}();

inline constexpr auto k1_gfx942_row919_bbs_mfma32_request = [] {
    auto config = make_k1_gfx942_bbs_configuration({64, 128}, 32, kernel::contiguous_axis::free,
                                                   {1, 2}, {32, 32, 8});
    config.launch = kernel::launch_restriction::grouped_single_split;
    return named_k1_request{"k1-64x128-mfma-32x32x8-bbs",
        {kernel::target::gfx942, 217, config, kernel::configuration_id::k1}};
}();

inline constexpr std::array k1_gfx942_bbs_requests{
    k1_gfx942_row919_bbs_mfma32_request,
    k1_gfx942_row93_bbs_paired_request,
    k1_gfx942_96x32_bbs_kn_request,
    k1_gfx942_48x128_bbs_kn_request,
    k1_gfx942_16x192_bbs_kn_request,
    k1_gfx942_48x256_bbs_kn_request,
    k1_gfx942_16x256_bbs_request,
    k1_gfx942_64x32_bbs_kk_depth128_request,
    k1_gfx942_bbs_request,
    k1_gfx942_16x32_bbs_request,
    k1_gfx942_64x32_bbs_request,
    k1_gfx942_16x128_bbs_depth32_request,
    k1_gfx942_16x128_bbs_depth64_request,
    k1_gfx942_64x32_bbs_depth128_request,
    k1_gfx942_32x64_bbs_depth128_request,
    k1_gfx942_bbs_profile("k1-16x16-mfma16-bbs-depth64", 65, {16, 16}, 64),
    k1_gfx942_bbs_profile("k1-32x16-mfma16-bbs-depth64", 66, {32, 16}, 64),
    k1_gfx942_bbs_profile("k1-64x16-mfma16-bbs-depth64", 67, {64, 16}, 64),
    k1_gfx942_bbs_profile("k1-64x16-mfma16-bbs", 68, {64, 16}, 128),
    k1_gfx942_bbs_profile("k1-16x64-mfma16-bbs-depth64", 69, {16, 64}, 64),
    k1_gfx942_bbs_profile("k1-16x64-mfma16-bbs", 70, {16, 64}, 128),
    k1_gfx942_bbs_profile("k1-32x32-mfma16-bbs", 71, {32, 32}, 128),
    k1_gfx942_bbs_profile("k1-32x16-mfma16-bbs-k-n", 72, {32, 16}, 128, kernel::contiguous_axis::free),
    k1_gfx942_bbs_profile("k1-32x32-mfma16-bbs-k-n", 73, {32, 32}, 128, kernel::contiguous_axis::free),
    k1_gfx942_bbs_profile("k1-64x16-mfma16-bbs-k-n-depth64", 74, {64, 16}, 64, kernel::contiguous_axis::free),
    k1_gfx942_bbs_profile("k1-64x16-mfma16-bbs-k-n", 75, {64, 16}, 128, kernel::contiguous_axis::free),
};

constexpr const kernel::configuration* k1_gfx942_bbs_config(unsigned index) {
    for (const auto& profile : k1_gfx942_bbs_requests)
        if (profile.request.solution_index == index)
            return &*profile.request.options;
    return nullptr;
}

constexpr named_k1_request k1_gfx942_typed_request(std::string_view name, unsigned index,
    std::array<unsigned, 2> tile, kernel::cd_format cd, kernel::operand_layout operands,
    unsigned depth = k1_configuration.depth_u, kernel::fragment_grid fragments = {},
    kernel::launch_restriction launch = kernel::launch_restriction::unrestricted) {
    auto config = k1_mfma16_configuration(tile, fragments);
    config.depth_u = depth;
    config.operands = operands;
    config.cd = cd;
    config.launch = launch;
    config.launch_layout = k1_full_launch_layout(cd);
    config.prefetch_global_read = k1_prefetch;
    return {name, {kernel::target::gfx942, index, config, kernel::configuration_id::k1}};
}

constexpr named_k1_request k1_gfx942_a_free_request(std::string_view name, unsigned index,
    std::array<unsigned, 2> tile, kernel::cd_format cd,
    kernel::contiguous_axis b = kernel::contiguous_axis::free) {
    return k1_gfx942_typed_request(name, index, tile, cd, {kernel::contiguous_axis::free, b});
}

inline constexpr kernel::operand_layout k1_k_k_operands{
    kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction};

inline constexpr auto k1_gfx942_16x32_hhs_request =
    k1_gfx942_typed_request("k1-16x32-mfma16-hhs-k-k", 124, {16, 32},
                            kernel::cd_format::f16, k1_k_k_operands, 128);

inline constexpr auto k1_gfx942_64x32_hhs_request =
    k1_gfx942_typed_request("k1-64x32-mfma16-hhs-k-n-depth64", 126, {64, 32},
                            kernel::cd_format::f16, {}, 64, {1, 2});

inline constexpr auto k1_gfx942_16x128_hhs_depth32_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hhs-k-n-depth32", 128, {16, 128},
                            kernel::cd_format::f16, {}, 32, {1, 2});
inline constexpr auto k1_gfx942_16x128_hhs_depth64_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hhs-k-n-depth64", 129, {16, 128},
                            kernel::cd_format::f16, {}, 64, {1, 2});

inline constexpr auto k1_gfx942_64x32_hhs_depth128_request =
    k1_gfx942_typed_request("k1-64x32-mfma16-hhs-k-n-depth128", 132, {64, 32},
                            kernel::cd_format::f16, {}, 128, {1, 2});
inline constexpr auto k1_gfx942_32x64_hhs_depth128_request =
    k1_gfx942_typed_request("k1-32x64-mfma16-hhs-k-n-depth128", 133, {32, 64},
                            kernel::cd_format::f16, {}, 128, {1, 2});

inline constexpr auto k1_gfx942_16x128_hss_kn_depth32_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hss-k-n-depth32", 136, {16, 128},
                            kernel::cd_format::f32, {}, 32, {1, 2});

inline constexpr auto k1_gfx942_16x128_hss_kn_depth64_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hss-k-n-depth64", 137, {16, 128},
                            kernel::cd_format::f32, {}, 64, {1, 2});

inline constexpr auto k1_gfx942_16x128_hhs_kk_depth32_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hhs-k-k-depth32", 138, {16, 128},
                            kernel::cd_format::f16, k1_k_k_operands, 32, {1, 2});

inline constexpr auto k1_gfx942_16x128_hhs_kk_depth64_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hhs-k-k-depth64", 139, {16, 128},
                            kernel::cd_format::f16, k1_k_k_operands, 64, {1, 2});

inline constexpr named_k1_request k1_gfx942_row281_paired_request{
    "k1-16x128-mfma16-hhs-k-k-depth64-paired-read128",
    {kernel::target::gfx942, 206,
     k1_paired_lds_configuration(*k1_gfx942_16x128_hhs_kk_depth64_request.request.options),
     kernel::configuration_id::k1}};

constexpr named_k1_request k1_gfx942_bounded_request(named_k1_request selection, std::string_view name,
    unsigned index, kernel::output_element_loop output_loop = kernel::output_element_loop::counted) {
    selection.name = name;
    selection.request.solution_index = index;
    auto& config = *selection.request.options;
    config.bounded_global_a = true;
    config.bounded_global_b = true;
    config.output_loop = output_loop;
    return selection;
}

inline constexpr auto k1_gfx942_row281_bounded_request = k1_gfx942_bounded_request(
    k1_gfx942_row281_paired_request, "k1-16x128-mfma16-hhs-k-k-depth64-paired-read128-offset32", 207, kernel::output_element_loop::counted);
inline constexpr auto k1_gfx942_row281_unroll_request = k1_gfx942_bounded_request(
    k1_gfx942_row281_paired_request, "k1-16x128-mfma16-hhs-k-k-depth64-paired-read128-offset32-unroll", 208, kernel::output_element_loop::full_unroll);

constexpr named_k1_request k1_gfx942_64x48_paired_request(std::string_view name, unsigned index,
    unsigned depth, kernel::cd_format cd = kernel::cd_format::f16,
    kernel::launch_restriction launch = kernel::launch_restriction::unrestricted) {
    auto selection = k1_gfx942_typed_request(name, index, {64, 48}, cd,
        k1_k_k_operands, depth, {1, 3}, launch);
    selection.request.options = k1_paired_lds_configuration(*selection.request.options);
    return selection;
}
inline constexpr auto k1_gfx942_row245_paired_request = k1_gfx942_64x48_paired_request(
    "k1-64x48-mfma16-hhs-k-k-depth64-paired-read128", 209, 64);
inline constexpr auto k1_gfx942_row399_paired_request = k1_gfx942_64x48_paired_request(
    "k1-64x48-mfma16-hhs-k-k-depth128-paired-read128", 211, 128);
inline constexpr auto k1_gfx942_row399_hss_paired_request = k1_gfx942_64x48_paired_request(
    "k1-64x48-mfma16-hss-k-k-depth128-paired-read128", 212, 128,
    kernel::cd_format::f32, kernel::launch_restriction::grouped_single_split);
inline constexpr auto k1_gfx942_row245_bounded_request = k1_gfx942_bounded_request(
    k1_gfx942_row245_paired_request, "k1-64x48-mfma16-hhs-k-k-depth64-paired-read128-offset32", 210);

inline constexpr auto k1_gfx942_16x128_hss_kk_depth32_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hss-k-k-depth32", 140, {16, 128},
                            kernel::cd_format::f32, k1_k_k_operands, 32, {1, 2});

inline constexpr auto k1_gfx942_16x128_hss_kk_depth64_request =
    k1_gfx942_typed_request("k1-16x128-mfma16-hss-k-k-depth64", 141, {16, 128},
                            kernel::cd_format::f32, k1_k_k_operands, 64, {1, 2});

inline constexpr auto k1_gfx942_64x32_hhs_kk_depth128_request =
    k1_gfx942_typed_request("k1-64x32-mfma16-hhs-k-k-depth128", 142, {64, 32},
                            kernel::cd_format::f16, k1_k_k_operands, 128, {1, 2});

inline constexpr auto k1_gfx942_16x256_hhs_request =
    k1_gfx942_typed_request("k1-16x256-mfma16-hhs-k-n-depth32", 144, {16, 256},
                            kernel::cd_format::f16, {}, 32, {1, 4});

inline constexpr auto k1_gfx942_16x256_hss_request =
    k1_gfx942_typed_request("k1-16x256-mfma16-hss-k-n-depth32", 146, {16, 256},
                            kernel::cd_format::f32, {}, 32, {1, 4});

inline constexpr auto k1_gfx942_16x256_hhs_kk_request =
    k1_gfx942_typed_request("k1-16x256-mfma16-hhs-k-k-depth32", 147, {16, 256},
                            kernel::cd_format::f16, k1_k_k_operands, 32, {1, 4});

inline constexpr auto k1_gfx942_16x256_hss_kk_request =
    k1_gfx942_typed_request("k1-16x256-mfma16-hss-k-k-depth32", 148, {16, 256},
                            kernel::cd_format::f32, k1_k_k_operands, 32, {1, 4});

inline constexpr auto k1_gfx942_48x256_hhs_kn_request =
    k1_gfx942_typed_request("k1-48x256-mfma16-hhs-k-n-depth32", 149, {48, 256},
                            kernel::cd_format::f16, {}, 32, {3, 4});

inline constexpr auto k1_gfx942_48x256_hss_kn_request =
    k1_gfx942_typed_request("k1-48x256-mfma16-hss-k-n-depth32", 150, {48, 256},
                            kernel::cd_format::f32, {}, 32, {3, 4});

inline constexpr auto k1_gfx942_48x256_hhs_kk_request =
    k1_gfx942_typed_request("k1-48x256-mfma16-hhs-k-k-depth32", 152, {48, 256},
                            kernel::cd_format::f16, k1_k_k_operands, 32, {3, 4});

inline constexpr auto k1_gfx942_48x256_hss_kk_request =
    k1_gfx942_typed_request("k1-48x256-mfma16-hss-k-k-depth32", 153, {48, 256},
                            kernel::cd_format::f32, k1_k_k_operands, 32, {3, 4});

inline constexpr auto k1_gfx942_16x192_hhs_kn_request =
    k1_gfx942_typed_request("k1-16x192-mfma16-hhs-k-n-depth32", 154, {16, 192},
                            kernel::cd_format::f16, {}, 32, {1, 3});

inline constexpr auto k1_gfx942_16x192_hhs_kk_request =
    k1_gfx942_typed_request("k1-16x192-mfma16-hhs-k-k-depth32", 156, {16, 192},
                            kernel::cd_format::f16, k1_k_k_operands, 32, {1, 3});

inline constexpr auto k1_gfx942_16x192_hhs_am_bk_request =
    k1_gfx942_typed_request("k1-16x192-mfma16-hhs-a-m-b-k-depth32", 214, {16, 192},
        kernel::cd_format::f16, {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}, 32, {1, 3});

inline constexpr auto k1_gfx942_16x192_hss_kn_grouped_single_split_request =
    k1_gfx942_typed_request("k1-16x192-mfma16-hss-k-n-depth32-grouped-single-split", 157, {16, 192},
        kernel::cd_format::f32, {}, 32, {1, 3}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_16x192_hss_kk_grouped_single_split_request =
    k1_gfx942_typed_request("k1-16x192-mfma16-hss-k-k-depth32-grouped-single-split", 158, {16, 192},
        kernel::cd_format::f32, k1_k_k_operands, 32, {1, 3}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_192x16_hhs_kn_request =
    k1_gfx942_typed_request("k1-192x16-mfma16-hhs-k-n-depth32", 159, {192, 16},
        kernel::cd_format::f16, {}, 32, {3, 1});

inline constexpr auto k1_gfx942_192x16_hhs_kk_request =
    k1_gfx942_typed_request("k1-192x16-mfma16-hhs-k-k-depth32", 160, {192, 16},
        kernel::cd_format::f16, k1_k_k_operands, 32, {3, 1});

inline constexpr auto k1_gfx942_192x16_hss_kn_grouped_single_split_request =
    k1_gfx942_typed_request("k1-192x16-mfma16-hss-k-n-depth32-grouped-single-split", 161, {192, 16},
        kernel::cd_format::f32, {}, 32, {3, 1}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_192x16_hss_kk_grouped_single_split_request =
    k1_gfx942_typed_request("k1-192x16-mfma16-hss-k-k-depth32-grouped-single-split", 162, {192, 16},
        kernel::cd_format::f32, k1_k_k_operands, 32, {3, 1}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_48x128_hhs_kn_request =
    k1_gfx942_typed_request("k1-48x128-mfma16-hhs-k-n-depth32", 163, {48, 128},
        kernel::cd_format::f16, {}, 32, {3, 2});

inline constexpr auto k1_gfx942_48x128_hhs_kk_request =
    k1_gfx942_typed_request("k1-48x128-mfma16-hhs-k-k-depth32", 164, {48, 128},
        kernel::cd_format::f16, k1_k_k_operands, 32, {3, 2});

inline constexpr auto k1_gfx942_48x128_hss_kn_request =
    k1_gfx942_typed_request("k1-48x128-mfma16-hss-k-n-depth32", 165, {48, 128},
        kernel::cd_format::f32, {}, 32, {3, 2});

inline constexpr auto k1_gfx942_48x128_hss_kk_request =
    k1_gfx942_typed_request("k1-48x128-mfma16-hss-k-k-depth32", 166, {48, 128},
        kernel::cd_format::f32, k1_k_k_operands, 32, {3, 2});

inline constexpr auto k1_gfx942_96x96_hhs_kn_request =
    k1_gfx942_typed_request("k1-96x96-mfma16-hhs-k-n-depth32", 168, {96, 96},
        kernel::cd_format::f16, {}, 32, {3, 3});

inline constexpr auto k1_gfx942_96x96_hhs_kk_request =
    k1_gfx942_typed_request("k1-96x96-mfma16-hhs-k-k-depth32", 169, {96, 96},
        kernel::cd_format::f16, k1_k_k_operands, 32, {3, 3});

inline constexpr auto k1_gfx942_96x96_hss_kn_grouped_single_split_request =
    k1_gfx942_typed_request("k1-96x96-mfma16-hss-k-n-depth32-grouped-single-split", 170, {96, 96},
        kernel::cd_format::f32, {}, 32, {3, 3}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_96x96_hss_kk_grouped_single_split_request =
    k1_gfx942_typed_request("k1-96x96-mfma16-hss-k-k-depth32-grouped-single-split", 171, {96, 96},
        kernel::cd_format::f32, k1_k_k_operands, 32, {3, 3}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_96x32_hhs_kn_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hhs-k-n-depth64", 172, {96, 32},
        kernel::cd_format::f16, {}, 64, {3, 1});

inline constexpr auto k1_gfx942_96x32_hhs_kk_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hhs-k-k-depth64", 173, {96, 32},
        kernel::cd_format::f16, k1_k_k_operands, 64, {3, 1});

inline constexpr auto k1_gfx942_96x32_hss_kn_grouped_single_split_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hss-k-n-depth64-grouped-single-split", 174, {96, 32},
        kernel::cd_format::f32, {}, 64, {3, 1}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_96x32_hss_kk_grouped_single_split_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hss-k-k-depth64-grouped-single-split", 175, {96, 32},
        kernel::cd_format::f32, k1_k_k_operands, 64, {3, 1}, kernel::launch_restriction::grouped_single_split);

inline constexpr auto k1_gfx942_32x96_hhs_kk_depth32_request =
    k1_gfx942_typed_request("k1-32x96-mfma16-hhs-k-k-depth32", 177, {32, 96},
        kernel::cd_format::f16, k1_k_k_operands, 32, {1, 3});

inline constexpr auto k1_gfx942_96x32_hhs_kk_depth32_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hhs-k-k-depth32", 178, {96, 32},
        kernel::cd_format::f16, k1_k_k_operands, 32, {3, 1});

inline constexpr auto k1_gfx942_32x96_hhs_kn_depth32_request =
    k1_gfx942_typed_request("k1-32x96-mfma16-hhs-k-n-depth32", 179, {32, 96},
        kernel::cd_format::f16, {}, 32, {1, 3});

inline constexpr auto k1_gfx942_96x32_hhs_kn_depth32_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hhs-k-n-depth32", 180, {96, 32},
        kernel::cd_format::f16, {}, 32, {3, 1});

inline constexpr auto k1_gfx942_32x96_hss_kk_depth32_request =
    k1_gfx942_typed_request("k1-32x96-mfma16-hss-k-k-depth32", 181, {32, 96},
        kernel::cd_format::f32, k1_k_k_operands, 32, {1, 3});

inline constexpr auto k1_gfx942_96x32_hss_kk_depth32_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hss-k-k-depth32", 182, {96, 32},
        kernel::cd_format::f32, k1_k_k_operands, 32, {3, 1});

inline constexpr auto k1_gfx942_32x96_hss_kn_depth32_request =
    k1_gfx942_typed_request("k1-32x96-mfma16-hss-k-n-depth32", 183, {32, 96},
        kernel::cd_format::f32, {}, 32, {1, 3});

inline constexpr auto k1_gfx942_96x32_hss_kn_depth32_request =
    k1_gfx942_typed_request("k1-96x32-mfma16-hss-k-n-depth32", 184, {96, 32},
        kernel::cd_format::f32, {}, 32, {3, 1});

inline constexpr auto k1_gfx942_48x64_hhs_kk_depth64_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hhs-k-k-depth64", 185, {48, 64},
        kernel::cd_format::f16, k1_k_k_operands, 64, {3, 1});

inline constexpr auto k1_gfx942_64x48_hhs_kk_depth32_request =
    k1_gfx942_typed_request("k1-64x48-mfma16-hhs-k-k-depth32", 186, {64, 48},
        kernel::cd_format::f16, k1_k_k_operands, 32, {1, 3});

inline constexpr auto k1_gfx942_48x64_hhs_kk_depth32_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hhs-k-k-depth32", 187, {48, 64},
        kernel::cd_format::f16, k1_k_k_operands, 32, {3, 1});

inline constexpr auto k1_gfx942_48x64_hhs_kn_depth64_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hhs-k-n-depth64", 188, {48, 64},
        kernel::cd_format::f16, {}, 64, {3, 1});

inline constexpr auto k1_gfx942_64x48_hhs_kn_depth32_request =
    k1_gfx942_typed_request("k1-64x48-mfma16-hhs-k-n-depth32", 189, {64, 48},
        kernel::cd_format::f16, {}, 32, {1, 3});

inline constexpr auto k1_gfx942_48x64_hhs_kn_depth32_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hhs-k-n-depth32", 190, {48, 64},
        kernel::cd_format::f16, {}, 32, {3, 1});

inline constexpr auto k1_gfx942_48x64_hss_kk_depth64_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hss-k-k-depth64", 191, {48, 64},
        kernel::cd_format::f32, k1_k_k_operands, 64, {3, 1});

inline constexpr auto k1_gfx942_64x48_hss_kk_depth32_request =
    k1_gfx942_typed_request("k1-64x48-mfma16-hss-k-k-depth32", 192, {64, 48},
        kernel::cd_format::f32, k1_k_k_operands, 32, {1, 3});

inline constexpr auto k1_gfx942_48x64_hss_kk_depth32_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hss-k-k-depth32", 193, {48, 64},
        kernel::cd_format::f32, k1_k_k_operands, 32, {3, 1});

inline constexpr auto k1_gfx942_48x64_hss_kn_depth64_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hss-k-n-depth64", 194, {48, 64},
        kernel::cd_format::f32, {}, 64, {3, 1});

inline constexpr auto k1_gfx942_64x48_hss_kn_depth32_request =
    k1_gfx942_typed_request("k1-64x48-mfma16-hss-k-n-depth32", 195, {64, 48},
        kernel::cd_format::f32, {}, 32, {1, 3});

inline constexpr auto k1_gfx942_48x64_hss_kn_depth32_request =
    k1_gfx942_typed_request("k1-48x64-mfma16-hss-k-n-depth32", 196, {48, 64},
        kernel::cd_format::f32, {}, 32, {3, 1});

inline constexpr std::array k1_gfx942_typed_requests{
    make_k1_grouped_request("k1-64x64-mfma-32x32x8-hhs", 215, kernel::target::gfx942,
        k1_64x64_mfma32_configuration, kernel::cd_format::f16, false),
    make_k1_grouped_request("k1-64x64-mfma-32x32x8", 216, kernel::target::gfx942,
        k1_64x64_mfma32_configuration, kernel::cd_format::f32, false),
    k1_gfx942_48x64_hhs_kk_depth64_request,
    k1_gfx942_64x48_hhs_kk_depth32_request,
    k1_gfx942_48x64_hhs_kk_depth32_request,
    k1_gfx942_48x64_hhs_kn_depth64_request,
    k1_gfx942_64x48_hhs_kn_depth32_request,
    k1_gfx942_48x64_hhs_kn_depth32_request,
    k1_gfx942_48x64_hss_kk_depth64_request,
    k1_gfx942_64x48_hss_kk_depth32_request,
    k1_gfx942_48x64_hss_kk_depth32_request,
    k1_gfx942_48x64_hss_kn_depth64_request,
    k1_gfx942_64x48_hss_kn_depth32_request,
    k1_gfx942_48x64_hss_kn_depth32_request,
    k1_gfx942_32x96_hhs_kk_depth32_request,
    k1_gfx942_96x32_hhs_kk_depth32_request,
    k1_gfx942_32x96_hhs_kn_depth32_request,
    k1_gfx942_96x32_hhs_kn_depth32_request,
    k1_gfx942_32x96_hss_kk_depth32_request,
    k1_gfx942_96x32_hss_kk_depth32_request,
    k1_gfx942_32x96_hss_kn_depth32_request,
    k1_gfx942_96x32_hss_kn_depth32_request,
    k1_gfx942_96x32_hhs_kn_request,
    k1_gfx942_96x32_hhs_kk_request,
    k1_gfx942_96x32_hss_kn_grouped_single_split_request,
    k1_gfx942_96x32_hss_kk_grouped_single_split_request,
    k1_gfx942_96x96_hhs_kn_request,
    k1_gfx942_96x96_hhs_kk_request,
    k1_gfx942_96x96_hss_kn_grouped_single_split_request,
    k1_gfx942_96x96_hss_kk_grouped_single_split_request,
    k1_gfx942_48x128_hhs_kn_request,
    k1_gfx942_48x128_hhs_kk_request,
    k1_gfx942_48x128_hss_kn_request,
    k1_gfx942_48x128_hss_kk_request,
    k1_gfx942_192x16_hhs_kn_request,
    k1_gfx942_192x16_hhs_kk_request,
    k1_gfx942_192x16_hss_kn_grouped_single_split_request,
    k1_gfx942_192x16_hss_kk_grouped_single_split_request,
    k1_gfx942_16x192_hss_kn_grouped_single_split_request,
    k1_gfx942_16x192_hss_kk_grouped_single_split_request,
    k1_gfx942_16x192_hhs_kn_request,
    k1_gfx942_16x192_hhs_kk_request,
    k1_gfx942_16x192_hhs_am_bk_request,
    k1_gfx942_16x256_hhs_kk_request,
    k1_gfx942_16x256_hss_kk_request,
    k1_gfx942_48x256_hhs_kn_request,
    k1_gfx942_48x256_hss_kn_request,
    k1_gfx942_48x256_hhs_kk_request,
    k1_gfx942_48x256_hss_kk_request,
    k1_gfx942_16x256_hhs_request,
    k1_gfx942_16x256_hss_request,
    k1_gfx942_16x128_hss_kn_depth32_request,
    k1_gfx942_16x128_hss_kn_depth64_request,
    k1_gfx942_16x128_hhs_kk_depth32_request,
    k1_gfx942_16x128_hhs_kk_depth64_request,
    k1_gfx942_row281_paired_request,
    k1_gfx942_row281_bounded_request,
    k1_gfx942_row281_unroll_request,
    k1_gfx942_row245_paired_request,
    k1_gfx942_row245_bounded_request,
    k1_gfx942_row399_paired_request,
    k1_gfx942_row399_hss_paired_request,
    k1_gfx942_16x128_hss_kk_depth32_request,
    k1_gfx942_16x128_hss_kk_depth64_request,
    k1_gfx942_64x32_hhs_kk_depth128_request,
    k1_gfx942_16x32_hhs_request,
    k1_gfx942_64x32_hhs_request,
    k1_gfx942_16x128_hhs_depth32_request,
    k1_gfx942_16x128_hhs_depth64_request,
    k1_gfx942_64x32_hhs_depth128_request,
    k1_gfx942_32x64_hhs_depth128_request,
    k1_gfx942_a_free_request("k1-16x16-mfma16-a-m-b-n", 34, {16, 16}, kernel::cd_format::f32),
    k1_gfx942_a_free_request("k1-16x16-mfma16-hhs-a-m-b-n", 35, {16, 16}, kernel::cd_format::f16),
    k1_gfx942_a_free_request("k1-16x64-mfma16-a-m-b-n", 40, {16, 64}, kernel::cd_format::f32),
    k1_gfx942_a_free_request("k1-16x64-mfma16-hhs-a-m-b-n", 41, {16, 64}, kernel::cd_format::f16),
    k1_gfx942_a_free_request("k1-32x16-mfma16-a-m-b-n", 36, {32, 16}, kernel::cd_format::f32),
    k1_gfx942_a_free_request("k1-32x16-mfma16-hhs-a-m-b-n", 37, {32, 16}, kernel::cd_format::f16),
    k1_gfx942_a_free_request("k1-64x16-mfma16-a-m-b-n", 38, {64, 16}, kernel::cd_format::f32),
    k1_gfx942_a_free_request("k1-64x16-mfma16-hhs-a-m-b-n", 39, {64, 16}, kernel::cd_format::f16),
    k1_gfx942_a_free_request("k1-32x32-mfma16-a-m-b-n", 42, {32, 32}, kernel::cd_format::f32),
    k1_gfx942_a_free_request("k1-32x32-mfma16-hhs-a-m-b-n", 43, {32, 32}, kernel::cd_format::f16),
    k1_gfx942_a_free_request("k1-16x16-mfma16-a-m-b-k", 44, {16, 16}, kernel::cd_format::f32,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-16x16-mfma16-hhs-a-m-b-k", 45, {16, 16}, kernel::cd_format::f16,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-32x16-mfma16-a-m-b-k", 46, {32, 16}, kernel::cd_format::f32,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-32x16-mfma16-hhs-a-m-b-k", 47, {32, 16}, kernel::cd_format::f16,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-64x16-mfma16-a-m-b-k", 48, {64, 16}, kernel::cd_format::f32,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-64x16-mfma16-hhs-a-m-b-k", 49, {64, 16}, kernel::cd_format::f16,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-32x32-mfma16-a-m-b-k", 50, {32, 32}, kernel::cd_format::f32,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-32x32-mfma16-hhs-a-m-b-k", 51, {32, 32}, kernel::cd_format::f16,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-16x64-mfma16-a-m-b-k", 52, {16, 64}, kernel::cd_format::f32,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_a_free_request("k1-16x64-mfma16-hhs-a-m-b-k", 53, {16, 64}, kernel::cd_format::f16,
                            kernel::contiguous_axis::reduction),
    k1_gfx942_typed_request("k1-16x16-mfma16-k-k", 54, {16, 16},
                            kernel::cd_format::f32, k1_k_k_operands),
    k1_gfx942_typed_request("k1-16x16-mfma16-hhs-k-k", 55, {16, 16},
                            kernel::cd_format::f16, k1_k_k_operands),
    k1_gfx942_typed_request("k1-32x16-mfma16-k-k", 56, {32, 16},
                            kernel::cd_format::f32, k1_k_k_operands),
    k1_gfx942_typed_request("k1-32x16-mfma16-hhs-k-k", 57, {32, 16},
                            kernel::cd_format::f16, k1_k_k_operands),
    k1_gfx942_typed_request("k1-64x16-mfma16-k-k", 58, {64, 16},
                            kernel::cd_format::f32, k1_k_k_operands),
    k1_gfx942_typed_request("k1-64x16-mfma16-hhs-k-k", 59, {64, 16},
                            kernel::cd_format::f16, k1_k_k_operands),
    k1_gfx942_typed_request("k1-32x32-mfma16-k-k", 60, {32, 32},
                            kernel::cd_format::f32, k1_k_k_operands),
    k1_gfx942_typed_request("k1-32x32-mfma16-hhs-k-k", 61, {32, 32},
                            kernel::cd_format::f16, k1_k_k_operands),
    k1_gfx942_typed_request("k1-16x64-mfma16-k-k", 62, {16, 64},
                            kernel::cd_format::f32, k1_k_k_operands),
    k1_gfx942_typed_request("k1-16x64-mfma16-hhs-k-k", 63, {16, 64},
                            kernel::cd_format::f16, k1_k_k_operands),
};

constexpr auto k1_gfx942_scaled_fp8_request(std::string_view name, unsigned index, matrix_launch_field operand,
    std::array<unsigned, 2> tile = {32, 16}, unsigned depth = 64,
    kernel::contiguous_axis b_axis = kernel::contiguous_axis::reduction) {
    auto profile = k1_gfx942_typed_request(name, index, tile, kernel::cd_format::f16,
        {kernel::contiguous_axis::free, b_axis}, depth, {}, kernel::launch_restriction::grouped_single_split);
    auto& config = *profile.request.options;
    const bool fp8_a = operand == matrix_launch_field::a;
    config.operands.encodings[fp8_a ? 0 : 1] = kernel::operand_encoding::fp8_fnuz;
    config.epilogue = kernel::epilogue_fields::scalar_ab;
    config.launch_layout = fp8_a ? codegen::k1::scaled_fp8_a_layout : codegen::k1::scaled_fp8_b_layout;
    return profile;
}

inline constexpr auto k1_gfx942_scaled_fp8_b_request =
    k1_gfx942_scaled_fp8_request("k1-32x16-mfma16-fp8-b-scaled", 218, matrix_launch_field::b);
inline constexpr auto k1_gfx942_scaled_fp8_a_request =
    k1_gfx942_scaled_fp8_request("k1-32x16-mfma16-fp8-a-scaled", 219, matrix_launch_field::a);

inline constexpr auto k1_gfx942_scaled_fp8_64x16_a_request =
    k1_gfx942_scaled_fp8_request("k1-64x16-mfma16-fp8-a-scaled", 220, matrix_launch_field::a, {64, 16});
inline constexpr auto k1_gfx942_scaled_fp8_64x16_b_request =
    k1_gfx942_scaled_fp8_request("k1-64x16-mfma16-fp8-b-scaled", 221, matrix_launch_field::b, {64, 16});

inline constexpr auto k1_gfx942_scaled_fp8_64x16_a_depth32_request =
    k1_gfx942_scaled_fp8_request("k1-64x16-mfma16-fp8-a-scaled-depth32", 222, matrix_launch_field::a, {64, 16}, 32);

inline constexpr auto k1_gfx942_scaled_fp8_64x16_b_depth32_request =
    k1_gfx942_scaled_fp8_request("k1-64x16-mfma16-fp8-b-scaled-depth32", 223, matrix_launch_field::b, {64, 16}, 32);

inline constexpr auto k1_gfx942_scaled_fp8_64x16_a_depth128_request =
    k1_gfx942_scaled_fp8_request("k1-64x16-mfma16-fp8-a-scaled-depth128", 224, matrix_launch_field::a, {64, 16}, 128);

inline constexpr auto k1_gfx942_scaled_fp8_64x16_b_depth128_request =
    k1_gfx942_scaled_fp8_request("k1-64x16-mfma16-fp8-b-scaled-depth128", 225, matrix_launch_field::b, {64, 16}, 128);

inline constexpr auto k1_gfx942_scaled_fp8_16x16_mn_a_request =
    k1_gfx942_scaled_fp8_request("k1-16x16-mfma16-fp8-a-scaled-a-m-b-n", 226, matrix_launch_field::a,
                                {16, 16}, 32, kernel::contiguous_axis::free);

inline constexpr auto k1_gfx942_scaled_fp8_16x16_mn_b_request =
    k1_gfx942_scaled_fp8_request("k1-16x16-mfma16-fp8-b-scaled-a-m-b-n", 227, matrix_launch_field::b,
                                {16, 16}, 32, kernel::contiguous_axis::free);

inline constexpr auto k1_gfx942_scaled_fp8_16x16_mn_a_depth64_request =
    k1_gfx942_scaled_fp8_request("k1-16x16-mfma16-fp8-a-scaled-a-m-b-n-depth64", 228, matrix_launch_field::a,
                                {16, 16}, 64, kernel::contiguous_axis::free);

inline constexpr auto k1_gfx942_scaled_fp8_16x16_mn_b_depth64_request =
    k1_gfx942_scaled_fp8_request("k1-16x16-mfma16-fp8-b-scaled-a-m-b-n-depth64", 229, matrix_launch_field::b,
                                {16, 16}, 64, kernel::contiguous_axis::free);

inline constexpr auto k1_gfx942_scaled_fp8_16x16_mn_a_depth128_request =
    k1_gfx942_scaled_fp8_request("k1-16x16-mfma16-fp8-a-scaled-a-m-b-n-depth128", 230, matrix_launch_field::a,
                                {16, 16}, 128, kernel::contiguous_axis::free);

inline constexpr auto k1_gfx942_scaled_fp8_16x16_mn_b_depth128_request =
    k1_gfx942_scaled_fp8_request("k1-16x16-mfma16-fp8-b-scaled-a-m-b-n-depth128", 231, matrix_launch_field::b,
                                {16, 16}, 128, kernel::contiguous_axis::free);

inline constexpr auto k1_gfx942_scaled_fp8_16x64_a_request =
    k1_gfx942_scaled_fp8_request("k1-16x64-mfma16-fp8-a-scaled", 232, matrix_launch_field::a, {16, 64});

inline constexpr auto k1_gfx942_scaled_fp8_16x64_b_request =
    k1_gfx942_scaled_fp8_request("k1-16x64-mfma16-fp8-b-scaled", 233, matrix_launch_field::b, {16, 64});

inline constexpr auto k1_gfx942_scaled_fp8_16x64_a_depth32_request =
    k1_gfx942_scaled_fp8_request("k1-16x64-mfma16-fp8-a-scaled-depth32", 234, matrix_launch_field::a, {16, 64}, 32);

inline constexpr auto k1_gfx942_scaled_fp8_16x64_b_depth32_request =
    k1_gfx942_scaled_fp8_request("k1-16x64-mfma16-fp8-b-scaled-depth32", 235, matrix_launch_field::b, {16, 64}, 32);

inline constexpr std::array k1_gfx942_scaled_fp8_requests{
    &k1_gfx942_scaled_fp8_b_request, &k1_gfx942_scaled_fp8_a_request,
    &k1_gfx942_scaled_fp8_64x16_a_request, &k1_gfx942_scaled_fp8_64x16_b_request,
    &k1_gfx942_scaled_fp8_64x16_a_depth32_request, &k1_gfx942_scaled_fp8_64x16_b_depth32_request,
    &k1_gfx942_scaled_fp8_64x16_a_depth128_request, &k1_gfx942_scaled_fp8_64x16_b_depth128_request,
    &k1_gfx942_scaled_fp8_16x16_mn_a_request, &k1_gfx942_scaled_fp8_16x16_mn_b_request,
    &k1_gfx942_scaled_fp8_16x16_mn_a_depth64_request, &k1_gfx942_scaled_fp8_16x16_mn_b_depth64_request,
    &k1_gfx942_scaled_fp8_16x16_mn_a_depth128_request, &k1_gfx942_scaled_fp8_16x16_mn_b_depth128_request,
    &k1_gfx942_scaled_fp8_16x64_a_request, &k1_gfx942_scaled_fp8_16x64_b_request,
    &k1_gfx942_scaled_fp8_16x64_a_depth32_request, &k1_gfx942_scaled_fp8_16x64_b_depth32_request,
};

constexpr const kernel::configuration* k1_gfx942_typed_config(unsigned index) {
    for (const auto* profile : k1_gfx942_scaled_fp8_requests)
        if (index == profile->request.solution_index)
            return &*profile->request.options;
    for (const auto& profile : k1_gfx942_typed_requests)
        if (profile.request.solution_index == index) return &*profile.request.options;
    return nullptr;
}

constexpr bool is_k1_gfx942_full_typed(const kernel::request& request) {
    if (request.processor != kernel::target::gfx942 || request.id != kernel::configuration_id::k1 ||
        !request.options)
        return false;
    const auto index = request.solution_index;
    if (index == k1_gfx942_full_rectangular_requests[0].request.solution_index ||
        index == k1_gfx942_full_rectangular_requests[1].request.solution_index)
        return true;
    return (request.options->depth_u == 64 || request.options->depth_u == 128) &&
        (index == k1_request.solution_index || index == k1_32x16_mfma16_request.solution_index ||
         index == k1_32x32_mfma16_request.solution_index);
}

constexpr bool supports_k1_gfx90a_depth64(unsigned solution_index) {
    return solution_index == k1_32x32_mfma16_request.solution_index ||
           solution_index == k1_gfx90a_hhs_request.solution_index ||
           solution_index == k1_gfx90a_hss_compact_request.solution_index ||
           solution_index == k1_gfx90a_hhs_compact_request.solution_index;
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

constexpr named_k1_request k1_gfx1250_grid_request(std::string_view name, unsigned index,
                                                    kernel::operand_layout operands, kernel::cd_format cd,
                                                    bool device_alpha = false) {
    auto config = k1_configuration;
    config.macro_tile = {32, 32};
    config.depth_u = 256;
    if (device_alpha)
        config.epilogue = kernel::epilogue_fields::device_alpha;
    config.launch = kernel::launch_restriction::grouped_single_split;
    config.workgroup = {32, 4, 1};
    config.max_workgroup_size = 256; // The shared wave32 lowerer converts the wave64-sized count to 128.
    config.operands = operands;
    config.cd = cd;
    config.launch_layout = k1_full_launch_layout(cd);
    config.prefetch_global_read = k1_prefetch;
    return {name, {kernel::target::gfx1250, index, config, kernel::configuration_id::k1}};
}

inline constexpr unsigned k1_gfx1250_gridbased_kn_hss_solution = 65;
inline constexpr unsigned k1_gfx1250_gridbased_kn_hhs_solution = 66;
inline constexpr unsigned k1_gfx1250_gridbased_kk_hss_solution = 67;
inline constexpr unsigned k1_gfx1250_gridbased_kk_hhs_solution = 68;
inline constexpr unsigned k1_gfx1250_gridbased_mk_hss_solution = 69;
inline constexpr unsigned k1_gfx1250_gridbased_mk_hhs_solution = 70;
inline constexpr unsigned k1_gfx1250_gridbased_mn_hss_solution = 71;
inline constexpr unsigned k1_gfx1250_gridbased_mn_hhs_solution = 72;
constexpr auto gfx1250_256x128_request(std::string_view name, unsigned index, kernel::operand_layout operands,
                                       kernel::cd_format cd = kernel::cd_format::f32, bool device_alpha = false) {
    auto result = k1_gfx1250_grid_request(name, index, operands, cd, device_alpha);
    auto& config = *result.request.options;
    config.macro_tile = {256, 128};
    config.depth_u = 128;
    config.wave_fragments = {8, 4};
    return result;
}
inline constexpr auto k1_gfx1250_gridbased_kn_row0_hss = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-kn-256x128-hss", 73, {});
inline constexpr auto k1_gfx1250_gridbased_mn_row0_hss = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-mn-256x128-hss", 74, {kernel::contiguous_axis::free, kernel::contiguous_axis::free});

inline constexpr auto k1_gfx1250_gridbased_mk_row0_hss = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-mk-256x128-hss", 75, {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction});
inline constexpr auto k1_gfx1250_gridbased_kk_row0_hss = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-kk-256x128-hss", 76,
    {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}, kernel::cd_format::f32, true);
inline constexpr auto k1_gfx1250_gridbased_kn_row0_hhs = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-kn-256x128-hhs", 77, {}, kernel::cd_format::f16);
inline constexpr auto k1_gfx1250_gridbased_mk_row0_hhs = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-mk-256x128-hhs", 78,
    {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}, kernel::cd_format::f16);
inline constexpr auto k1_gfx1250_gridbased_mn_row0_hhs = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-mn-256x128-hhs", 79,
    {kernel::contiguous_axis::free, kernel::contiguous_axis::free}, kernel::cd_format::f16);
inline constexpr auto k1_gfx1250_gridbased_kk_row0_hhs = gfx1250_256x128_request(
    "k1-gfx1250-gridbased-kk-256x128-hhs", 80,
    {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}, kernel::cd_format::f16);
inline constexpr std::array k1_gfx1250_grid_requests{
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-kn-hss", k1_gfx1250_gridbased_kn_hss_solution, {}, kernel::cd_format::f32),
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-kn-hhs", k1_gfx1250_gridbased_kn_hhs_solution, {}, kernel::cd_format::f16),
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-kk-hss", k1_gfx1250_gridbased_kk_hss_solution,
        {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}, kernel::cd_format::f32, true),
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-kk-hhs", k1_gfx1250_gridbased_kk_hhs_solution,
        {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}, kernel::cd_format::f16),
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-mk-hss", k1_gfx1250_gridbased_mk_hss_solution,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}, kernel::cd_format::f32),
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-mk-hhs", k1_gfx1250_gridbased_mk_hhs_solution,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}, kernel::cd_format::f16),
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-mn-hss", k1_gfx1250_gridbased_mn_hss_solution,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}, kernel::cd_format::f32),
    k1_gfx1250_grid_request("k1-gfx1250-gridbased-mn-hhs", k1_gfx1250_gridbased_mn_hhs_solution,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}, kernel::cd_format::f16),
    k1_gfx1250_gridbased_kn_row0_hss,
    k1_gfx1250_gridbased_mn_row0_hss,
    k1_gfx1250_gridbased_mk_row0_hss,
    k1_gfx1250_gridbased_kk_row0_hss,
    k1_gfx1250_gridbased_kn_row0_hhs,
    k1_gfx1250_gridbased_mk_row0_hhs,
    k1_gfx1250_gridbased_mn_row0_hhs,
    k1_gfx1250_gridbased_kk_row0_hhs,
};

static_assert(k1_launch_argument_layout.slots.size()==29);
static_assert(k1_launch_argument_layout.payload_bytes==140);
static_assert(k1_launch_argument_layout.segment_bytes==144);

}
