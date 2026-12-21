// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-inputs.hpp"

namespace k0_bench::gfx1250_ordinary_row0 {

inline constexpr launch_geometry geometry{256, 128, 128};
inline constexpr unsigned compute_units = 96;
inline constexpr std::uint32_t workgroup_word = 8 | (1u << 16) | (compute_units << 22);
inline constexpr std::uint32_t stagger_word = 32 | (1u << 8);

inline constexpr workload exact{"exact", 128, 128, 128, 1, 0, 0, 0, 0, 0.25f, 0.5f, 0, 0};
inline constexpr workload full{"full", 256, 128, 128, 1, 0, 0, 0, 0, 0.25f, 0.5f, 8, 16};
inline constexpr workload partial_k{"partial-k", 256, 128, 129, 1, 4, 0, 0, 0, 0.25f, 0.5f, 8, 16};
inline constexpr workload edge{"edge", 257, 129, 129, 2, 4, 4, 0, 0, 0.25f, 0.5f, 7, 15};

inline void set_shape(launch_args& packet, const workload& work) {
    packet.groups = ((work.m + geometry.rows - 1) / geometry.rows)
        * ((work.n + geometry.columns - 1) / geometry.columns) * work.batches;
    packet.wgm = workgroup_word;
    if (work.name == exact.name)
        packet.batch_a = packet.batch_b = packet.batch_c = packet.batch_d = 128 * 128;
}

} // namespace k0_bench::gfx1250_ordinary_row0
