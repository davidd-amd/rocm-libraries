// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "epilogue-inputs.hpp"
#include "k1-inputs.hpp"

#include <optional>

namespace k1_bench {

inline constexpr std::array catalog_tile{32u, 32u};
inline constexpr unsigned catalog_threads = 256;
inline constexpr unsigned writer_operand_boundary_bytes = 32;
inline constexpr std::array<std::uint32_t, 4> catalog_d_guard{0xa5a5a5a5, 0xa5a5a5a5, 0xa5a5a5a5, 0xa5a5a5a5};
inline constexpr std::size_t catalog_d_guard_bytes = sizeof(catalog_d_guard);
inline constexpr std::array grouped_activations{
    k0_bench::Activation::Relu, k0_bench::Activation::Clamp, k0_bench::Activation::None,
};
inline constexpr std::array free64_cases{
    std::span<const k0_bench::workload>(skewed_workloads),
    std::span<const k0_bench::workload>(sparse_workloads),
};

inline constexpr std::array compact_device_cases{
    std::span<const k0_bench::workload>(workloads),
    std::span<const k0_bench::workload>(aligned_workloads),
    std::span<const k0_bench::workload>(skewed_workloads),
    std::span<const k0_bench::workload>(sparse_workloads),
};

struct operand_slack {
    std::size_t prefix = 0, suffix = 0;
};

struct catalog_profile {
    tensilelite::kernel::operand_layout operands;
    bool half_cd;
    argument_packet packet;
    operand_slack writer_slack;
    std::span<const std::span<const k0_bench::workload>> cases;
    tensilelite::kernel::target architecture = tensilelite::kernel::target::gfx90a;
    std::array<unsigned, 2> tile = catalog_tile;
    unsigned threads = catalog_threads;
    unsigned wgm = 0, xcc = 0;
    bool use_epilogue = true;
    unsigned stagger_word = 0;
    bool bf16_matrices = false;

    constexpr tensilelite::codegen::k0_output_format output_format() const {
        using format = tensilelite::codegen::k0_output_format;
        if (bf16_matrices)
            return format::bf16;
        return half_cd ? format::f16 : format::f32;
    }

