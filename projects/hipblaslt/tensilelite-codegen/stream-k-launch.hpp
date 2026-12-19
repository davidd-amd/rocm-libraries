// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tensilelite::stream_k {

inline constexpr std::uint32_t magic_add = 1u << 31;
inline constexpr std::uint32_t hybrid_dynamic = 1u << 30;
inline constexpr std::uint32_t uniform_order = 1u << 29;
inline constexpr std::uint32_t shift_mask = 0x1fu;

struct words {
    std::uint32_t iterations_per_tile;
    std::uint32_t divisor_multiplier;
    std::uint32_t divisor_shift_and_modes;
    std::uint32_t iterations_per_workgroup;
    std::uint32_t workgroups;
    std::uint32_t stream_tiles;
};

static_assert(sizeof(words) == 6 * sizeof(std::uint32_t));

}
