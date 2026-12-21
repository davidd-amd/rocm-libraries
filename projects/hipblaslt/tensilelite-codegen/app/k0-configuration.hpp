// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"
#include "k0-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr kernel::configuration k0_configuration{
    {32,32},32,{32,8,1},{16,16,16},256,k0_launch_argument_layout};
inline constexpr kernel::request k0_request{kernel::target::gfx950,0,k0_configuration};
inline constexpr auto k0_hss_alpha_beta_layout =
    alpha_beta_launch_layout(codegen::Value::F16Pointer, codegen::Value::F16Pointer, codegen::Value::F32Pointer);
inline constexpr auto k0_hhs_alpha_beta_layout =
    alpha_beta_launch_layout(codegen::Value::F16Pointer, codegen::Value::F16Pointer, codegen::Value::F16Pointer);
inline constexpr auto k0_bbs_alpha_beta_layout =
    alpha_beta_launch_layout(codegen::Value::BF16Pointer, codegen::Value::BF16Pointer, codegen::Value::BF16Pointer);

constexpr codegen::layout_view k0_compact_split_layout(kernel::ab_format ab) {
    return ab == kernel::ab_format::f16 ? k0_hhs_alpha_beta_layout : k0_bbs_alpha_beta_layout;
}

inline constexpr unsigned gfx90a_mfma_32x32x8_solution_base = 1101;
inline constexpr std::array gfx90a_mfma_32x32x8_shapes{
    std::array{64u, 128u, 64u},
    std::array{128u, 128u, 32u},
    std::array{256u, 128u, 32u},
};

