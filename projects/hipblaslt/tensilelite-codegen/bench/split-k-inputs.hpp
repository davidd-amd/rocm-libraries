// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-inputs.hpp"

namespace k0_bench::split_k {

inline constexpr launch_geometry gfx942_hhs_geometry{96, 128, 256};
inline constexpr unsigned gfx942_hhs_depth = 64;
inline constexpr std::uint32_t gfx942_hhs_workgroup_word = 1 | (32u << 16);
inline constexpr std::uint32_t gfx942_hhs_stagger_word = 4 | (2u << 8) | (1u << 13);
inline constexpr auto reduction = tensilelite::kernel::contiguous_axis::reduction;
inline constexpr tensilelite::kernel::operand_layout gfx942_hhs_operands{reduction, reduction};

struct row119_case {
    workload dimensions;
    unsigned conversion_width;
};

inline constexpr std::array row119_cases{
    row119_case{{"gfx942-row119-vw1-batched-edge-tail", 97, 129, 225, 2, 4, 4, 0, 0, -0.5f, 0.25f}, 1},
    row119_case{{"gfx942-row119-vw2-even-not-multiple-of-four", 98, 129, 129, 2, 4, 4, 0, 0, -0.5f, 0.25f}, 2},
    row119_case{{"gfx942-row119-vw4-aligned-beta-zero", 96, 128, 256, 1, 0, 0, 0, 0, 0, 0.25f}, 4},
    row119_case{{"gfx942-row119-empty-split", 95, 129, 17, 2, 4, 4, 0, 0, 2, 0.5f}, 1},
    row119_case{{"gfx942-row119-multiblock-stagger", 96, 256, 1089, 1, 4, 4, 0, 0, 2, 0.5f}, 4},
};

inline auto compact_packet(const launch_args& packet)
{
    constexpr auto layout = tensilelite::app::k0_hhs_alpha_beta_layout;
    static_assert(offsetof(launch_args, optional) == layout.find("batchOffsetD").offset);
    std::array<std::byte, layout.segment_bytes> bytes{};
    // This packet has zero batch offsets and no optional epilogue arguments.
    std::memcpy(bytes.data(), &packet, offsetof(launch_args, optional));
    return bytes;
}

} // namespace k0_bench::split_k
