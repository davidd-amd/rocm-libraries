// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-inputs.hpp"

#include <optional>

namespace k0_bench::split_k {

inline constexpr launch_geometry gfx942_hhs_geometry{96, 128, 256};
inline constexpr unsigned gfx942_hhs_depth = 64;
inline constexpr std::uint32_t gfx942_hhs_workgroup_word = 1 | (32u << 16);
inline constexpr std::uint32_t gfx942_hhs_stagger_word = 4 | (2u << 8) | (1u << 13);
inline constexpr auto reduction = tensilelite::kernel::contiguous_axis::reduction;
inline constexpr tensilelite::kernel::operand_layout gfx942_hhs_operands{reduction, reduction};

enum class vector_width : unsigned { vw1 = 1, vw2 = 2, vw4 = 4 };

struct narrow_case {
    workload dimensions;
    vector_width width;
};

inline constexpr std::array row119_cases{
    narrow_case{{"gfx942-row119-vw1-batched-edge-tail", 97, 129, 225, 2, 4, 4, 0, 0, -0.5f, 0.25f}, vector_width::vw1},
    narrow_case{{"gfx942-row119-vw2-even-not-multiple-of-four", 98, 129, 129, 2, 4, 4, 0, 0, -0.5f, 0.25f}, vector_width::vw2},
    narrow_case{{"gfx942-row119-vw4-aligned-beta-zero", 96, 128, 256, 1, 0, 0, 0, 0, 0, 0.25f}, vector_width::vw4},
    narrow_case{{"gfx942-row119-empty-split", 95, 129, 17, 2, 4, 4, 0, 0, 2, 0.5f}, vector_width::vw1},
    narrow_case{{"gfx942-row119-multiblock-stagger", 96, 256, 1089, 1, 4, 4, 0, 0, 2, 0.5f}, vector_width::vw4},
};

enum class epilogue_packet { compact, full };

struct narrow_split_profile {
    launch_geometry geometry;
    tensilelite::kernel::operand_layout operands;
    unsigned depth;
    tensilelite::codegen::k0_output_format format;
    std::uint32_t workgroup_word, stagger_word;
    tensilelite::kernel::split_workspace_layout workspace;
    epilogue_packet packet;
    std::span<const narrow_case> cases;
};

using tensilelite::kernel::split_workgroup_order;
using tensilelite::kernel::split_workspace_planes;
using tensilelite::codegen::k0_output_format;

inline constexpr narrow_split_profile row119{
    gfx942_hhs_geometry, gfx942_hhs_operands, gfx942_hhs_depth, k0_output_format::f16,
    gfx942_hhs_workgroup_word, gfx942_hhs_stagger_word,
    {split_workspace_planes::two, split_workgroup_order::interleaved},
    epilogue_packet::compact, row119_cases,
};

inline constexpr std::array hhs_four_cases{
    narrow_case{{"gfx942-four-vw1-batched-edge-tail", 129, 129, 289, 2, 4, 4, 0, 0, -0.5f, 0.25f}, vector_width::vw1},
    narrow_case{{"gfx942-four-vw2-even-not-multiple-of-four", 130, 129, 225, 2, 4, 4, 0, 0, -0.5f, 0.25f}, vector_width::vw2},
    narrow_case{{"gfx942-four-vw4-aligned-beta-zero", 128, 128, 256, 1, 0, 0, 0, 0, 0, 0.25f}, vector_width::vw4},
    narrow_case{{"gfx942-four-empty-splits", 127, 129, 17, 2, 4, 4, 0, 0, 2, 0.5f}, vector_width::vw1},
    narrow_case{{"gfx942-four-multiblock-stagger", 128, 256, 1089, 1, 4, 4, 0, 0, 2, 0.5f}, vector_width::vw4},
    narrow_case{{"gfx942-four-wgm8-remainder", 129, 1025, 65, 1, 4, 4, 0, 0, 2, 0.5f}, vector_width::vw1},
};

inline constexpr auto bbs_four_cases = [] {
    auto cases = hhs_four_cases;
    cases.back().dimensions.name = "gfx942-four-wgm6-remainder";
    return cases;
}();

// Four-plane catalog rows share the tile and converter grid. Their packed workgroup order differs.
inline constexpr launch_geometry four_split_geometry{128, 128, 256};
inline constexpr narrow_split_profile row303{
    four_split_geometry, gfx942_hhs_operands, 64, k0_output_format::f16,
    8 | (1u << 16) | (304u << 22), 64 | (2u << 8) | (1u << 13),
    {split_workspace_planes::four, split_workgroup_order::round_robin},
    epilogue_packet::full, hhs_four_cases,
};
inline constexpr auto row95 = [] {
    auto profile = row303;
    profile.packet = epilogue_packet::compact;
    return profile;
}();
inline constexpr narrow_split_profile row32{
    four_split_geometry, {tensilelite::kernel::contiguous_axis::free, reduction}, 64, k0_output_format::bf16,
    6 | (8u << 16) | (304u << 22), 16,
    {split_workspace_planes::four, split_workgroup_order::interleaved},
    epilogue_packet::compact, bbs_four_cases,
};

constexpr const narrow_split_profile* four_split_catalog(std::string_view row) {
    if (row == "95") return &row95;
    if (row == "303") return &row303;
    if (row == "32") return &row32;
    return nullptr;
}

inline std::string_view half_bias_converter(unsigned splits, unsigned width) {
    constexpr std::array<std::string_view, 3> split2{
        "Cijk_SH_BiasH_HAS_ScaleAlphaVec_PostGSU2_VW1",
        "Cijk_SH_BiasH_HAS_ScaleAlphaVec_PostGSU2_VW2",
        "Cijk_SH_BiasH_HAS_ScaleAlphaVec_PostGSU2_VW4",
    };
    constexpr std::array<std::string_view, 3> split4{
        "Cijk_SH_BiasH_HAS_ScaleAlphaVec_PostGSU4_VW1",
        "Cijk_SH_BiasH_HAS_ScaleAlphaVec_PostGSU4_VW2",
        "Cijk_SH_BiasH_HAS_ScaleAlphaVec_PostGSU4_VW4",
    };
    const auto index = width == 4 ? 2 : width == 2 ? 1 : 0;
    return (splits == 2 ? split2 : split4)[index];
}

inline auto compact_packet(const launch_args& packet)
{
    constexpr auto layout = tensilelite::app::k0_hhs_alpha_beta_layout;
    constexpr auto bf16 = tensilelite::app::k0_bbs_alpha_beta_layout;
    static_assert(offsetof(launch_args, optional) == layout.find("batchOffsetD").offset);
    static_assert(offsetof(launch_args, optional) == bf16.find("batchOffsetD").offset);
    static_assert(layout.segment_bytes == bf16.segment_bytes);
    std::array<std::byte, layout.segment_bytes> bytes{};
    // This packet has zero batch offsets and no optional epilogue arguments.
    std::memcpy(bytes.data(), &packet, offsetof(launch_args, optional));
    return bytes;
}

} // namespace k0_bench::split_k