inline constexpr auto gfx90a_mfma_32x32x8_configs = [] {
    std::array<kernel::configuration, gfx90a_mfma_32x32x8_shapes.size() * 2> configurations{};
    for (unsigned i = 0; i < gfx90a_mfma_32x32x8_shapes.size(); ++i) {
        const auto [m, n, depth] = gfx90a_mfma_32x32x8_shapes[i];
        auto config = k0_configuration;
        config.macro_tile = {m, n};
        config.depth_u = depth;
        config.workgroup = {64, 4, 1};
        config.mfma = {32, 32, 8};
        config.wave_fragments = {m / (2 * config.mfma[0]), n / (2 * config.mfma[1])};
        config.operands = {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
        config.prefetch_global_read = kernel::global_read_prefetch::two_blocks_ahead;
        config.launch_layout = k0_hss_alpha_beta_layout;
        config.epilogue = kernel::epilogue_fields::alpha_beta;
        configurations[i * 2] = config;
        config.cd = kernel::cd_format::f16;
        config.launch_layout = k0_hhs_alpha_beta_layout;
        configurations[i * 2 + 1] = config;
    }
    return configurations;
}();

constexpr const kernel::configuration* gfx90a_mfma_32x32x8_config(unsigned solution_index) {
    const auto offset = solution_index - gfx90a_mfma_32x32x8_solution_base;
    return offset < gfx90a_mfma_32x32x8_configs.size() ? &gfx90a_mfma_32x32x8_configs[offset] : nullptr;
}

constexpr std::optional<kernel::request> gfx90a_mfma_32x32x8_request(unsigned m, unsigned n,
                                                                     kernel::cd_format cd,
                                                                     bool allow_scratch = false) {
    if (m == 256 && !allow_scratch)
        return std::nullopt;
    for (unsigned i = 0; i < gfx90a_mfma_32x32x8_configs.size(); ++i) {
        const auto& config = gfx90a_mfma_32x32x8_configs[i];
        if (config.macro_tile == std::array{m, n} && config.cd == cd)
            return kernel::request{kernel::target::gfx90a, gfx90a_mfma_32x32x8_solution_base + i, config};
    }
    return std::nullopt;
}
static_assert(k0_hss_alpha_beta_layout.segment_bytes == 136 && k0_hhs_alpha_beta_layout.segment_bytes == 136);
static_assert(k0_hss_alpha_beta_layout.slots.size() == 26);
static_assert(k0_bbs_alpha_beta_layout.segment_bytes == 136 && k0_bbs_alpha_beta_layout.slots.size() == 26);

inline constexpr auto k0_preshuffled_configuration = [] {
    auto config = k0_configuration;
    config.macro_tile = {32, 16};
    config.workgroup = {32, 4, 1};
    config.max_workgroup_size = 128;
    config.depth_u = 64;
    config.prefetch_global_read = kernel::global_read_prefetch::two_blocks_ahead;
    config.operands = {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction,
                       kernel::storage_order::col16_4r8};
    return config;
}();
inline constexpr kernel::request k0_preshuffled_request{
    kernel::target::gfx942, 1001, k0_preshuffled_configuration};

constexpr kernel::configuration k0_fp8_configuration(bool fp8_a, kernel::epilogue_fields epilogue) {
    auto config = k0_configuration;
    config.macro_tile = {32, 16};
    config.workgroup = {32, 4, 1};
    config.max_workgroup_size = 128;
    config.depth_u = 64;
    config.prefetch_global_read = kernel::global_read_prefetch::two_blocks_ahead;
    config.cd = kernel::cd_format::f16;
    config.operands = {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
    config.operands.encodings[fp8_a ? 0 : 1] = kernel::operand_encoding::fp8_fnuz;
    config.epilogue = epilogue;
    if (epilogue == kernel::epilogue_fields::scalar_ab)
        config.launch_layout = fp8_a ? k0_scaled_fp8_a_layout : k0_scaled_fp8_b_layout;
    else
        config.launch_layout = fp8_a ? k0_fp8_a_layout : k0_fp8_b_layout;
    return config;
}

constexpr kernel::configuration k0_fp8_64x16_configuration(kernel::epilogue_fields epilogue) {
    auto config = k0_fp8_configuration(false, epilogue);
    config.macro_tile = {64, 16};
    config.workgroup = {64, 4, 1};
    config.max_workgroup_size = 256;
    config.depth_u = 128;
    return config;
}

inline constexpr std::array k0_fp8_configurations{
    k0_fp8_configuration(true, kernel::epilogue_fields::alpha_beta),
    k0_fp8_configuration(false, kernel::epilogue_fields::alpha_beta),
    k0_fp8_configuration(true, kernel::epilogue_fields::scalar_ab),
    k0_fp8_configuration(false, kernel::epilogue_fields::scalar_ab),
    k0_fp8_64x16_configuration(kernel::epilogue_fields::alpha_beta),
    k0_fp8_64x16_configuration(kernel::epilogue_fields::scalar_ab)};
inline constexpr unsigned k0_fp8_base = 1002;
inline constexpr kernel::request k0_fp8_a_request{
    kernel::target::gfx942, k0_fp8_base, k0_fp8_configurations[0]};
inline constexpr kernel::request k0_fp8_b_request{
    kernel::target::gfx942, k0_fp8_base + 1, k0_fp8_configurations[1]};
inline constexpr kernel::request k0_scaled_fp8_a_request{
    kernel::target::gfx942, k0_fp8_base + 2, k0_fp8_configurations[2]};
inline constexpr kernel::request k0_scaled_fp8_b_request{
    kernel::target::gfx942, k0_fp8_base + 3, k0_fp8_configurations[3]};
inline constexpr kernel::request k0_fp8_64x16_b_request{
    kernel::target::gfx942, k0_fp8_base + 4, k0_fp8_configurations[4]};
inline constexpr kernel::request k0_scaled_fp8_64x16_b_request{
    kernel::target::gfx942, k0_fp8_base + 5, k0_fp8_configurations[5]};


inline constexpr kernel::configuration k0_32x64_configuration{
    {32,64},32,{32,16,1},{16,16,16},512,k0_launch_argument_layout,
    kernel::global_read_prefetch::two_blocks_ahead};
inline constexpr kernel::request k0_32x64_request{kernel::target::gfx950,1,k0_32x64_configuration};

inline constexpr auto k0_32x64_256_configuration = [] {
    auto config = k0_32x64_configuration;
    config.workgroup[1] = 8;
    config.max_workgroup_size = 256;
    config.wave_fragments = {1, 2};
    return config;
}();
inline constexpr kernel::request k0_32x64_256_request{kernel::target::gfx950,2,k0_32x64_256_configuration};

inline constexpr auto k0_32x64_256_mfma32_configuration = [] {
    auto config = k0_32x64_256_configuration;
    config.mfma[2] = 32;
    return config;
}();
inline constexpr kernel::request k0_32x64_256_mfma32_request{
    kernel::target::gfx950,3,k0_32x64_256_mfma32_configuration};

inline constexpr auto k0_hhs_argument_layout =
    k0_argument_layout(codegen::Value::F16Pointer, codegen::Value::F16Pointer);
inline constexpr auto k0_bbs_argument_layout =
    k0_argument_layout(codegen::Value::BF16Pointer, codegen::Value::BF16Pointer);

constexpr codegen::layout_view k0_narrow_split_layout(kernel::ab_format ab) {
    return ab == kernel::ab_format::f16 ? k0_hhs_argument_layout : k0_bbs_argument_layout;
}

static_assert(same_gemm_packet_shape(k0_launch_argument_layout, k0_hhs_argument_layout));
static_assert(same_gemm_packet_shape(k0_launch_argument_layout, k0_bbs_argument_layout));

constexpr bool supports_k0_depth64(unsigned solution_index) {
    return solution_index == k0_request.solution_index
        || solution_index == k0_32x64_256_mfma32_request.solution_index;
}

inline constexpr unsigned k0_gfx942_mfma16_solution_base = 128;
inline constexpr unsigned k0_gfx942_hhs_64x32_depth128_solution = k0_gfx942_mfma16_solution_base + 17;
inline constexpr unsigned k0_gfx942_hhs_32x64_depth128_solution = k0_gfx942_mfma16_solution_base + 18;

constexpr bool is_gfx942_hhs_depth128_solution(unsigned index) {
    return index == k0_gfx942_hhs_64x32_depth128_solution || index == k0_gfx942_hhs_32x64_depth128_solution;
}
inline constexpr auto k0_gfx942_mfma16_configurations = [] {
    const auto make = [](unsigned m, unsigned n, unsigned depth) {
        auto config = k0_configuration;
        config.macro_tile = {32 * m, 32 * n};
        config.depth_u = depth;
        config.wave_fragments = {m, n};
        config.prefetch_global_read = kernel::global_read_prefetch::two_blocks_ahead;
        return config;
    };
    std::array<kernel::configuration, 19> configs{};
    for (unsigned m = 1; m <= 4; ++m)
        for (unsigned n = 1; n <= 4; ++n)
            configs[(m - 1) * 4 + n - 1] = make(m, n, 64);
    configs[16] = make(2, 2, 128);
    auto hhs = make(2, 1, 128);
    hhs.operands.b = kernel::contiguous_axis::reduction;
    hhs.cd = kernel::cd_format::f16;
    configs[k0_gfx942_hhs_64x32_depth128_solution - k0_gfx942_mfma16_solution_base] = hhs;
    hhs.macro_tile = {32, 64};
    hhs.workgroup = {16, 16, 1};
    configs[k0_gfx942_hhs_32x64_depth128_solution - k0_gfx942_mfma16_solution_base] = hhs;
    return configs;
}();

constexpr bool is_k0_gfx942_mfma16_solution(unsigned index) {
    return index >= k0_gfx942_mfma16_solution_base &&
        index - k0_gfx942_mfma16_solution_base < k0_gfx942_mfma16_configurations.size();
}

constexpr std::optional<kernel::request> k0_gfx942_mfma16_request(unsigned rows, unsigned columns,
                                                               unsigned depth) {
    for (unsigned index = 0; index < k0_gfx942_mfma16_configurations.size(); ++index) {
        const auto& config = k0_gfx942_mfma16_configurations[index];
        if (config.macro_tile == std::array{rows, columns} && config.depth_u == depth)
            return kernel::request{kernel::target::gfx942, k0_gfx942_mfma16_solution_base + index, config};
    }
    return std::nullopt;
}

inline constexpr auto k0_64x32_256_mfma32_configuration = [] {
    auto config = k0_32x64_256_mfma32_configuration;
    config.macro_tile = {64, 32};
    config.wave_fragments = {2, 1};
    return config;
}();
inline constexpr kernel::request k0_64x32_256_mfma32_request{
    kernel::target::gfx950,4,k0_64x32_256_mfma32_configuration};

inline constexpr auto k0_64x64_256_mfma32_configuration = [] {
    auto config = k0_32x64_256_mfma32_configuration;
    config.macro_tile = {64, 64};
    config.wave_fragments = {2, 2};
    return config;
}();
inline constexpr kernel::request k0_64x64_256_mfma32_request{
    kernel::target::gfx950,5,k0_64x64_256_mfma32_configuration};

constexpr auto mfma32_configuration(std::array<unsigned, 2> tile, unsigned workitems,
                                    kernel::fragment_grid wave_fragments) {
    auto config = k0_32x64_256_mfma32_configuration;
    config.macro_tile = tile;
    config.workgroup[1] = workitems / config.workgroup[0];
    config.max_workgroup_size = workitems;
    config.wave_fragments = wave_fragments;
    return config;
}

inline constexpr unsigned k0_origami_solution_base = 32;

constexpr bool valid_k0_origami_tile(unsigned rows, unsigned columns) {
    return rows % 32 == 0 && columns % 32 == 0
        && kernel::fragment_grid{rows / 32, columns / 32}.fits(kernel::fragment_grid::mfma32_axis_limit);
}

inline constexpr unsigned k0_origami_configuration_count = [] {
    unsigned count = 0;
    for (unsigned m = 1; m <= kernel::fragment_grid::mfma32_axis_limit; ++m)
        for (unsigned n = 1; n <= kernel::fragment_grid::mfma32_axis_limit; ++n)
            count += valid_k0_origami_tile(32 * m, 32 * n);
    return count;
}();

inline constexpr auto k0_origami_mfma32_configurations = [] {
    std::array<kernel::configuration, k0_origami_configuration_count> configs{};
    unsigned index = 0;
    for (unsigned m = 1; m <= 4; ++m)
        for (unsigned n = 1; n <= 4; ++n)
            configs[index++] = mfma32_configuration({32 * m, 32 * n}, 256, {m, n});
    for (unsigned m = 1; m <= kernel::fragment_grid::mfma32_axis_limit; ++m)
        for (unsigned n = 1; n <= kernel::fragment_grid::mfma32_axis_limit; ++n)
            if ((m > 4 || n > 4) && valid_k0_origami_tile(32 * m, 32 * n))
                configs[index++] = mfma32_configuration({32 * m, 32 * n}, 256, {m, n});
    return configs;
}();

static_assert(k0_origami_mfma32_configurations.size() == 34);

constexpr std::optional<kernel::request> k0_origami_request(unsigned rows, unsigned columns) {
    const std::array tile{rows, columns};
    for (unsigned index = 0; index < k0_origami_mfma32_configurations.size(); ++index) {
        const auto& config = k0_origami_mfma32_configurations[index];
        if (config.macro_tile == tile)
            return kernel::request{kernel::target::gfx950, k0_origami_solution_base + index, config};
    }
    return std::nullopt;
}

inline constexpr auto k0_128x64_512_mfma32_configuration = mfma32_configuration(
    {128, 64}, 512, {2, 2});
inline constexpr kernel::request k0_128x64_512_mfma32_request{
    kernel::target::gfx950,6,k0_128x64_512_mfma32_configuration};

inline constexpr auto k0_stream_k_whole_tiles_configuration = [] {
    auto config = mfma32_configuration({160,32}, 256, {5,1});
    config.launch_layout = stream_k_launch_argument_layout;
    config.schedule = kernel::tile_schedule::stream_k_static;
    return config;
}();
inline constexpr kernel::request k0_stream_k_whole_tiles_request{
    kernel::target::gfx950,80,k0_stream_k_whole_tiles_configuration};
inline constexpr auto k0_stream_k_persistent_configuration = [] {
    auto config = k0_stream_k_whole_tiles_configuration;
    config.schedule = kernel::tile_schedule::stream_k_persistent;
    return config;
}();
inline constexpr kernel::request k0_stream_k_persistent_request{
    kernel::target::gfx950,81,k0_stream_k_persistent_configuration};
inline constexpr auto k0_stream_k_tree_pair_configuration = [] {
    auto config = k0_stream_k_whole_tiles_configuration;
    config.schedule = kernel::tile_schedule::stream_k_tree_pair;
    return config;
}();
inline constexpr kernel::request k0_stream_k_tree_pair_request{
    kernel::target::gfx950,82,k0_stream_k_tree_pair_configuration};
inline constexpr auto k0_stream_k_dynamic_configuration = [] {
    auto config = k0_stream_k_whole_tiles_configuration;
    config.schedule = kernel::tile_schedule::stream_k_dynamic;
    return config;
}();
inline constexpr kernel::request k0_stream_k_dynamic_request{
    kernel::target::gfx950,83,k0_stream_k_dynamic_configuration};
inline constexpr auto k0_stream_k_dynamic_pair_configuration = [] {
    auto config = k0_stream_k_whole_tiles_configuration;
    config.schedule = kernel::tile_schedule::stream_k_dynamic_pair;
    return config;
}();
inline constexpr kernel::request k0_stream_k_dynamic_pair_request{
    kernel::target::gfx950,84,k0_stream_k_dynamic_pair_configuration};
constexpr kernel::configuration stream_k_split_configuration(kernel::stream_k_part_count parts) {
    auto config = k0_stream_k_whole_tiles_configuration;
    config.schedule = kernel::tile_schedule::stream_k_dynamic_split;
    config.stream_k_parts = parts;
    return config;
}
inline constexpr auto k0_stream_k_dynamic_split2_configuration =
    stream_k_split_configuration(kernel::stream_k_part_count::two);
inline constexpr kernel::request k0_stream_k_dynamic_split2_request{
    kernel::target::gfx950,85,k0_stream_k_dynamic_split2_configuration};
constexpr kernel::configuration stream_k_mixed_tail(kernel::configuration config) {
    config.schedule = kernel::tile_schedule::stream_k_dynamic_mixed;
    return config;
}
inline constexpr auto k0_stream_k_dynamic_mixed_configuration =
    stream_k_mixed_tail(k0_stream_k_whole_tiles_configuration);
inline constexpr kernel::request k0_stream_k_dynamic_mixed_request{
    kernel::target::gfx950,86,k0_stream_k_dynamic_mixed_configuration};
inline constexpr auto k0_stream_k_dynamic_split3_configuration =
    stream_k_split_configuration(kernel::stream_k_part_count::three);
inline constexpr kernel::request k0_stream_k_dynamic_split3_request{
    kernel::target::gfx950,87,k0_stream_k_dynamic_split3_configuration};
inline constexpr auto k0_stream_k_dynamic_split3_depth64_configuration = [] {
    auto config = k0_stream_k_dynamic_split3_configuration;
    config.depth_u = 64;
    return config;
}();
inline constexpr kernel::request k0_stream_k_dynamic_split3_depth64_request{
    kernel::target::gfx950,88,k0_stream_k_dynamic_split3_depth64_configuration};

constexpr kernel::configuration stream_k_depth128(kernel::configuration config) {
    config.depth_u = 128;
    config.lds_staging = kernel::lds_staging_geometry{32, 1};
    return config;
}
inline constexpr auto k0_stream_k_dynamic_split2_depth128_configuration =
    stream_k_depth128(k0_stream_k_dynamic_split2_configuration);
inline constexpr auto k0_stream_k_dynamic_split3_depth128_configuration =
    stream_k_depth128(k0_stream_k_dynamic_split3_configuration);
static_assert(k0_stream_k_dynamic_split2_depth128_configuration.depth_u %
    k0_stream_k_dynamic_split2_depth128_configuration.lds_staging->block_depth == 0);
static_assert(k0_stream_k_dynamic_split2_depth128_configuration.lds_staging->block_depth ==
    k0_stream_k_dynamic_split2_depth128_configuration.mfma[2]);
inline constexpr kernel::request k0_stream_k_dynamic_split2_depth128_request{
    kernel::target::gfx950,89,k0_stream_k_dynamic_split2_depth128_configuration};
inline constexpr kernel::request k0_stream_k_dynamic_split3_depth128_request{
    kernel::target::gfx950,90,k0_stream_k_dynamic_split3_depth128_configuration};
inline constexpr auto k0_stream_k_dynamic_split4_depth128_configuration =
    stream_k_depth128(stream_k_split_configuration(kernel::stream_k_part_count::four));
inline constexpr kernel::request k0_stream_k_dynamic_split4_depth128_request{
    kernel::target::gfx950,91,k0_stream_k_dynamic_split4_depth128_configuration};
inline constexpr auto k0_stream_k_split4_b_k_configuration = [] {
    auto config = k0_stream_k_dynamic_split4_depth128_configuration;
    config.operands.b = kernel::contiguous_axis::reduction;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_b_k_request{
    kernel::target::gfx950,103,k0_stream_k_split4_b_k_configuration};
inline constexpr auto k0_stream_k_split4_a_free_b_k_configuration = [] {
    auto config = k0_stream_k_split4_b_k_configuration;
    config.operands.a = kernel::contiguous_axis::free;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_a_free_b_k_request{
    kernel::target::gfx950,104,k0_stream_k_split4_a_free_b_k_configuration};

constexpr kernel::configuration stream_k_split4_shape(
    unsigned rows, kernel::stream_k_workspace_packing packing = kernel::stream_k_workspace_packing::scalar) {
    auto config = k0_stream_k_dynamic_split4_depth128_configuration;
    config.macro_tile[0] = rows;
    config.wave_fragments.rows = rows / 32;
    config.workspace_packing = packing;
    return config;
}
inline constexpr auto k0_stream_k_split4_32x64_hss_configuration = [] {
    auto config = stream_k_split4_shape(32);
    config.macro_tile[1] = 64;
    config.wave_fragments.columns = 2;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_32x64_hss_request{
    kernel::target::gfx950,129,k0_stream_k_split4_32x64_hss_configuration};
inline constexpr auto k0_stream_k_split4_96x32_configuration = stream_k_split4_shape(96);
inline constexpr auto k0_stream_k_split4_32x32_configuration = stream_k_split4_shape(32);
inline constexpr auto k0_stream_k_split4_128x32_configuration =
    stream_k_split4_shape(128, kernel::stream_k_workspace_packing::vector4);
inline constexpr auto k0_stream_k_split4_64x32_configuration =
    stream_k_split4_shape(64, kernel::stream_k_workspace_packing::vector2);
inline constexpr kernel::request k0_stream_k_split4_96x32_request{
    kernel::target::gfx950,95,k0_stream_k_split4_96x32_configuration};
inline constexpr kernel::request k0_stream_k_split4_32x32_request{
    kernel::target::gfx950,96,k0_stream_k_split4_32x32_configuration};
inline constexpr kernel::request k0_stream_k_split4_128x32_request{
    kernel::target::gfx950,97,k0_stream_k_split4_128x32_configuration};
inline constexpr kernel::request k0_stream_k_split4_64x32_request{
    kernel::target::gfx950,98,k0_stream_k_split4_64x32_configuration};
constexpr auto stream_k_bf16_inputs(kernel::configuration config) {
    config.ab = kernel::ab_format::bf16;
    config.launch_layout = stream_k_bf16_launch_argument_layout;
    return config;
}
struct named_stream_k_request {
    std::string_view name;
    kernel::request request;
};

constexpr named_stream_k_request stream_k_bbs_32x32(std::string_view name, unsigned id,
                                                        kernel::operand_layout operands, bool mixed) {
    auto config = stream_k_bf16_inputs(k0_stream_k_split4_32x32_configuration);
    config.cd = kernel::cd_format::bf16;
    config.enable_bf16_bias = true;
    config.launch_layout = stream_k_bbs_launch_argument_layout;
    config.operands = operands;
    return {name, {kernel::target::gfx950, id, mixed ? stream_k_mixed_tail(config) : config}};
}

inline constexpr std::array k0_stream_k_bbs_requests{
    stream_k_bbs_32x32("k0-32x32-sk5-split4-depth128-bbs-kn", 130, {}, false),
    stream_k_bbs_32x32("k0-32x32-sk5-mixed-split4-depth128-bbs-kn", 131, {}, true),
    stream_k_bbs_32x32("k0-32x32-sk5-split4-depth128-bbs-kk", 132,
        {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}, false),
    stream_k_bbs_32x32("k0-32x32-sk5-mixed-split4-depth128-bbs-kk", 133,
        {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}, true),
    stream_k_bbs_32x32("k0-32x32-sk5-split4-depth128-bbs-mk", 134,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}, false),
    stream_k_bbs_32x32("k0-32x32-sk5-mixed-split4-depth128-bbs-mk", 135,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}, true),
    stream_k_bbs_32x32("k0-32x32-sk5-split4-depth128-bbs-mn", 136,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}, false),
    stream_k_bbs_32x32("k0-32x32-sk5-mixed-split4-depth128-bbs-mn", 137,
        {kernel::contiguous_axis::free, kernel::contiguous_axis::free}, true),
};

constexpr const named_stream_k_request* find_stream_k_bbs_request(unsigned solution_index) {
    for (const auto& profile : k0_stream_k_bbs_requests)
        if (profile.request.solution_index == solution_index)
            return &profile;
    return nullptr;
}

constexpr named_stream_k_request stream_k_fp32_n64(std::string_view name, unsigned id,
                                                   kernel::ab_format ab, kernel::operand_layout operands) {
    auto config = k0_stream_k_split4_32x64_hss_configuration;
    if (ab == kernel::ab_format::bf16)
        config = stream_k_bf16_inputs(config);
    config.operands = operands;
    return {name, {kernel::target::gfx950, id, config}};
}

constexpr auto stream_k_hhs_output(kernel::configuration config) {
    config.cd = kernel::cd_format::f16;
    config.launch_layout = stream_k_hhs_launch_argument_layout;
    return config;
}

constexpr named_stream_k_request stream_k_hhs_packed_n64(std::string_view name, unsigned id,
                                                          kernel::operand_layout operands,
                                                          kernel::fragment_grid fragments) {
    auto config = stream_k_hhs_output(k0_stream_k_split4_32x64_hss_configuration);
    config.operands = operands;
    config.wave_fragments = fragments;
    config.workgroup = {32 / fragments.rows, 8 * fragments.rows, 1};
    config.workspace_packing = kernel::stream_k_workspace_packing::vector4;
    return {name, {kernel::target::gfx950, id, config}};
}

inline constexpr std::array k0_stream_k_n64_requests{
    named_stream_k_request{"k0-32x64-sk5-split4-depth128-hss-kn", k0_stream_k_split4_32x64_hss_request},
    stream_k_fp32_n64("k0-32x64-sk5-split4-depth128-hss-kk", 140, kernel::ab_format::f16,
                      {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}),
    stream_k_fp32_n64("k0-32x64-sk5-split4-depth128-hss-mk", 141, kernel::ab_format::f16,
                      {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    stream_k_fp32_n64("k0-32x64-sk5-split4-depth128-hss-mn", 142, kernel::ab_format::f16,
                      {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    stream_k_fp32_n64("k0-32x64-sk5-split4-depth128-bss-kn", 143, kernel::ab_format::bf16,
                      {kernel::contiguous_axis::reduction, kernel::contiguous_axis::free}),
    stream_k_fp32_n64("k0-32x64-sk5-split4-depth128-bss-kk", 144, kernel::ab_format::bf16,
                      {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}),
    stream_k_fp32_n64("k0-32x64-sk5-split4-depth128-bss-mk", 145, kernel::ab_format::bf16,
                      {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    stream_k_fp32_n64("k0-32x64-sk5-split4-depth128-bss-mn", 146, kernel::ab_format::bf16,
                      {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    stream_k_hhs_packed_n64("k0-32x64-sk5-split4-depth128-hhs-mn-packed-workspace", 147,
                            {kernel::contiguous_axis::free, kernel::contiguous_axis::free}, {1, 2}),
    stream_k_hhs_packed_n64("k0-32x64-sk5-split4-depth128-hhs-mk-packed-workspace", 148,
                            {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}, {2, 1}),
};

constexpr const named_stream_k_request* find_stream_k_n64_request(unsigned solution_index) {
    for (const auto& profile : k0_stream_k_n64_requests)
        if (profile.request.solution_index == solution_index)
            return &profile;
    return nullptr;
}

inline constexpr auto k0_stream_k_split4_bf16_configuration =
    stream_k_bf16_inputs(k0_stream_k_dynamic_split4_depth128_configuration);
inline constexpr auto k0_stream_k_split4_64x32_bf16_configuration =
    stream_k_bf16_inputs(k0_stream_k_split4_64x32_configuration);
inline constexpr kernel::request k0_stream_k_split4_bf16_request{
    kernel::target::gfx950,99,k0_stream_k_split4_bf16_configuration};
inline constexpr kernel::request k0_stream_k_split4_64x32_bf16_request{
    kernel::target::gfx950,102,k0_stream_k_split4_64x32_bf16_configuration};
struct stream_k_n32_request {
    std::string_view name;
    unsigned source_index;
    std::string_view source_uid;
    kernel::request request;
};

constexpr stream_k_n32_request stream_k_n32_profile(const char* name, unsigned id, unsigned source_index,
                                                   std::string_view source_uid, unsigned rows,
                                                   kernel::ab_format ab, kernel::operand_layout operands) {
    auto config = stream_k_split4_shape(rows);
    if (ab == kernel::ab_format::bf16)
        config = stream_k_bf16_inputs(config);
    config.operands = operands;
    return {name, source_index, source_uid, {kernel::target::gfx950, id, config}};
}

inline constexpr std::array k0_stream_k_n32_requests{
    stream_k_n32_profile("k0-32x32-sk5-split4-depth128-bss-kk", 122, 195, "0uR2gHsICB8R", 32,
        kernel::ab_format::bf16, {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}),
    stream_k_n32_profile("k0-32x32-sk5-split4-depth128-bss-kn", 123, 181, "0uR2gHouoP0m", 32,
        kernel::ab_format::bf16, {kernel::contiguous_axis::reduction, kernel::contiguous_axis::free}),
    stream_k_n32_profile("k0-32x32-sk5-split4-depth128-bss-mk", 124, 181, "0uR2gHlgpu48", 32,
        kernel::ab_format::bf16, {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    stream_k_n32_profile("k0-32x32-sk5-split4-depth128-bss-mn", 125, 164, "0uR2gHiw64Dy", 32,
        kernel::ab_format::bf16, {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
    stream_k_n32_profile("k0-32x32-sk5-split4-depth128-hss-kk", 126, 195, "0uR2gHvB1VIV", 32,
        kernel::ab_format::f16, {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}),
    stream_k_n32_profile("k0-32x32-sk5-split4-depth128-hss-mk", 127, 181, "0uR2gHnfKeL5", 32,
        kernel::ab_format::f16, {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction}),
    stream_k_n32_profile("k0-32x32-sk5-split4-depth128-hss-mn", 128, 164, "0uR2gHkR1xdE", 32,
        kernel::ab_format::f16, {kernel::contiguous_axis::free, kernel::contiguous_axis::free}),
};

constexpr const stream_k_n32_request* find_stream_k_n32_request(unsigned solution_index) {
    for (const auto& profile : k0_stream_k_n32_requests)
        if (profile.request.solution_index == solution_index)
            return &profile;
    return nullptr;
}

inline constexpr kernel::request k0_stream_k_split4_32x32_hhs_request{
    kernel::target::gfx950,138,stream_k_hhs_output(k0_stream_k_split4_32x32_configuration)};
inline constexpr kernel::request k0_stream_k_split4_32x64_hhs_request{
    kernel::target::gfx950,139,stream_k_hhs_output(k0_stream_k_split4_32x64_hss_configuration)};
inline constexpr auto k0_stream_k_split4_128x32_hhs_configuration =
    stream_k_hhs_output(k0_stream_k_split4_128x32_configuration);
inline constexpr kernel::request k0_stream_k_split4_128x32_hhs_request{
    kernel::target::gfx950,105,k0_stream_k_split4_128x32_hhs_configuration};
inline constexpr auto k0_stream_k_split4_128x32_hhs_vector_workspace_configuration = [] {
    auto config = k0_stream_k_split4_128x32_hhs_configuration;
    config.workspace_memory = kernel::stream_k_workspace_memory::packed_vector;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_128x32_hhs_vector_workspace_request{
    kernel::target::gfx950,106,k0_stream_k_split4_128x32_hhs_vector_workspace_configuration};
constexpr auto stream_k_quad_workspace(kernel::configuration config) {
    config.workspace_memory = kernel::stream_k_workspace_memory::packed_quad;
    return config;
}
inline constexpr auto k0_stream_k_split4_128x32_hhs_quad_workspace_configuration =
    stream_k_quad_workspace(k0_stream_k_split4_128x32_hhs_configuration);
inline constexpr auto k0_stream_k_split4_128x32_bf16_configuration =
    stream_k_bf16_inputs(k0_stream_k_split4_128x32_configuration);
inline constexpr auto k0_stream_k_split4_128x32_bf16_quad_workspace_configuration =
    stream_k_quad_workspace(k0_stream_k_split4_128x32_bf16_configuration);
inline constexpr kernel::request k0_stream_k_split4_128x32_bf16_request{
    kernel::target::gfx950,109,k0_stream_k_split4_128x32_bf16_configuration};
inline constexpr kernel::request k0_stream_k_split4_128x32_bf16_quad_workspace_request{
    kernel::target::gfx950,110,k0_stream_k_split4_128x32_bf16_quad_workspace_configuration};
inline constexpr kernel::request k0_stream_k_split4_128x32_hhs_quad_workspace_request{
    kernel::target::gfx950,107,k0_stream_k_split4_128x32_hhs_quad_workspace_configuration};
inline constexpr auto k0_stream_k_split4_128x32_hhs_wide128_quad_workspace_configuration = [] {
    auto config = k0_stream_k_split4_128x32_hhs_quad_workspace_configuration;
    config.operand_copy = kernel::lds_operand_copy::register_128;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_128x32_hhs_wide128_quad_workspace_request{
    kernel::target::gfx950,108,k0_stream_k_split4_128x32_hhs_wide128_quad_workspace_configuration};
inline constexpr auto k0_stream_k_split4_hhs_configuration =
    stream_k_hhs_output(k0_stream_k_dynamic_split4_depth128_configuration);
inline constexpr auto k0_stream_k_split4_64x32_hhs_configuration =
    stream_k_hhs_output(k0_stream_k_split4_64x32_configuration);
inline constexpr kernel::request k0_stream_k_split4_hhs_request{
    kernel::target::gfx950,100,k0_stream_k_split4_hhs_configuration};
inline constexpr kernel::request k0_stream_k_split4_64x32_hhs_request{
    kernel::target::gfx950,101,k0_stream_k_split4_64x32_hhs_configuration};

inline constexpr auto k0_stream_k_split4_wide128_configuration = [] {
    auto config = k0_stream_k_dynamic_split4_depth128_configuration;
    config.operand_copy = kernel::lds_operand_copy::register_128;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_wide128_request{
    kernel::target::gfx950,92,k0_stream_k_split4_wide128_configuration};

inline constexpr auto k0_stream_k_split4_wide128_panel64_configuration = [] {
    auto config = k0_stream_k_split4_wide128_configuration;
    config.lds_staging->block_depth = 64;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_wide128_panel64_request{
    kernel::target::gfx950,111,k0_stream_k_split4_wide128_panel64_configuration};

inline constexpr auto k0_stream_k_split4_wide128_panel64_fragment_phi_configuration = [] {
    auto config = k0_stream_k_split4_wide128_panel64_configuration;
    config.fragment_accumulator_phis = true;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_wide128_panel64_fragment_phi_request{
    kernel::target::gfx950,112,k0_stream_k_split4_wide128_panel64_fragment_phi_configuration};

inline constexpr auto k0_stream_k_split4_wide128_panel64_fragment_phi_transpose_configuration = [] {
    auto config = k0_stream_k_split4_wide128_panel64_fragment_phi_configuration;
    config.transpose_lds_b = true;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_wide128_panel64_fragment_phi_transpose_request{
    kernel::target::gfx950,113,k0_stream_k_split4_wide128_panel64_fragment_phi_transpose_configuration};

inline constexpr auto k0_stream_k_split4_bounded_global_b_configuration = [] {
    auto config = k0_stream_k_split4_wide128_panel64_fragment_phi_transpose_configuration;
    config.bounded_global_b = true;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_bounded_global_b_request{
    kernel::target::gfx950,115,k0_stream_k_split4_bounded_global_b_configuration};

inline constexpr auto k0_stream_k_split4_pad_lds_a32_configuration = [] {
    auto config = k0_stream_k_split4_bounded_global_b_configuration;
    config.lds_a_padding_bytes = 32;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_pad_lds_a32_request{
    kernel::target::gfx950,117,k0_stream_k_split4_pad_lds_a32_configuration};

inline constexpr auto k0_stream_k_split4_pad_lds_a32_pgr1_configuration = [] {
    auto config = k0_stream_k_split4_pad_lds_a32_configuration;
    config.prefetch_global_read = kernel::global_read_prefetch::next_block;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_pad_lds_a32_pgr1_request{
    kernel::target::gfx950,118,k0_stream_k_split4_pad_lds_a32_pgr1_configuration};

inline constexpr auto k0_stream_k_split4_pad_lds_a32_pgr2_rotate_configuration = [] {
    auto config = k0_stream_k_split4_pad_lds_a32_configuration;
    config.alternate_operand_registers = true;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_pad_lds_a32_pgr2_rotate_request{
    kernel::target::gfx950,119,k0_stream_k_split4_pad_lds_a32_pgr2_rotate_configuration};

inline constexpr auto k0_stream_k_split4_bounded_global_a_configuration = [] {
    auto config = k0_stream_k_split4_pad_lds_a32_pgr2_rotate_configuration;
    config.bounded_global_a = true;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_bounded_global_a_request{
    kernel::target::gfx950,120,k0_stream_k_split4_bounded_global_a_configuration};

inline constexpr auto k0_stream_k_split4_lds_a_offsets_configuration = [] {
    auto config = k0_stream_k_split4_bounded_global_a_configuration;
    config.tile_local_lds_a_offsets = true;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_lds_a_offsets_request{
    kernel::target::gfx950,121,k0_stream_k_split4_lds_a_offsets_configuration};

inline constexpr auto k0_stream_k_split4_prefetch2_configuration = [] {
    auto config = k0_stream_k_dynamic_split4_depth128_configuration;
    config.lds_staging->banks = 2;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_prefetch2_request{
    kernel::target::gfx950,93,k0_stream_k_split4_prefetch2_configuration};

inline constexpr auto k0_stream_k_split4_wide128_prefetch2_configuration = [] {
    auto config = k0_stream_k_split4_wide128_configuration;
    config.lds_staging = k0_stream_k_split4_prefetch2_configuration.lds_staging;
    return config;
}();
inline constexpr kernel::request k0_stream_k_split4_wide128_prefetch2_request{
    kernel::target::gfx950,94,k0_stream_k_split4_wide128_prefetch2_configuration};

inline constexpr auto k0_64x128_512_mfma32_configuration = mfma32_configuration(
    {64, 128}, 512, {2, 2});
inline constexpr kernel::request k0_64x128_512_mfma32_request{
    kernel::target::gfx950,7,k0_64x128_512_mfma32_configuration};

inline constexpr auto k0_128x128_512_mfma32_configuration = mfma32_configuration(
    {128, 128}, 512, {2, 4});
inline constexpr kernel::request k0_128x128_512_mfma32_request{
    kernel::target::gfx950,8,k0_128x128_512_mfma32_configuration};

inline constexpr auto k0_256x128_512_mfma32_configuration = mfma32_configuration(
    {256, 128}, 512, {4, 4});
inline constexpr kernel::request k0_256x128_512_mfma32_request{
    kernel::target::gfx950,9,k0_256x128_512_mfma32_configuration};

inline constexpr auto k0_256x256_1024_mfma32_configuration = mfma32_configuration(
    {256, 256}, 1024, {4, 4});
inline constexpr kernel::request k0_256x256_1024_mfma32_request{
    kernel::target::gfx950,10,k0_256x256_1024_mfma32_configuration};

inline constexpr auto k0_16x16_depth64_wmma32_configuration = [] {
    auto config = k0_configuration;
    config.macro_tile = {16, 16};
    config.depth_u = 64;
    config.workgroup = {16, 4, 1};
    config.max_workgroup_size = 64;
    config.prefetch_global_read = kernel::global_read_prefetch::two_blocks_ahead;
    return config;
}();
inline constexpr kernel::request k0_16x16_depth64_wmma32_request{
    kernel::target::gfx1250, 17, k0_16x16_depth64_wmma32_configuration};

inline constexpr auto k0_16x16_kk_device_alpha_configuration = [] {
    auto config = k0_16x16_depth64_wmma32_configuration;
    config.operands = {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction};
    config.epilogue = kernel::epilogue_fields::device_alpha;
    return config;
}();
inline constexpr kernel::request k0_16x16_kk_device_alpha_request{
    kernel::target::gfx1250, 49, k0_16x16_kk_device_alpha_configuration};

constexpr kernel::configuration k0_gfx1250_ordinary_256x128(
    kernel::operand_layout operands, kernel::epilogue_fields epilogue = kernel::epilogue_fields::scale_bias_activation) {
    auto config = k0_configuration;
    config.macro_tile = {256, 128};
    config.depth_u = 64;
    config.workgroup = {32, 4, 1};
    config.wave_fragments = {8, 4};
    config.operands = operands;
    config.epilogue = epilogue;
    config.prefetch_global_read = kernel::global_read_prefetch::two_blocks_ahead;
    return config;
}
inline constexpr auto k0_gfx1250_ordinary_256x128_configuration = k0_gfx1250_ordinary_256x128({});
inline constexpr auto k0_gfx1250_ordinary_256x128_mn_configuration = k0_gfx1250_ordinary_256x128(
    {kernel::contiguous_axis::free, kernel::contiguous_axis::free});
inline constexpr auto k0_gfx1250_ordinary_256x128_mk_configuration = k0_gfx1250_ordinary_256x128(
    {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction});
inline constexpr auto k0_gfx1250_ordinary_256x128_kk_configuration = k0_gfx1250_ordinary_256x128(
    {kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}, kernel::epilogue_fields::device_alpha);
inline constexpr kernel::request k0_gfx1250_ordinary_256x128_request{
    kernel::target::gfx1250, 50, k0_gfx1250_ordinary_256x128_configuration};
inline constexpr kernel::request k0_gfx1250_ordinary_256x128_dma_request{
    kernel::target::gfx1250, 51, k0_gfx1250_ordinary_256x128_configuration};
inline constexpr kernel::request k0_gfx1250_ordinary_256x128_mn_request{
    kernel::target::gfx1250, 52, k0_gfx1250_ordinary_256x128_mn_configuration};
inline constexpr kernel::request k0_gfx1250_ordinary_256x128_mk_request{
    kernel::target::gfx1250, 53, k0_gfx1250_ordinary_256x128_mk_configuration};
inline constexpr kernel::request k0_gfx1250_ordinary_256x128_kk_request{
    kernel::target::gfx1250, 54, k0_gfx1250_ordinary_256x128_kk_configuration};
inline constexpr kernel::request k0_gfx1250_ordinary_256x128_mn_dma_request{
    kernel::target::gfx1250, 55, k0_gfx1250_ordinary_256x128_mn_configuration};

constexpr bool is_k0_gfx1250_ordinary_256x128_dma(const kernel::request& selection) {
    return selection.id == kernel::configuration_id::k0 && selection.processor == kernel::target::gfx1250
        && (selection.solution_index == k0_gfx1250_ordinary_256x128_dma_request.solution_index
            || selection.solution_index == k0_gfx1250_ordinary_256x128_mn_dma_request.solution_index);
}

inline constexpr auto k0_64x32_wmma32_configuration = [] {
    auto config = k0_configuration;
    config.macro_tile = {64, 32};
    config.wave_fragments = {2, 1};
    config.prefetch_global_read = kernel::global_read_prefetch::next_block;
    return config;
}();
inline constexpr kernel::request k0_64x32_wmma32_request{
    kernel::target::gfx1250, 11, k0_64x32_wmma32_configuration};

inline constexpr auto k0_32x64_wmma32_configuration = [] {
    auto config = k0_64x32_wmma32_configuration;
    config.macro_tile = {32, 64};
    config.wave_fragments = {1, 2};
    return config;
}();
inline constexpr kernel::request k0_32x64_wmma32_request{
    kernel::target::gfx1250, 12, k0_32x64_wmma32_configuration};

inline constexpr auto k0_64x64_wmma32_configuration = [] {
    auto config = k0_64x32_wmma32_configuration;
    config.macro_tile = {64, 64};
    config.wave_fragments = {2, 2};
    return config;
}();
inline constexpr kernel::request k0_64x64_wmma32_request{
    kernel::target::gfx1250, 13, k0_64x64_wmma32_configuration};

inline constexpr auto k0_64x32_wmma32_static_pair_configuration = [] {
    auto config = k0_64x32_wmma32_configuration;
    config.depth_u = 64;
    config.launch_layout = stream_k_hhs_launch_argument_layout;
    config.prefetch_global_read = kernel::global_read_prefetch::two_blocks_ahead;
    config.operands = {kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
    config.cd = kernel::cd_format::f16;
    config.schedule = kernel::tile_schedule::stream_k_tree_pair;
    return config;
}();
inline constexpr kernel::request k0_64x32_wmma32_static_pair_request{
    kernel::target::gfx1250, 18, k0_64x32_wmma32_static_pair_configuration};

inline constexpr auto k0_64x32_wmma32_static_three_configuration = [] {
    auto config = k0_64x32_wmma32_static_pair_configuration;
    config.schedule = kernel::tile_schedule::stream_k_static_partials;
    config.static_stream_k.workgroups = 3;
    return config;
}();
inline constexpr kernel::request k0_64x32_wmma32_static_three_request{
    kernel::target::gfx1250, 19, k0_64x32_wmma32_static_three_configuration};

inline constexpr auto k0_64x32_wmma32_static_cross_tile_configuration = [] {
    auto config = k0_64x32_wmma32_static_three_configuration;
    config.static_stream_k = {.tiles = 2, .edge_rows = 97, .workgroups = 3};
    return config;
}();
inline constexpr kernel::request k0_64x32_wmma32_static_cross_tile_request{
    kernel::target::gfx1250, 20, k0_64x32_wmma32_static_cross_tile_configuration};

inline constexpr auto k0_64x32_wmma32_static_cross_tile_tails_configuration = [] {
    auto config = k0_64x32_wmma32_static_cross_tile_configuration;
    config.static_stream_k = {.tiles = 2, .tail_columns = 29, .tail_k = 209, .workgroups = 3};
    return config;
}();
inline constexpr kernel::request k0_64x32_wmma32_static_cross_tile_tails_request{
    kernel::target::gfx1250, 21, k0_64x32_wmma32_static_cross_tile_tails_configuration};

inline constexpr auto k0_64x32_wmma32_static_mixed_whole_configuration = [] {
    auto config = k0_64x32_wmma32_static_cross_tile_configuration;
    config.static_stream_k = {.tiles = 3};
    return config;
}();
inline constexpr kernel::request k0_64x32_wmma32_static_mixed_whole_request{
    kernel::target::gfx1250, 22, k0_64x32_wmma32_static_mixed_whole_configuration};

inline constexpr auto k0_32x32_wmma32_static_pair_kk_configuration = [] {
    auto config = k0_64x32_wmma32_static_pair_configuration;
    config.macro_tile = {32, 32};
    config.wave_fragments = {1, 1};
    config.operands.a = kernel::contiguous_axis::reduction;
    config.static_stream_k.workspace = kernel::wmma_workspace_layout::component_planes;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_pair_kk_request{
    kernel::target::gfx1250, 23, k0_32x32_wmma32_static_pair_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_cross_tile_kk_configuration = [] {
    auto config = k0_32x32_wmma32_static_pair_kk_configuration;
    config.schedule = kernel::tile_schedule::stream_k_static_partials;
    config.static_stream_k.workgroups = 3;
    config.static_stream_k.tiles = 2;
    config.static_stream_k.edge_rows = 49;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_cross_tile_kk_request{
    kernel::target::gfx1250, 24, k0_32x32_wmma32_static_cross_tile_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_cross_tile_tails_kk_configuration = [] {
    auto config = k0_32x32_wmma32_static_cross_tile_kk_configuration;
    config.static_stream_k = {
        .tiles = 2, .tail_columns = 29, .tail_k = 209,
        .workspace = kernel::wmma_workspace_layout::component_planes, .workgroups = 3};
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_cross_tile_tails_kk_request{
    kernel::target::gfx1250, 25, k0_32x32_wmma32_static_cross_tile_tails_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_mixed_whole_kk_configuration = [] {
    auto config = k0_32x32_wmma32_static_cross_tile_kk_configuration;
    config.static_stream_k = {
        .tiles = 3, .workspace = kernel::wmma_workspace_layout::component_planes};
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_mixed_whole_kk_request{
    kernel::target::gfx1250, 26, k0_32x32_wmma32_static_mixed_whole_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_mixed_batched_kk_configuration = [] {
    auto config = k0_32x32_wmma32_static_cross_tile_kk_configuration;
    config.static_stream_k = {
        .tiles = 4, .workspace = kernel::wmma_workspace_layout::component_planes,
        .strided_batches = 4096, .blocks_per_tile = 3, .workgroups = 3};
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_mixed_batched_kk_request{
    kernel::target::gfx1250, 27, k0_32x32_wmma32_static_mixed_batched_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_whole_batched_kk_configuration = [] {
    auto config = k0_32x32_wmma32_static_mixed_batched_kk_configuration;
    config.static_stream_k.workgroups = 2;
    config.static_stream_k.tiles = 2;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_whole_batched_kk_request{
    kernel::target::gfx1250, 28, k0_32x32_wmma32_static_whole_batched_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_grid96_batched_kk_configuration = [] {
    auto config = k0_32x32_wmma32_static_mixed_batched_kk_configuration;
    config.static_stream_k.tiles = 160;
    config.static_stream_k.workgroups = 96;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_grid96_batched_kk_request{
    kernel::target::gfx1250, 29, k0_32x32_wmma32_static_grid96_batched_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_grid4096_batched_kk_configuration = [] {
    auto config = k0_32x32_wmma32_static_whole_batched_kk_configuration;
    config.static_stream_k.tiles = config.static_stream_k.strided_batches;
    config.static_stream_k.workgroups = config.static_stream_k.tiles;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_grid4096_batched_kk_request{
    kernel::target::gfx1250, 30, k0_32x32_wmma32_static_grid4096_batched_kk_configuration};

constexpr auto k0_64x32_wmma32_static_row39_configuration(unsigned workgroups, bool compact_batch_strides = false) {
    auto config = k0_64x32_wmma32_static_cross_tile_configuration;
    config.static_stream_k = {.tiles = 128, .tail_columns = 24, .strided_batches = 128,
                              .blocks_per_tile = 3, .workgroups = workgroups,
                              .compact_batch_strides = compact_batch_strides};
    return config;
}
inline constexpr kernel::request k0_64x32_wmma32_static_row39_grid85_padded_request{
    kernel::target::gfx1250, 42, k0_64x32_wmma32_static_row39_configuration(85)};
inline constexpr kernel::request k0_64x32_wmma32_static_row39_grid128_padded_request{
    kernel::target::gfx1250, 43, k0_64x32_wmma32_static_row39_configuration(128)};
inline constexpr kernel::request k0_64x32_wmma32_static_row39_grid85_compact_request{
    kernel::target::gfx1250, 44, k0_64x32_wmma32_static_row39_configuration(85, true)};
inline constexpr kernel::request k0_64x32_wmma32_static_row39_grid128_compact_request{
    kernel::target::gfx1250, 45, k0_64x32_wmma32_static_row39_configuration(128, true)};

constexpr auto k0_static_parallel_configuration(unsigned blocks, unsigned splits,
                                                 kernel::static_stream_k_divider divider,
                                                 std::array<unsigned, 2> tile_grid = {1, 1}) {
    auto config = k0_32x32_wmma32_static_pair_kk_configuration;
    config.schedule = kernel::tile_schedule::stream_k_static_parallel;
    config.static_stream_k.blocks_per_tile = blocks;
    config.static_stream_k.tiles = tile_grid[0] * tile_grid[1];
    config.static_stream_k.tile_columns = tile_grid[1];
    config.static_stream_k.workgroups = config.static_stream_k.tiles * splits;
    config.static_stream_k.packet_divider = divider;
    return config;
}

inline constexpr auto k0_32x32_wmma32_static_parallel_kk_configuration =
    k0_static_parallel_configuration(64, 8, {0x04000000u, 0});
inline constexpr kernel::request k0_32x32_wmma32_static_parallel_kk_request{
    kernel::target::gfx1250, 31, k0_32x32_wmma32_static_parallel_kk_configuration};
inline constexpr auto k0_32x32_wmma32_static_parallel12_kk_configuration =
    k0_static_parallel_configuration(96, 12, {0xaaaaaaabu, 6});
inline constexpr kernel::request k0_32x32_wmma32_static_parallel12_kk_request{
    kernel::target::gfx1250, 32, k0_32x32_wmma32_static_parallel12_kk_configuration};
inline constexpr auto k0_32x32_wmma32_static_parallel16_kk_configuration =
    k0_static_parallel_configuration(128, 16, {0x02000000u, 0});
inline constexpr kernel::request k0_32x32_wmma32_static_parallel16_kk_request{
    kernel::target::gfx1250, 33, k0_32x32_wmma32_static_parallel16_kk_configuration};

inline constexpr auto k0_64x64_wmma32_static_parallel_kk_configuration =
    k0_static_parallel_configuration(64, 8, {0x04000000u, 0}, {2, 2});
inline constexpr kernel::request k0_64x64_wmma32_static_parallel_kk_request{
    kernel::target::gfx1250, 34, k0_64x64_wmma32_static_parallel_kk_configuration};

inline constexpr auto k0_96x32_wmma32_static_parallel_kk_configuration =
    k0_static_parallel_configuration(64, 8, {0x04000000u, 0}, {3, 1});
inline constexpr kernel::request k0_96x32_wmma32_static_parallel_kk_request{
    kernel::target::gfx1250, 35, k0_96x32_wmma32_static_parallel_kk_configuration};

inline constexpr auto k0_32x63_wmma32_static_parallel_kk_configuration = [] {
    auto config = k0_static_parallel_configuration(64, 8, {0x04000000u, 0}, {1, 2});
    config.static_stream_k.tail_columns = 63;
    return config;
}();
inline constexpr kernel::request k0_32x63_wmma32_static_parallel_kk_request{
    kernel::target::gfx1250, 36, k0_32x63_wmma32_static_parallel_kk_configuration};

inline constexpr auto k0_63x33_wmma32_static_parallel_kk_configuration = [] {
    auto config = k0_static_parallel_configuration(64, 8, {0x04000000u, 0}, {2, 2});
    config.static_stream_k.edge_rows = 63;
    config.static_stream_k.tail_columns = 33;
    return config;
}();
inline constexpr kernel::request k0_63x33_wmma32_static_parallel_kk_request{
    kernel::target::gfx1250, 37, k0_63x33_wmma32_static_parallel_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_parallel_k4097_kk_configuration = [] {
    auto config = k0_static_parallel_configuration(65, 8, {0xfc0fc0fdu, 6});
    config.static_stream_k.tail_k = 4097;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_parallel_k4097_kk_request{
    kernel::target::gfx1250, 38, k0_32x32_wmma32_static_parallel_k4097_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_parallel12_k6145_kk_configuration = [] {
    auto config = k0_static_parallel_configuration(97, 12, {0x51d07eafu, 0x80000007u});
    config.static_stream_k.tail_k = 6145;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_parallel12_k6145_kk_request{
    kernel::target::gfx1250, 39, k0_32x32_wmma32_static_parallel12_k6145_kk_configuration};

inline constexpr auto k0_32x32_wmma32_static_parallel16_k8193_kk_configuration = [] {
    auto config = k0_static_parallel_configuration(129, 16, {0x0fe03f81u, 3});
    config.static_stream_k.tail_k = 8193;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_parallel16_k8193_kk_request{
    kernel::target::gfx1250, 40, k0_32x32_wmma32_static_parallel16_k8193_kk_configuration};
inline constexpr auto k0_32x32_wmma32_static_parallel17_k8641_kk_configuration = [] {
    auto config = k0_static_parallel_configuration(136, 17, {0xf0f0f0f1u, 7});
    config.static_stream_k.tail_k = 8641;
    return config;
}();
inline constexpr kernel::request k0_32x32_wmma32_static_parallel17_k8641_kk_request{
    kernel::target::gfx1250, 41, k0_32x32_wmma32_static_parallel17_k8641_kk_configuration};

constexpr auto k0_32x146_wmma32_static_row641_configuration(bool parallel) {
    auto config = k0_static_parallel_configuration(161, 19, {0xcb8727c1u, 7}, {1, 5});
    config.static_stream_k.tail_columns = 146;
    config.static_stream_k.tail_k = 10243;
    if (!parallel) {
        config.schedule = kernel::tile_schedule::stream_k_static_partials;
        config.static_stream_k.workgroups = config.static_stream_k.tiles;
    }
    return config;
}
inline constexpr kernel::request k0_32x146_wmma32_static_row641_grid95_request{
    kernel::target::gfx1250, 46, k0_32x146_wmma32_static_row641_configuration(true)};
inline constexpr kernel::request k0_32x146_wmma32_static_row641_grid5_request{
    kernel::target::gfx1250, 47, k0_32x146_wmma32_static_row641_configuration(false)};

inline constexpr auto k0_128x24_wmma32_static_row30_configuration = [] {
    auto config = k0_64x32_wmma32_static_row39_configuration(256, true);
    auto& extent = config.static_stream_k;
    extent.tile_rows_per_batch = 2;
    extent.tiles = extent.strided_batches * extent.tile_rows_per_batch;
    extent.blocks_per_tile = 1;
    extent.packet_divider = kernel::static_stream_k_divider{0, 0x80000000u};
    return config;
}();
inline constexpr kernel::request k0_128x24_wmma32_static_row30_grid256_compact_request{
    kernel::target::gfx1250, 48, k0_128x24_wmma32_static_row30_configuration};

struct named_static_grid_request {
    std::string_view name;
    const kernel::request& request;
};

inline constexpr std::array k0_gfx1250_static_requests{
    named_static_grid_request{"k0-64x32-wmma32-static-pair",
        k0_64x32_wmma32_static_pair_request},
    named_static_grid_request{"k0-32x32-wmma32-static-pair-kk",
        k0_32x32_wmma32_static_pair_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-cross-tile-kk",
        k0_32x32_wmma32_static_cross_tile_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-cross-tile-tails-kk",
        k0_32x32_wmma32_static_cross_tile_tails_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-mixed-whole-kk",
        k0_32x32_wmma32_static_mixed_whole_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-mixed-batched-kk",
        k0_32x32_wmma32_static_mixed_batched_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-whole-batched-kk",
        k0_32x32_wmma32_static_whole_batched_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-grid96-batched-kk",
        k0_32x32_wmma32_static_grid96_batched_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-grid4096-batched-kk",
        k0_32x32_wmma32_static_grid4096_batched_kk_request},
    named_static_grid_request{"k0-64x32-wmma32-static-row39-grid85-padded",
        k0_64x32_wmma32_static_row39_grid85_padded_request},
    named_static_grid_request{"k0-64x32-wmma32-static-row39-grid128-padded",
        k0_64x32_wmma32_static_row39_grid128_padded_request},
    named_static_grid_request{"k0-64x32-wmma32-static-row39-grid85-compact",
        k0_64x32_wmma32_static_row39_grid85_compact_request},
    named_static_grid_request{"k0-64x32-wmma32-static-row39-grid128-compact",
        k0_64x32_wmma32_static_row39_grid128_compact_request},
    named_static_grid_request{"k0-32x32-wmma32-static-parallel-kk",
        k0_32x32_wmma32_static_parallel_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-parallel12-kk",
        k0_32x32_wmma32_static_parallel12_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-parallel16-kk",
        k0_32x32_wmma32_static_parallel16_kk_request},
    named_static_grid_request{"k0-64x64-wmma32-static-parallel-kk",
        k0_64x64_wmma32_static_parallel_kk_request},
    named_static_grid_request{"k0-96x32-wmma32-static-parallel-kk",
        k0_96x32_wmma32_static_parallel_kk_request},
    named_static_grid_request{"k0-32x63-wmma32-static-parallel-kk",
        k0_32x63_wmma32_static_parallel_kk_request},
    named_static_grid_request{"k0-63x33-wmma32-static-parallel-kk",
        k0_63x33_wmma32_static_parallel_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-parallel-k4097-kk",
        k0_32x32_wmma32_static_parallel_k4097_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-parallel12-k6145-kk",
        k0_32x32_wmma32_static_parallel12_k6145_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-parallel16-k8193-kk",
        k0_32x32_wmma32_static_parallel16_k8193_kk_request},
    named_static_grid_request{"k0-32x32-wmma32-static-parallel17-k8641-kk",
        k0_32x32_wmma32_static_parallel17_k8641_kk_request},
    named_static_grid_request{"k0-32x146-wmma32-static-row641-grid95-kk",
        k0_32x146_wmma32_static_row641_grid95_request},
    named_static_grid_request{"k0-32x146-wmma32-static-row641-grid5-kk",
        k0_32x146_wmma32_static_row641_grid5_request},
    named_static_grid_request{"k0-128x24-wmma32-static-row30-grid256-compact",
        k0_128x24_wmma32_static_row30_grid256_compact_request},
    named_static_grid_request{"k0-64x32-wmma32-static-three",
        k0_64x32_wmma32_static_three_request},
    named_static_grid_request{"k0-64x32-wmma32-static-cross-tile",
        k0_64x32_wmma32_static_cross_tile_request},
    named_static_grid_request{"k0-64x32-wmma32-static-cross-tile-tails",
        k0_64x32_wmma32_static_cross_tile_tails_request},
    named_static_grid_request{"k0-64x32-wmma32-static-mixed-whole",
        k0_64x32_wmma32_static_mixed_whole_request},
};

constexpr bool valid_k0_wide_mfma_lds_b_padding(unsigned bytes) {
    return bytes <= 96 && bytes % 8 == 0;
}

static_assert(k0_32x64_configuration.workgroup[0] * k0_32x64_configuration.workgroup[1]
              * k0_32x64_configuration.workgroup[2] == k0_32x64_configuration.max_workgroup_size);
static_assert(k0_32x64_256_configuration.workgroup[0] * k0_32x64_256_configuration.workgroup[1]
              * k0_32x64_256_configuration.workgroup[2] == k0_32x64_256_configuration.max_workgroup_size);

constexpr std::string_view invalid_k0_configuration_field(const kernel::configuration& config) {
    return kernel::invalid_configuration_field(config,k0_configuration);
}

static_assert(invalid_k0_configuration_field(k0_configuration).empty());
static_assert(k0_configuration.workgroup[0] * k0_configuration.workgroup[1]
              * k0_configuration.workgroup[2] == k0_configuration.max_workgroup_size);
static_assert((codegen::validate_argument_layout(k0_configuration.launch_layout),true));

}
