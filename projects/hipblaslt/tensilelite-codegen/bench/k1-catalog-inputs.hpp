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

inline constexpr unsigned gfx942_mi300x_compute_units = 304;
static_assert(find_gfx942_compact_profile("4", "f16")->workgroup_word(gfx942_mi300x_compute_units)
              == 0x4c010001);

} // namespace k1_bench