    constexpr std::uint32_t workgroup_word(unsigned compute_units) const {
        return wgm | (xcc << 16) | ((xcc ? compute_units : 0) << 22);
    }
};

constexpr std::optional<catalog_profile> find_free64_profile(std::string_view row, std::string_view cd)
{
    using tensilelite::kernel::contiguous_axis;
    if ((row != "86" && row != "90") || (cd != "f16" && cd != "f32"))
        return std::nullopt;
    return catalog_profile{{contiguous_axis::free,
                           row == "86" ? contiguous_axis::reduction : contiguous_axis::free},
                          cd == "f16", argument_packet::full, {writer_operand_boundary_bytes, 0}, free64_cases};
}

constexpr std::optional<catalog_profile> find_compact_profile(std::string_view cd)
{
    if (cd != "f16" && cd != "f32")
        return std::nullopt;
    constexpr auto k = tensilelite::kernel::contiguous_axis::reduction;
    return catalog_profile{{k, k}, cd == "f16", argument_packet::compact, {}, compact_device_cases};
}

inline constexpr std::array gfx90a_16x64_hhs_workloads{
    k0_bench::workload{"16x64 asymmetric WGM8 full and remainder stripe", 35, 581, 65,
                      1, 1, 3, 0, 0, -0.5f, 0.5f},
    k0_bench::workload{"16x64 longer reduction and tail", 17, 61, 195,
                      1, 5, 2, 0, 0, 0.25f, -0.5f},
    k0_bench::workload{"16x64 asymmetric batch stride", 15, 71, 63,
                      2, 2, 5, 0, 0, 0.5f, 0.25f},
};
inline constexpr std::array gfx90a_16x64_hhs_cases{
    std::span<const k0_bench::workload>(gfx90a_16x64_hhs_workloads),
};
inline constexpr catalog_profile gfx90a_16x64_hhs_compact{
    {tensilelite::kernel::contiguous_axis::reduction, tensilelite::kernel::contiguous_axis::reduction},
    true, argument_packet::compact, {}, gfx90a_16x64_hhs_cases,
    tensilelite::kernel::target::gfx90a, {16, 64}, 256, 8, 1,
};

constexpr std::optional<catalog_profile> find_gfx942_compact_profile(
    std::string_view row, std::string_view cd)
{
    if (row != "4" || (cd != "f16" && cd != "f32"))
        return std::nullopt;
    using tensilelite::kernel::contiguous_axis;
    using tensilelite::kernel::target;
    return catalog_profile{
        {contiguous_axis::free, contiguous_axis::reduction}, cd == "f16", argument_packet::compact,
        {writer_operand_boundary_bytes, writer_operand_boundary_bytes}, compact_device_cases,
        target::gfx942, {32, 32}, 256, 1, 1,
    };
}

constexpr auto make_register128_single_cases(unsigned tile, std::string_view two_batches) {
    return std::array{
        k0_bench::workload{"aligned-k32", tile, tile, 32},
        k0_bench::workload{two_batches, tile, tile, 64, 2, 0, 0, 0, 0, -0.5f},
        k0_bench::workload{"odd-a-stride", tile, tile, 64, 1, 1, 0},
        k0_bench::workload{"odd-b-stride", tile, tile, 64, 1, 0, 1},
        k0_bench::workload{"shifted-a", tile, tile, 64, 1, 0, 0, 1, 0},
        k0_bench::workload{"shifted-b", tile, tile, 64, 1, 0, 0, 0, 1},
        k0_bench::workload{"k-tail", tile, tile, 33, 1, 4, 0},
        k0_bench::workload{"m-edge", tile - 1, tile, 64},
        k0_bench::workload{"n-edge", tile, tile - 1, 64},
    };
}

constexpr k0_bench::workload aligned_register128_workload(unsigned extent) {
    return {"aligned-record", extent, extent, 64, 1, 0, 0, 0, 0, -0.5f};
}

constexpr auto make_register128_timing_cases(unsigned tile, bool a_only) {
    const auto extent = 2 * tile;
    std::array<std::array<k0_bench::workload, 80>, 2> batches{};
    batches[0].fill(aligned_register128_workload(extent));
    const k0_bench::workload odd_stride = a_only
        ? k0_bench::workload{"odd-a-stride", extent, extent, 64, 1, 1, 0, 0, 0, -0.5f}
        : k0_bench::workload{"odd-b-stride", extent, extent, 64, 1, 0, 1, 0, 0, -0.5f};
    const std::array fallback{
        odd_stride,
        k0_bench::workload{"shifted-a", extent, extent, 64, 1, 0, 0, 1, 0, -0.5f},
        k0_bench::workload{"k-tail", extent, extent, 65, 1, 4, 0, 0, 0, -0.5f},
    };
    for (std::size_t i = 0; i < batches[1].size(); ++i)
        batches[1][i] = fallback[i % fallback.size()];
    return batches;
}

struct register128_case {
    std::string_view name;
    std::span<const k0_bench::workload> workloads;
    bool time = false;
    unsigned launched_prefix_records = 0;
    bool device_alpha = false;
    bool mixed_epilogue = false;
    bool keep_zero_device_operands = false;
};

constexpr auto make_register128_cases(
    const std::array<k0_bench::workload, 9>& singles,
    const std::array<std::array<k0_bench::workload, 80>, 2>& timing) {
    std::array<register128_case, 11> cases{};
    for (std::size_t i = 0; i < singles.size(); ++i)
        cases[i] = {singles[i].name, {&singles[i], 1}};
    cases[cases.size() - 2] = {"aligned-80-records", timing[0], true};
    cases[cases.size() - 1] = {"fallback-80-records", timing[1], true};
    return cases;
}

inline unsigned register128_prefix_groups(const register128_case& fixture,
                                          std::span<const k0_bench::launch_args> inputs,
                                          const catalog_profile& profile) {
    const auto prefix = fixture.launched_prefix_records;
    if (!prefix)
        return 0;
    if (prefix >= inputs.size() || fixture.time || profile.xcc > 1)
        throw std::invalid_argument("a grouped verification prefix must omit complete untimed records");
    unsigned groups = 0;
    for (const auto& input : inputs.first(prefix)) {
        const auto count = workgroups(input, profile.tile);
        if (count > std::numeric_limits<unsigned>::max() - groups)
            throw std::invalid_argument("grouped verification prefix has too many workgroups");
        groups += count;
    }
    if (!groups)
        throw std::invalid_argument("a grouped verification prefix must dispatch work");
    return groups;
}

struct register128_experiment {
    std::string_view target;
    unsigned source_row;
    catalog_profile kernel;
    std::span<const register128_case> cases;
    unsigned replay_compute_units;
    std::string_view profile_label = "register128-profile";
};

inline constexpr std::array gfx950_release_v2_cases{
    register128_case{"edge-and-batched", workloads},
    register128_case{"aligned", aligned_workloads},
};
inline constexpr register128_experiment gfx950_release_v2{
    "gfx950", 478706,
    {{}, false, argument_packet::release_v2, {512, 512}, {},
     tensilelite::kernel::target::gfx950, {16, 16}, 64, 1, 1, false},
    gfx950_release_v2_cases, 0, "gfx950-release-v2-profile",
};
static_assert(gfx950_release_v2.kernel.workgroup_word(gfx950_release_v2.replay_compute_units) == 0x10001);

inline constexpr unsigned gfx1250_gridbased_compute_units = 96;
inline constexpr unsigned gfx1250_gridbased_stagger_word = 32;
inline constexpr std::array gfx1250_gridbased_exact{
    k0_bench::workload{"exact-1", 32, 32, 256, 1, 0, 0, 0, 0, 0.5f, 0.25f},
    k0_bench::workload{"exact-2", 32, 32, 256, 1, 0, 0, 0, 0, -0.5f, -0.25f},
};
inline constexpr std::array gfx1250_gridbased_deep{
    k0_bench::workload{"deep-1", 32, 32, 1024, 1, 0, 0, 0, 0, 0.5f, 0.25f},
    k0_bench::workload{"deep-2", 32, 32, 1024, 1, 0, 0, 0, 0, 0.25f, 0.5f},
};
inline constexpr std::array gfx1250_gridbased_edge{
    k0_bench::workload{"both-edges-and-batches", 31, 29, 513, 2, 3, 5, 0, 0, 0.25f, -0.5f},
};
inline constexpr std::array gfx1250_gridbased_cases{
    register128_case{"exact-k256", gfx1250_gridbased_exact},
    register128_case{"aligned-k1024", gfx1250_gridbased_deep, true},
    register128_case{"strided-edge-k513", gfx1250_gridbased_edge, true},
};
inline constexpr register128_experiment gfx1250_gridbased_grouped{
    "gfx1250", 1, {{}, false, argument_packet::full, {1024, 1024}, {},
        tensilelite::kernel::target::gfx1250, {32, 32}, 128, 8, 8, false,
        gfx1250_gridbased_stagger_word},
    gfx1250_gridbased_cases, gfx1250_gridbased_compute_units,
};
static_assert(gfx1250_gridbased_grouped.kernel.workgroup_word(gfx1250_gridbased_compute_units) == 0x18080008);

inline constexpr std::array gfx1250_gridbased_throughput_workloads{
    k0_bench::workload{"throughput-256x384", 256, 384, 1024, 1, 8, 8, 0, 0, 0.5f, 0.25f},
    k0_bench::workload{"throughput-384x256", 384, 256, 1024, 1, 16, 16, 0, 0, 0.25f, 0.5f},
};
inline constexpr std::array gfx1250_gridbased_throughput_cases{
    register128_case{"throughput-k1024-192-wg", gfx1250_gridbased_throughput_workloads, true},
};
inline constexpr auto gfx1250_gridbased_throughput = [] {
    auto experiment = gfx1250_gridbased_grouped;
    experiment.cases = gfx1250_gridbased_throughput_cases;
    return experiment;
}();
inline constexpr std::array gfx1250_gridbased_kk_cases{
    gfx1250_gridbased_cases[0], gfx1250_gridbased_cases[1], gfx1250_gridbased_cases[2],
    register128_case{.name = "device-alpha-k256", .workloads = gfx1250_gridbased_exact, .device_alpha = true},
};
inline constexpr auto gfx1250_gridbased_kk_grouped = [] {
    auto experiment = gfx1250_gridbased_grouped;
    experiment.kernel.operands.b = tensilelite::kernel::contiguous_axis::reduction;
    experiment.cases = gfx1250_gridbased_kk_cases;
    return experiment;
}();
inline constexpr auto gfx1250_gridbased_kk_throughput = [] {
    auto experiment = gfx1250_gridbased_kk_grouped;
    experiment.cases = gfx1250_gridbased_throughput_cases;
    return experiment;
}();
inline constexpr std::array gfx1250_gridbased_host_alpha_mixed{
    gfx1250_gridbased_exact[0],
    gfx1250_gridbased_edge[0],
    k0_bench::workload{"null-operands-and-c", 32, 32, 256, 1, 0, 0, 0, 0, 0.0f, 0.0f},
};
inline constexpr register128_case gfx1250_gridbased_host_alpha_mixed_case{
    .name = "mixed-epilogue", .workloads = gfx1250_gridbased_host_alpha_mixed, .mixed_epilogue = true,
};
inline constexpr std::array gfx1250_gridbased_host_alpha_cases{
    gfx1250_gridbased_cases[0], gfx1250_gridbased_cases[1], gfx1250_gridbased_cases[2],
    gfx1250_gridbased_host_alpha_mixed_case,
};
inline constexpr std::array gfx1250_gridbased_host_alpha_throughput_cases{
    gfx1250_gridbased_throughput_cases[0], gfx1250_gridbased_host_alpha_mixed_case,
};
constexpr auto gfx1250_gridbased_host_alpha(
    tensilelite::kernel::operand_layout operands, bool half_cd, bool throughput) {
    auto experiment = gfx1250_gridbased_grouped;
    experiment.kernel.operands = operands;
    experiment.kernel.half_cd = half_cd;
    experiment.cases = throughput ? std::span<const register128_case>(gfx1250_gridbased_host_alpha_throughput_cases)
                                  : std::span<const register128_case>(gfx1250_gridbased_host_alpha_cases);
    experiment.profile_label = half_cd ? "gfx1250-hhs-profile" : "gfx1250-m-contiguous-a-hss-profile";
    return experiment;
}
inline constexpr std::array gfx1250_gridbased_clipped_k_workloads{
    k0_bench::workload{"aligned-tail-k257", 64, 64, 257, 2, 4, 0, 0, 0, 0.25f, 0.5f},
};
inline constexpr std::array gfx1250_gridbased_clipped_k_cases{
    gfx1250_gridbased_cases[0],
    register128_case{"aligned-tail-k257", gfx1250_gridbased_clipped_k_workloads, true},
    gfx1250_gridbased_cases[2], gfx1250_gridbased_host_alpha_mixed_case,
};
inline constexpr auto gfx1250_gridbased_clipped_k = [] {
    auto experiment = gfx1250_gridbased_host_alpha({}, true, false);
    experiment.cases = gfx1250_gridbased_clipped_k_cases;
    return experiment;
}();
inline constexpr std::array gfx1250_gridbased_spatial_n_edge{
    k0_bench::workload{"spatial-n-edge", 64, 33, 256, 1, 0, 4, 0, 0, 0.25f, 0.5f},
};
inline constexpr auto gfx1250_gridbased_spatial_kk_n_edge = [] {
    auto workloads = gfx1250_gridbased_spatial_n_edge;
    workloads.front().extra_stride_b = 0;
    return workloads;
}();
inline constexpr std::array gfx1250_gridbased_spatial_mn_corner{
    k0_bench::workload{"spatial-mn-corner", 33, 33, 257, 1, 4, 4, 0, 0, 0.25f, 0.5f},
};
inline constexpr std::array gfx1250_gridbased_clipped_spatial_cases{
    gfx1250_gridbased_cases[0],
    register128_case{"spatial-n-edge", gfx1250_gridbased_spatial_n_edge, true},
    register128_case{"spatial-mn-corner", gfx1250_gridbased_spatial_mn_corner, true},
    gfx1250_gridbased_host_alpha_mixed_case,
};
inline constexpr auto gfx1250_gridbased_clipped_spatial_kk_cases = [] {
    auto cases = gfx1250_gridbased_clipped_spatial_cases;
    cases[1].workloads = gfx1250_gridbased_spatial_kk_n_edge;
    return cases;
}();
inline constexpr std::array gfx1250_gridbased_device_alpha_edge{
    gfx1250_gridbased_spatial_mn_corner.front(), gfx1250_gridbased_host_alpha_mixed.back(),
};
inline constexpr auto gfx1250_gridbased_clipped_spatial_kk_hss_cases = [] {
    const auto& cases = gfx1250_gridbased_clipped_spatial_kk_cases;
    return std::array{cases[0], cases[1], cases[2], cases[3],
        register128_case{.name = "device-alpha-edge", .workloads = gfx1250_gridbased_device_alpha_edge,
                         .device_alpha = true, .keep_zero_device_operands = true}};
}();
constexpr auto gfx1250_gridbased_clipped_spatial(tensilelite::kernel::operand_layout operands, bool half_cd) {
    using tensilelite::kernel::contiguous_axis;
    const bool b_contiguous_k = operands.b == contiguous_axis::reduction;
    auto experiment = gfx1250_gridbased_host_alpha(operands, half_cd, false);
    if (!half_cd && operands == tensilelite::kernel::operand_layout{contiguous_axis::reduction, contiguous_axis::reduction})
        experiment.cases = gfx1250_gridbased_clipped_spatial_kk_hss_cases;
    else
        experiment.cases = b_contiguous_k ? gfx1250_gridbased_clipped_spatial_kk_cases
                                          : gfx1250_gridbased_clipped_spatial_cases;
    return experiment;
}
inline constexpr std::array gfx1250_gridbased_row0_aligned{
    k0_bench::workload{"row0-aligned-depth", 256, 128, 256, 1, 0, 0, 0, 0, 0.5f, 0.25f},
    k0_bench::workload{"row0-two-tiles", 512, 128, 128, 1, 8, 8, 0, 0, 0.25f, 0.5f},
};
inline constexpr std::array gfx1250_gridbased_row0_edge{
    k0_bench::workload{"row0-edges-tail", 257, 129, 129, 1, 3, 5, 0, 0, 0.25f, 0.5f},
};
inline constexpr std::array gfx1250_gridbased_row0_mixed{
    gfx1250_gridbased_row0_aligned[0], gfx1250_gridbased_row0_edge[0],
    k0_bench::workload{"row0-null-operands-and-c", 256, 128, 128, 1, 0, 0, 0, 0, 0.0f, 0.0f},
};
inline constexpr std::array gfx1250_gridbased_row0_cases{
    register128_case{"row0-aligned", gfx1250_gridbased_row0_aligned, true},
    register128_case{"row0-edge", gfx1250_gridbased_row0_edge, true},
    register128_case{.name = "row0-mixed", .workloads = gfx1250_gridbased_row0_mixed, .mixed_epilogue = true},
};
inline constexpr auto gfx1250_gridbased_row0 = [] {
    auto experiment = gfx1250_gridbased_grouped;
    experiment.source_row = 0;
    experiment.kernel.tile = {256, 128};
    experiment.kernel.xcc = 1;
    experiment.cases = gfx1250_gridbased_row0_cases;
    experiment.profile_label = "gfx1250-kn-row0-profile";
    return experiment;
}();

constexpr k0_bench::workload aligned_fp32_output_pitch(k0_bench::workload input) {
    const unsigned round_up_m = (4 - input.m % 4) % 4;
    input.extra_stride_c = round_up_m + 4;
    input.extra_stride_d = round_up_m + 8;
    return input;
}

inline constexpr std::array gfx1250_gridbased_row0_full_cd{
    aligned_fp32_output_pitch(k0_bench::workload{"row0-full-cd", 256, 128, 128, 1, 0, 0, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_odd_cd{
    k0_bench::workload{"row0-odd-cd", 256, 129, 128, 1, 0, 4, 0, 0, 0.25f, 0.5f},
};
inline constexpr std::array gfx1250_gridbased_row0_aligned_n_edge_cd{
    aligned_fp32_output_pitch(gfx1250_gridbased_row0_odd_cd.front()),
};
inline constexpr std::array gfx1250_gridbased_row0_clipped_cases{
    register128_case{"row0-full-cd", gfx1250_gridbased_row0_full_cd},
    register128_case{"row0-aligned-n-edge-cd", gfx1250_gridbased_row0_aligned_n_edge_cd, true},
    register128_case{"row0-odd-cd", gfx1250_gridbased_row0_odd_cd},
    register128_case{"row0-edge", gfx1250_gridbased_row0_edge},
};
inline constexpr auto gfx1250_gridbased_row0_clipped_spatial = [] {
    auto experiment = gfx1250_gridbased_row0;
    experiment.cases = gfx1250_gridbased_row0_clipped_cases;
    experiment.profile_label = "gfx1250-kn-row0-clipped-spatial-profile";
    return experiment;
}();
inline constexpr std::array gfx1250_gridbased_row0_mn_aligned_m_edge_cd{
    aligned_fp32_output_pitch(k0_bench::workload{"mn-aligned-m-edge-cd", 257, 128, 128, 1, 4, 0, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_mn_odd_a{
    aligned_fp32_output_pitch(k0_bench::workload{"mn-odd-a", 257, 128, 128, 1, 3, 0, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_mn_cases{
    register128_case{"mn-full-cd", gfx1250_gridbased_row0_full_cd},
    register128_case{"mn-aligned-m-edge-cd", gfx1250_gridbased_row0_mn_aligned_m_edge_cd, true},
    register128_case{"mn-odd-a", gfx1250_gridbased_row0_mn_odd_a},
};
inline constexpr auto gfx1250_gridbased_row0_mn = [] {
    auto experiment = gfx1250_gridbased_row0;
    experiment.kernel.operands = {tensilelite::kernel::contiguous_axis::free, tensilelite::kernel::contiguous_axis::free};
    experiment.cases = gfx1250_gridbased_row0_mn_cases;
    experiment.profile_label = "gfx1250-mn-row0-clipped-spatial-profile";
    return experiment;
}();
inline constexpr std::array gfx1250_gridbased_row0_mk_aligned_n_edge_cd{
    aligned_fp32_output_pitch(k0_bench::workload{"mk-aligned-n-edge-cd", 256, 129, 128, 1, 0, 0, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_mk_cases{
    register128_case{"mk-full-cd", gfx1250_gridbased_row0_full_cd},
    register128_case{"mk-aligned-m-edge-cd", gfx1250_gridbased_row0_mn_aligned_m_edge_cd, true},
    register128_case{"mk-aligned-n-edge-cd", gfx1250_gridbased_row0_mk_aligned_n_edge_cd, true},
    register128_case{"mk-odd-a", gfx1250_gridbased_row0_mn_odd_a},
};
inline constexpr auto gfx1250_gridbased_row0_mk = [] {
    auto experiment = gfx1250_gridbased_row0_mn;
    experiment.kernel.operands.b = tensilelite::kernel::contiguous_axis::reduction;
    experiment.cases = gfx1250_gridbased_row0_mk_cases;
    experiment.profile_label = "gfx1250-mk-row0-clipped-spatial-profile";
    return experiment;
}();
inline constexpr std::array gfx1250_gridbased_row0_kk_m_edge{
    aligned_fp32_output_pitch(k0_bench::workload{"kk-M257", 257, 128, 128, 1, 0, 0, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_kk_odd_a{
    aligned_fp32_output_pitch(k0_bench::workload{"kk-odd-A-pitch", 256, 128, 128, 1, 1, 0, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_kk_zero{
    aligned_fp32_output_pitch(k0_bench::workload{"kk-alpha-zero", 256, 128, 128, 1, 0, 0, 0, 0, 0.0f, 0.0f}),
};
// The shared packer rounds K to four elements. Four more align both operand pitches.
inline constexpr std::array gfx1250_gridbased_row0_kk_k129{
    aligned_fp32_output_pitch(k0_bench::workload{"kk-K129", 256, 128, 129, 1, 4, 4, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_kk_k257{
    aligned_fp32_output_pitch(k0_bench::workload{"kk-K257", 256, 128, 257, 1, 4, 4, 0, 0, 0.25f, 0.5f}),
};
inline constexpr std::array gfx1250_gridbased_row0_kk_cases{
    register128_case{"kk-inline-full", gfx1250_gridbased_row0_full_cd},
    register128_case{"kk-inline-m-edge", gfx1250_gridbased_row0_kk_m_edge},
    register128_case{"kk-inline-n-edge", gfx1250_gridbased_row0_mk_aligned_n_edge_cd},
    register128_case{.name = "kk-device-full", .workloads = gfx1250_gridbased_row0_full_cd,
                     .time = true, .device_alpha = true},
    register128_case{.name = "kk-device-m-edge", .workloads = gfx1250_gridbased_row0_kk_m_edge,
                     .time = true, .device_alpha = true},
    register128_case{.name = "kk-device-n-edge", .workloads = gfx1250_gridbased_row0_mk_aligned_n_edge_cd,
                     .time = true, .device_alpha = true},
    register128_case{.name = "kk-device-odd-a", .workloads = gfx1250_gridbased_row0_kk_odd_a,
                     .time = true, .device_alpha = true},
    register128_case{.name = "kk-device-k129", .workloads = gfx1250_gridbased_row0_kk_k129, .device_alpha = true},
    register128_case{.name = "kk-device-k257", .workloads = gfx1250_gridbased_row0_kk_k257, .device_alpha = true},
    register128_case{"kk-inline-zero", gfx1250_gridbased_row0_kk_zero},
    register128_case{.name = "kk-device-zero", .workloads = gfx1250_gridbased_row0_kk_zero,
                     .device_alpha = true, .keep_zero_device_operands = true},
};
inline constexpr auto gfx1250_gridbased_row0_kk = [] {
    auto experiment = gfx1250_gridbased_row0_mk;
    experiment.kernel.operands.a = tensilelite::kernel::contiguous_axis::reduction;
    experiment.cases = gfx1250_gridbased_row0_kk_cases;
    experiment.profile_label = "gfx1250-kk-row0-device-alpha-profile";
    return experiment;
}();
inline constexpr std::array gfx1250_row0_hhs_full{
    k0_bench::workload{"pinned-256x256-k128", 256, 256, 128, 1, 0, 0, 0, 0, 0.25f, 0.5f, 8, 16},
};
inline constexpr std::array gfx1250_row0_hhs_kn_edge{
    k0_bench::workload{"n129-k129", 256, 129, 129, 1, 4, 4, 0, 0, 0.25f, 0.5f, 8, 16},
};
inline constexpr std::array gfx1250_row0_hhs_mk_edge{
    k0_bench::workload{"m257-k129", 257, 128, 129, 1, 4, 4, 0, 0, 0.25f, 0.5f, 7, 15},
};
inline constexpr std::array gfx1250_row0_hhs_corner{
    k0_bench::workload{"m257-n129-k129", 257, 129, 129, 1, 4, 4, 0, 0, 0.25f, 0.5f, 7, 15},
};
inline constexpr std::array gfx1250_row0_hhs_odd_a{
    k0_bench::workload{"odd-a-pitch", 256, 256, 128, 1, 1, 0, 0, 0, 0.25f, 0.5f, 8, 16},
};

constexpr auto gfx1250_row0_hhs_cases(std::span<const k0_bench::workload> edge) {
    return std::array{
        register128_case{"full", gfx1250_row0_hhs_full},
        register128_case{"edge", edge},
        register128_case{"odd-a", gfx1250_row0_hhs_odd_a},
        register128_case{.name = "mixed", .workloads = gfx1250_gridbased_host_alpha_mixed,
                         .mixed_epilogue = true},
    };
}

inline constexpr auto gfx1250_row0_hhs_kn_cases = gfx1250_row0_hhs_cases(gfx1250_row0_hhs_kn_edge);
inline constexpr auto gfx1250_row0_hhs_mk_cases = gfx1250_row0_hhs_cases(gfx1250_row0_hhs_mk_edge);
inline constexpr auto gfx1250_row0_hhs_corner_cases = gfx1250_row0_hhs_cases(gfx1250_row0_hhs_corner);

constexpr auto gfx1250_row0_hhs_experiment(register128_experiment experiment, std::string_view label,
                                          std::span<const register128_case> cases) {
    experiment.kernel.half_cd = true;
    experiment.profile_label = label;
    experiment.cases = cases;
    return experiment;
}

inline constexpr std::array gfx1250_row0_hhs_experiments{
    std::pair{"kn", gfx1250_row0_hhs_experiment(gfx1250_gridbased_row0,
        "gfx1250-kn-row0-hhs-profile", gfx1250_row0_hhs_kn_cases)},
    std::pair{"mk", gfx1250_row0_hhs_experiment(gfx1250_gridbased_row0_mk,
        "gfx1250-mk-row0-hhs-profile", gfx1250_row0_hhs_mk_cases)},
    std::pair{"mn", gfx1250_row0_hhs_experiment(gfx1250_gridbased_row0_mn,
        "gfx1250-mn-row0-hhs-profile", gfx1250_row0_hhs_corner_cases)},
    std::pair{"kk", gfx1250_row0_hhs_experiment(gfx1250_gridbased_row0_kk,
        "gfx1250-kk-row0-hhs-profile", gfx1250_row0_hhs_corner_cases)},
};

constexpr const register128_experiment* find_gfx1250_row0_hhs(std::string_view command) {
    constexpr std::string_view prefix = "--gfx1250-gridbased-";
    constexpr std::string_view suffix = "-hhs-row0";
    if (!command.starts_with(prefix) || !command.ends_with(suffix))
        return nullptr;
    const auto layout = command.substr(prefix.size(), command.size() - prefix.size() - suffix.size());
    for (const auto& [name, experiment] : gfx1250_row0_hhs_experiments)
        if (layout == name)
            return &experiment;
    throw std::invalid_argument("expected a K/N, M/K, M/N, or K/K HHS row-0 layout");
}

static_assert(std::ranges::all_of(gfx1250_row0_hhs_experiments, [](const auto& entry) {
    const auto& experiment = entry.second;
    return experiment.kernel.workgroup_word(gfx1250_gridbased_compute_units) == 0x18010008
        && experiment.kernel.half_cd && experiment.kernel.packet == argument_packet::full
        && std::ranges::none_of(experiment.cases, [](const auto& fixture) {
               return fixture.time || fixture.device_alpha;
           });
}));

inline constexpr std::array gfx1250_gridbased_row0_aligned_cd{
    aligned_fp32_output_pitch(gfx1250_gridbased_row0_aligned[0]),
    aligned_fp32_output_pitch(gfx1250_gridbased_row0_aligned[1]),
};
inline constexpr std::array gfx1250_gridbased_row0_mixed_cd{
    aligned_fp32_output_pitch(gfx1250_gridbased_row0_mixed[0]),
    aligned_fp32_output_pitch(gfx1250_gridbased_row0_mixed[1]),
    aligned_fp32_output_pitch(gfx1250_gridbased_row0_mixed[2]),
};
inline constexpr std::array gfx1250_gridbased_row0_no_c{
    aligned_fp32_output_pitch(k0_bench::workload{"row0-no-c", 256, 128, 128}),
};
inline constexpr std::array gfx1250_gridbased_row0_vector_output_cases{
    register128_case{"row0-aligned-cd", gfx1250_gridbased_row0_aligned_cd, true},
    gfx1250_gridbased_row0_cases[0], gfx1250_gridbased_row0_cases[1],
    register128_case{.name = "row0-mixed-cd", .workloads = gfx1250_gridbased_row0_mixed_cd, .mixed_epilogue = true},
    register128_case{"row0-no-c", gfx1250_gridbased_row0_no_c},
};
inline constexpr auto gfx1250_gridbased_row0_vector_output = [] {
    auto experiment = gfx1250_gridbased_row0;
    experiment.cases = gfx1250_gridbased_row0_vector_output_cases;
    experiment.profile_label = "gfx1250-kn-row0-vector-output-profile";
    return experiment;
}();
static_assert([] {
    const auto [m, n] = gfx1250_gridbased_throughput.kernel.tile;
    unsigned workgroups = 0;
    for (const auto& record : gfx1250_gridbased_throughput_workloads) {
        if (record.m % m || record.n % n || record.k != 1024)
            return false;
        workgroups += (record.m / m) * (record.n / n) * record.batches;
    }
    return workgroups == 2 * gfx1250_gridbased_compute_units;
}());

inline constexpr unsigned gfx942_mi300x_compute_units = 304;
inline constexpr auto gfx942_register128_singles = make_register128_single_cases(16, "mixed-batch-alignment-k64");
inline constexpr auto gfx942_register128_timing = make_register128_timing_cases(16, false);
inline constexpr auto gfx942_register128_cases =
    make_register128_cases(gfx942_register128_singles, gfx942_register128_timing);
inline constexpr register128_experiment gfx942_register128{
    "gfx942", 0, {{}, false, argument_packet::full,
        {writer_operand_boundary_bytes, writer_operand_boundary_bytes}, {},
        tensilelite::kernel::target::gfx942, {16, 16}, 64, 1, 1, false},
    gfx942_register128_cases, gfx942_mi300x_compute_units,
};

inline constexpr auto gfx942_register128_rotation_workloads = [] {
    constexpr std::array aligned{
        k0_bench::workload{"two-tiles", 32, 16, 1024},
        k0_bench::workload{"three-tiles", 16, 48, 1024},
    };
    std::array cases{aligned, aligned, aligned};
    for (auto& workload : cases[1])
        workload.extra_stride_a = 1;
    for (auto& workload : cases[2])
        workload.extra_stride_b = 1;
    return cases;
}();
inline constexpr auto gfx942_register128_rotation_cases = [] {
    constexpr auto count = gfx942_register128_cases.size();
    constexpr auto& workloads = gfx942_register128_rotation_workloads;
    std::array<register128_case, count + workloads.size()> cases{};
    for (std::size_t i = 0; i < count; ++i)
        cases[i] = gfx942_register128_cases[i];
    cases[count] = {"aligned-k1024-asymmetric", workloads[0], true};
    cases[count + 1] = {"odd-a-k1024-asymmetric", workloads[1]};
    cases[count + 2] = {"odd-b-k1024-asymmetric", workloads[2]};
    return cases;
}();
inline constexpr register128_experiment gfx942_register128_rotation{
    gfx942_register128.target, gfx942_register128.source_row, gfx942_register128.kernel,
    gfx942_register128_rotation_cases, gfx942_register128.replay_compute_units,
};

inline constexpr unsigned gfx90a_mi210_compute_units = 104;
constexpr auto make_gfx90a_paired_workloads(std::array<unsigned, 2> tile, unsigned depth) {
    const auto [m, n] = tile;
    return std::array{
        k0_bench::workload{"asymmetric WGM8 full and remainder stripe", m + 1, 9 * n + 5, depth + 1,
            1, 1, 3, 0, 0, -0.5f, 0.5f},
        k0_bench::workload{"longer reduction and tail", m + 1, n - 3, 3 * depth + 3,
            1, 5, 2, 0, 0, 0.25f, -0.5f},
        k0_bench::workload{"asymmetric batch stride", m - 1, n + 7, depth - 1,
            2, 2, 5, 0, 0, 0.5f, 0.25f},
    };
}

constexpr auto make_gfx90a_lds_timing(std::array<unsigned, 2> tile, unsigned k = 128) {
    const auto [m, n] = tile;
    std::array<k0_bench::workload, 8> workloads{};
    workloads.fill({k == 128 ? "aligned-k128" : "aligned-k256", 4 * m, 8 * n, k, 1, 0, 0, 0, 0, 0.5f, 0.25f});
    return workloads;
}

constexpr std::array<register128_case, 2> make_gfx90a_lds_cases(
    std::span<const k0_bench::workload> asymmetric, std::span<const k0_bench::workload> timing) {
    return {register128_case{"asymmetric-edge-and-tail", asymmetric},
            register128_case{"aligned-k128-256-workgroups", timing, true}};
}

inline constexpr auto mi210_lds_128x16_correctness = make_gfx90a_paired_workloads({128, 16}, 64);
inline constexpr auto mi210_lds_16x128_correctness = make_gfx90a_paired_workloads({16, 128}, 64);
inline constexpr auto mi210_lds_128x16_timing = make_gfx90a_lds_timing({128, 16});
inline constexpr auto mi210_lds_16x128_timing = make_gfx90a_lds_timing({16, 128});
inline constexpr auto mi210_lds_128x16_cases = make_gfx90a_lds_cases(mi210_lds_128x16_correctness, mi210_lds_128x16_timing);
inline constexpr auto mi210_lds_16x128_cases = make_gfx90a_lds_cases(mi210_lds_16x128_correctness, mi210_lds_16x128_timing);

constexpr register128_experiment make_mi210_lds_experiment(unsigned row, std::array<unsigned, 2> tile,
                                                           std::span<const register128_case> cases) {
    constexpr auto k = tensilelite::kernel::contiguous_axis::reduction;
    constexpr auto gfx90a = tensilelite::kernel::target::gfx90a;
    return {"gfx90a", row, {{k, k}, true, argument_packet::compact, {}, {}, gfx90a, tile, 256, 8, 1},
            cases, gfx90a_mi210_compute_units, "single-bank-profile"};
}

inline constexpr auto mi210_lds_128x16 = make_mi210_lds_experiment(123, {128, 16}, mi210_lds_128x16_cases);
inline constexpr auto mi210_lds_16x128 = make_mi210_lds_experiment(170, {16, 128}, mi210_lds_16x128_cases);
static_assert(mi210_lds_128x16.kernel.workgroup_word(gfx90a_mi210_compute_units) == 0x1a010008);

constexpr auto make_mi210_wide_a_cases(const std::array<register128_case, 2>& base,
                                     std::span<const k0_bench::workload> long_k) {
    return std::array{base[0], base[1], register128_case{"aligned-k256-256-workgroups", long_k, true}};
}
inline constexpr auto mi210_lds_128x16_long_k = make_gfx90a_lds_timing({128, 16}, 256);
inline constexpr auto mi210_lds_16x128_long_k = make_gfx90a_lds_timing({16, 128}, 256);
inline constexpr auto mi210_wide_a_128x16_cases = make_mi210_wide_a_cases(mi210_lds_128x16_cases, mi210_lds_128x16_long_k);
inline constexpr auto mi210_wide_a_16x128_cases = make_mi210_wide_a_cases(mi210_lds_16x128_cases, mi210_lds_16x128_long_k);
inline constexpr auto mi210_wide_a_128x16 = make_mi210_lds_experiment(123, {128, 16}, mi210_wide_a_128x16_cases);
inline constexpr auto mi210_wide_a_16x128 = make_mi210_lds_experiment(170, {16, 128}, mi210_wide_a_16x128_cases);

constexpr auto make_mi210_k_major_b_prefix(unsigned m, unsigned n) {
    return std::array{
        k0_bench::workload{"b-aligned8-k128", m, n, 128, 1, 0, 0, 0, 4, -0.5f, 0.5f},
        k0_bench::workload{"unlaunched-record", m, n, 64, 1, 0, 0, 0, 0, 0.25f, -0.5f},
    };
}
constexpr auto make_mi210_k_major_b_cases(const std::array<register128_case, 3>& base,
                                         std::span<const k0_bench::workload> prefix) {
    return std::array{base[0], register128_case{"b-aligned8-prefix-no-write", prefix, false, 1},
                      base[1], base[2]};
}
inline constexpr auto mi210_k_major_b_128x16_prefix = make_mi210_k_major_b_prefix(128, 16);
inline constexpr auto mi210_k_major_b_16x128_prefix = make_mi210_k_major_b_prefix(16, 128);
inline constexpr auto mi210_k_major_b_128x16_cases =
    make_mi210_k_major_b_cases(mi210_wide_a_128x16_cases, mi210_k_major_b_128x16_prefix);
inline constexpr auto mi210_k_major_b_16x128_cases =
    make_mi210_k_major_b_cases(mi210_wide_a_16x128_cases, mi210_k_major_b_16x128_prefix);
inline constexpr auto mi210_k_major_b_128x16 = make_mi210_lds_experiment(123, {128, 16}, mi210_k_major_b_128x16_cases);
inline constexpr auto mi210_k_major_b_16x128 = make_mi210_lds_experiment(170, {16, 128}, mi210_k_major_b_16x128_cases);

inline constexpr auto gfx942_row281_cases = [] {
    auto cases = mi210_k_major_b_16x128_cases;
    cases[0].mixed_epilogue = true;
    return cases;
}();

inline constexpr register128_experiment gfx942_row281_paired{
    "gfx942", 281,
    {{tensilelite::kernel::contiguous_axis::reduction, tensilelite::kernel::contiguous_axis::reduction},
     true, argument_packet::full, {}, {}, tensilelite::kernel::target::gfx942, {16, 128}, 256, 1, 1, false},
    gfx942_row281_cases, gfx942_mi300x_compute_units, "row281-paired-profile",
};

inline constexpr std::array gfx942_row281_null_c_workloads{
    k0_bench::workload{"zero-beta-null-c", 15, 127, 129, 1, 3, 5, 0, 0, 0.0f, 0.5f},
};
inline constexpr std::array gfx942_row281_offset_cases{
    gfx942_row281_cases[0], gfx942_row281_cases[1], gfx942_row281_cases[2], gfx942_row281_cases[3],
    register128_case{"zero-beta-null-c-clipped-columns", gfx942_row281_null_c_workloads},
};
inline constexpr auto gfx942_row281_offsets = [] {
    auto experiment = gfx942_row281_paired;
    experiment.cases = gfx942_row281_offset_cases;
    experiment.profile_label = "row281-offsets-profile";
    return experiment;
}();

inline constexpr auto gfx942_row245_tile = std::array{64u, 48u};
inline constexpr auto gfx942_row245_asymmetric = make_gfx90a_paired_workloads(gfx942_row245_tile, 64);
inline constexpr auto gfx942_row245_k128 = make_gfx90a_lds_timing(gfx942_row245_tile, 128);
inline constexpr auto gfx942_row245_k256 = make_gfx90a_lds_timing(gfx942_row245_tile, 256);
inline constexpr auto gfx942_row245_null_c = std::array{
    k0_bench::workload{"zero-beta-null-c", 63, 47, 129, 1, 3, 5, 0, 0, 0.0f, 0.5f},
};
inline constexpr auto gfx942_row245_cases = std::array{
    register128_case{"asymmetric-active-beta", gfx942_row245_asymmetric, false, 0, true},
    register128_case{"aligned-k128", gfx942_row245_k128, true},
    register128_case{"aligned-k256", gfx942_row245_k256, true},
    register128_case{"zero-beta-null-c", gfx942_row245_null_c},
};
inline constexpr auto gfx942_row245_paired = [] {
    auto experiment = gfx942_row281_paired;
    experiment.source_row = 245;
    experiment.kernel.tile = gfx942_row245_tile;
    experiment.cases = gfx942_row245_cases;
    experiment.profile_label = "row245-paired-profile";
    return experiment;
}();
inline constexpr auto gfx942_row399_paired = [] {
    auto experiment = gfx942_row245_paired;
    experiment.source_row = 399;
    experiment.profile_label = "row399-paired-profile";
    return experiment;
}();

inline constexpr auto gfx942_row399_hss_paired = [] {
    auto experiment = gfx942_row399_paired;
    experiment.kernel.half_cd = false;
    experiment.profile_label = "row399-hss-paired-profile";
    return experiment;
}();

inline constexpr auto gfx942_row93_bbs_paired = [] {
    auto experiment = gfx942_row399_hss_paired;
    experiment.source_row = 93;
    experiment.kernel.bf16_matrices = true;
    experiment.profile_label = "row93-bbs-paired-profile";
    return experiment;
}();

inline constexpr auto gfx90a_register128_singles = make_register128_single_cases(32, "aligned-two-batches-k64");
inline constexpr auto gfx90a_register128_timing = make_register128_timing_cases(32, true);
inline constexpr auto gfx90a_register128_cases =
    make_register128_cases(gfx90a_register128_singles, gfx90a_register128_timing);
inline constexpr auto reduction_axis = tensilelite::kernel::contiguous_axis::reduction;
inline constexpr register128_experiment gfx90a_register128{
    "gfx90a", 2, {{reduction_axis, reduction_axis}, false, argument_packet::full,
        {writer_operand_boundary_bytes, writer_operand_boundary_bytes}, {},
        tensilelite::kernel::target::gfx90a, {32, 32}, 256, 8, 1, false},
    gfx90a_register128_cases, gfx90a_mi210_compute_units,
};

constexpr auto make_register128_operand_timing_cases(unsigned tile, tensilelite::kernel::contiguous_axis b_axis) {
    const auto extent = 2 * tile;
    std::array<std::array<k0_bench::workload, 80>, 4> cohorts{};
    cohorts[0].fill(aligned_register128_workload(extent));
    const k0_bench::workload odd_a{"odd-a-stride", extent, extent, 64, 1, 1, 0, 0, 0, -0.5f};
    const k0_bench::workload odd_b{"odd-b-stride", extent, extent, 64, 1, 0, 1, 0, 0, -0.5f};
    const k0_bench::workload shifted_a{"shifted-a", extent, extent, 64, 1, 0, 0, 1, 0, -0.5f};
    const k0_bench::workload shifted_b{"shifted-b", extent, extent, 64, 1, 0, 0, 0, 1, -0.5f};
    for (std::size_t i = 0; i < cohorts[1].size(); ++i) {
        cohorts[1][i] = i % 2 ? odd_a : shifted_a;
        cohorts[2][i] = i % 2 ? odd_b : shifted_b;
    }
    const auto b_padding = b_axis == tensilelite::kernel::contiguous_axis::reduction ? 4u : 0u;
    cohorts[3].fill({"k-tail", extent, extent, 65, 1, 4, b_padding, 0, 0, -0.5f});
    return cohorts;
}

inline constexpr std::array register128_operand_case_names{
    "aligned-80-records", "unaligned-a-80-records", "unaligned-b-80-records", "k-tail-80-records",
};
inline constexpr auto gfx942_register128_staging_timing =
    make_register128_operand_timing_cases(16, gfx942_register128.kernel.operands.b);
inline constexpr auto gfx942_register128_staging_cases = [] {
    constexpr auto singles = gfx942_register128_singles.size();
    std::array<register128_case, singles + register128_operand_case_names.size()> cases{};
    for (std::size_t i = 0; i < singles; ++i)
        cases[i] = gfx942_register128_cases[i];
    for (std::size_t i = 0; i < register128_operand_case_names.size(); ++i)
        cases[singles + i] = {register128_operand_case_names[i], gfx942_register128_staging_timing[i], true};
    return cases;
}();
inline constexpr register128_experiment gfx942_register128_staging{
    gfx942_register128.target, gfx942_register128.source_row, gfx942_register128.kernel,
    gfx942_register128_staging_cases, gfx942_register128.replay_compute_units,
};
inline constexpr auto gfx90a_register128_five_timing =
    make_register128_operand_timing_cases(32, gfx90a_register128.kernel.operands.b);

inline constexpr std::array gfx90a_register128_long_checks{
    k0_bench::workload{"aligned-k224", 32, 32, 224, 1, 0, 0, 0, 0, -0.5f},
    k0_bench::workload{"aligned-stride-k225-tail", 32, 32, 225, 1, 4, 4, 0, 0, -0.5f},
};

inline constexpr auto gfx90a_register128_five_cases = [] {
    constexpr auto& names = register128_operand_case_names;
    constexpr auto singles = gfx90a_register128_singles.size();
    constexpr auto long_checks = gfx90a_register128_long_checks.size();
    std::array<register128_case, singles + long_checks + names.size()> cases{};
    for (std::size_t i = 0; i < singles; ++i)
        cases[i] = gfx90a_register128_cases[i];
    for (std::size_t i = 0; i < long_checks; ++i) {
        const auto& workload = gfx90a_register128_long_checks[i];
        cases[singles + i] = {workload.name, {&workload, 1}};
    }
    for (std::size_t i = 0; i < names.size(); ++i)
        cases[singles + long_checks + i] = {names[i], gfx90a_register128_five_timing[i], true};
    return cases;
}();

inline constexpr register128_experiment gfx90a_register128_five{
    gfx90a_register128.target, gfx90a_register128.source_row, gfx90a_register128.kernel,
    gfx90a_register128_five_cases, gfx90a_register128.replay_compute_units,
};

inline constexpr std::size_t register128_four_arm_count = 4;
inline constexpr std::size_t register128_four_round_cycle = 12;

constexpr std::size_t register128_four_arm_at(std::size_t round, std::size_t position) {
    constexpr std::array<std::size_t, register128_four_arm_count> order{0, 1, 3, 2};
    // Repeat, advance or retreat once from each start to balance adjacent rounds.
    constexpr std::array<std::size_t, register128_four_round_cycle> starts{0, 0, 1, 1, 2, 2, 3, 3, 0, 3, 2, 1};
    return (starts[round % starts.size()] + order[position]) % order.size();
}

inline constexpr std::size_t register128_five_arm_count = 5;
inline constexpr std::size_t register128_five_round_cycle = 20;

constexpr std::size_t register128_five_arm_at(std::size_t round, std::size_t position) {
    constexpr std::array orders{
        std::array<std::size_t, register128_five_arm_count>{0, 1, 4, 2, 3},
        std::array<std::size_t, register128_five_arm_count>{0, 4, 1, 3, 2},
    };
    const auto block = (round % register128_five_round_cycle) / register128_five_arm_count;
    // The two rotation steps balance predecessor pairs across round boundaries.
    const auto step = block < orders.size() ? 4 : 1;
    const auto shift = (round % register128_five_arm_count) * step;
    return (orders[block % orders.size()][position] + shift) % register128_five_arm_count;
}

static_assert(gfx90a_register128.kernel.workgroup_word(gfx90a_mi210_compute_units) == 0x1a010008);
static_assert(find_gfx942_compact_profile("4", "f16")->workgroup_word(gfx942_mi300x_compute_units)
              == 0x4c010001);

} // namespace k1_bench
