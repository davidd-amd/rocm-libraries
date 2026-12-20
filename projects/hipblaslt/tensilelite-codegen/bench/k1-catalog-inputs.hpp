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

constexpr auto make_register128_timing_cases(unsigned tile, bool a_only) {
    const auto extent = 2 * tile;
    std::array<std::array<k0_bench::workload, 80>, 2> batches{};
    batches[0].fill({"aligned-record", extent, extent, 64, 1, 0, 0, 0, 0, -0.5f});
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

struct register128_experiment {
    std::string_view target;
    unsigned source_row;
    catalog_profile kernel;
    std::span<const register128_case> cases;
    unsigned replay_compute_units;
};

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

inline constexpr unsigned gfx90a_mi210_compute_units = 104;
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

inline constexpr auto gfx90a_register128_five_timing = [] {
    std::array<std::array<k0_bench::workload, 80>, 4> cohorts{};
    cohorts[0] = gfx90a_register128_timing[0];
    const k0_bench::workload odd_a{"odd-a-stride", 64, 64, 64, 1, 1, 0, 0, 0, -0.5f};
    const k0_bench::workload odd_b{"odd-b-stride", 64, 64, 64, 1, 0, 1, 0, 0, -0.5f};
    const k0_bench::workload shifted_a{"shifted-a", 64, 64, 64, 1, 0, 0, 1, 0, -0.5f};
    const k0_bench::workload shifted_b{"shifted-b", 64, 64, 64, 1, 0, 0, 0, 1, -0.5f};
    for (std::size_t i = 0; i < cohorts[1].size(); ++i) {
        cohorts[1][i] = i % 2 ? odd_a : shifted_a;
        cohorts[2][i] = i % 2 ? odd_b : shifted_b;
    }
    cohorts[3].fill({"k-tail", 64, 64, 65, 1, 4, 4, 0, 0, -0.5f});
    return cohorts;
}();

inline constexpr std::array gfx90a_register128_long_checks{
    k0_bench::workload{"aligned-k224", 32, 32, 224, 1, 0, 0, 0, 0, -0.5f},
    k0_bench::workload{"aligned-stride-k225-tail", 32, 32, 225, 1, 4, 4, 0, 0, -0.5f},
};

inline constexpr auto gfx90a_register128_five_cases = [] {
    constexpr std::array names{"aligned-80-records", "unaligned-a-80-records",
                              "unaligned-b-80-records", "k-tail-80-records"};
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
