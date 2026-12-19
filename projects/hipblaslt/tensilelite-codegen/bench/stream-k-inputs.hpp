// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-inputs.hpp"
#include "../stream-k-launch.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>

namespace k0_bench::stream_k {

inline constexpr launch_geometry geometry{160, 32, 256};
inline constexpr std::uint64_t flag_address = 0x800000;
inline constexpr std::size_t segment_bytes = 216;

enum class packet_change { none, dynamic, partial, no_uniform, null_flags };

struct replay_mode {
    unsigned persistent_grid = 0;
    packet_change change = packet_change::none;
};

inline auto pack_launch(const launch_args& ordinary, std::span<const std::byte> schedule, std::uint32_t grid,
                        std::uint32_t mapping, std::uint64_t flags, std::uint64_t workspace)
{
    constexpr std::size_t flags_offset = 64;
    constexpr std::size_t schedule_offset = 72;
    constexpr std::size_t alpha_offset = 96;
    constexpr std::size_t workspace_offset = 104;
    constexpr std::size_t d_offset = 112;
    if (ordinary.header != 0 || ordinary.gsu != 1 || ordinary.wgm != 0 ||
        schedule.size() != alpha_offset - schedule_offset)
        throw std::invalid_argument("Expected one strided Stream-K record and six schedule words");

    std::array<std::byte, segment_bytes> packet{};
    const auto source = std::as_bytes(std::span(&ordinary, 1));
    std::memcpy(packet.data(), source.data(), flags_offset);
    const std::array<std::uint32_t, 4> header{1, 0, mapping, grid};
    std::memcpy(packet.data(), header.data(), sizeof(header));
    std::memcpy(packet.data() + flags_offset, &flags, sizeof(flags));
    std::memcpy(packet.data() + schedule_offset, schedule.data(), schedule.size());
    std::memcpy(packet.data() + alpha_offset, source.data() + offsetof(launch_args, alpha), 2 * sizeof(float));
    std::memcpy(packet.data() + workspace_offset, &workspace, sizeof(workspace));
    std::memcpy(packet.data() + d_offset, source.data() + offsetof(launch_args, d),
                source.size() - offsetof(launch_args, d));
    return packet;
}

inline auto pack_dynamic(const launch_args& ordinary, const tensilelite::stream_k::dynamic_words& schedule,
                         std::uint64_t workspace)
{
    return pack_launch(ordinary, std::as_bytes(std::span(&schedule, 1)), schedule.workgroups,
                       tensilelite::stream_k::gfx950_xcc_mapping, flag_address, workspace);
}

inline auto pack(const launch_args& ordinary, replay_mode mode)
{
    using tensilelite::stream_k::words;
    const auto grid = mode.persistent_grid ? mode.persistent_grid : ordinary.groups;
    const auto iterations = std::max(1u, ordinary.k / 32 + (ordinary.k % 32 != 0));
    if (mode.persistent_grid && mode.persistent_grid >= ordinary.groups)
        throw std::invalid_argument("Expected a strided Stream-K replay with identity workgroup mapping");

    // Pinned host magicNumberAlg2 results for the K counts used by these fixtures.
    constexpr std::array<std::array<std::uint32_t, 2>, 4> divisors{{
        {0, 0x80000000u}, {0x80000000u, 0}, {0xaaaaaaabu, 1}, {0x40000000u, 0},
    }};
    if (iterations > divisors.size())
        throw std::invalid_argument("Stream-K fixture requires a recorded host divisor");
    const auto [multiplier, shift] = divisors[iterations - 1];
    words schedule{iterations, multiplier, shift,
                   mode.persistent_grid ? 0 : iterations, grid,
                   mode.persistent_grid ? 0 : ordinary.groups};
    if (mode.persistent_grid && mode.change != packet_change::no_uniform)
        schedule.divisor_shift_and_modes |= tensilelite::stream_k::uniform_order;
    if (mode.change == packet_change::dynamic)
        schedule.divisor_shift_and_modes |= tensilelite::stream_k::hybrid_dynamic;
    if (mode.change == packet_change::partial)
        schedule.stream_tiles = schedule.iterations_per_workgroup = 1;

    return pack_launch(ordinary, std::as_bytes(std::span(&schedule, 1)), grid, 0,
                       mode.change == packet_change::null_flags ? 0 : flag_address, 0);
}

}
