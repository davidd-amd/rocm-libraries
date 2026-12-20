// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-inputs.hpp"
#include "../stream-k-launch.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <vector>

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

enum class block_depth : unsigned { k32 = 32, k64 = 64, k128 = 128 };

struct verification_case {
    workload dimensions;
    unsigned grid;
    bool cancellation;
    block_depth depth = block_depth::k128;
};

inline constexpr verification_case row162_edge{
    {"row162-cancellation-edge", 321, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f}, 11, true};
inline constexpr verification_case row162_dense{
    {"row162-dense", 2560, 1024, 4096, 1, 0, 0, 0, 0, 2, 0.5f}, 256, false};
inline constexpr unsigned row162_depth = static_cast<unsigned>(block_depth::k128);
inline constexpr unsigned aligned_operand_elements = 8;

struct catalog_profile {
    unsigned parts;
    std::array<verification_case, 2> cases;
};

inline constexpr catalog_profile row31{
    2, std::array{
        verification_case{{"row31-aligned", 320, 32, 128, 1, 0, 0, 0, 0, 2, 0.5f}, 4, false, block_depth::k32},
        verification_case{{"row31-batched-edge-k-tail", 321, 35, 65, 2, 4, 4, 0, 0, 2, 0.5f},
                          9, false, block_depth::k32},
    }};
inline constexpr catalog_profile row111{
    3, std::array{
        verification_case{{"row111-aligned", 320, 32, 448, 1, 0, 0, 0, 0, 2, 0.5f}, 6, false, block_depth::k64},
        verification_case{{"row111-batched-edge-k-tail", 321, 35, 257, 2, 4, 4, 0, 0, 2, 0.5f},
                          9, false, block_depth::k64},
    }};

constexpr const catalog_profile* find_catalog_profile(std::string_view row)
{
    if (row == "31")
        return &row31;
    if (row == "111")
        return &row111;
    return nullptr;
}

constexpr unsigned block_count(unsigned k, block_depth depth)
{
    const auto block = static_cast<unsigned>(depth);
    return k / block + (k % block != 0);
}

constexpr auto split_schedule(unsigned k, block_depth depth, unsigned tiles, unsigned parts, unsigned workgroups)
{
    const auto iterations = block_count(k, depth);
    return tensilelite::stream_k::dynamic_words{
        iterations, tiles * parts, tensilelite::stream_k::hybrid_dynamic | tiles,
        parts, iterations / parts, workgroups,
    };
}

constexpr std::array<unsigned, 2> part_range(unsigned k, unsigned parts, unsigned part, block_depth depth)
{
    const auto iterations = block_count(k, depth);
    const auto block = static_cast<unsigned>(depth);
    const auto base = iterations / parts;
    const auto remainder = iterations % parts;
    const auto start = part * base + std::min(part, remainder);
    const auto end = start + base + (part < remainder);
    return {start * block, std::min(k, end * block)};
}

static_assert(part_range(65, 2, 1, block_depth::k32) == std::array{64u, 65u});
static_assert(part_range(257, 3, 1, block_depth::k64) == std::array{128u, 256u});
static_assert(part_range(257, 3, 2, block_depth::k64) == std::array{256u, 257u});
static_assert(part_range(513, 2, 1, block_depth::k128) == std::array{384u, 513u});
static_assert(part_range(513, 3, 1, block_depth::k128) == std::array{256u, 512u});
static_assert(part_range(513, 4, 3, block_depth::k128) == std::array{512u, 513u});

// The same input distinguishes split association for all three part counts.
inline void set_row162_order_witness(problem& input)
{
    const auto& args = input.args;
    constexpr auto high = std::bit_cast<std::uint16_t>(_Float16{16384});
    constexpr auto low = std::bit_cast<std::uint16_t>(_Float16{-16384});
    constexpr auto unit = std::bit_cast<std::uint16_t>(static_cast<_Float16>(1.0 / 16384));
    constexpr auto triple = std::bit_cast<std::uint16_t>(static_cast<_Float16>(3.0 / 16384));
    constexpr unsigned second = 2 * row162_depth;
    constexpr unsigned third = 3 * row162_depth;
    constexpr unsigned tail = 4 * row162_depth;
    std::ranges::fill(input.a, 0);
    std::ranges::fill(input.b, 0);
    for (unsigned batch = 0; batch < args.batches; ++batch) {
        for (unsigned row = 0; row < args.m; ++row) {
            const auto start = batch * args.batch_a + row * args.stride_a;
            input.a[start] = high;
            input.a[start + second] = row % 2 ? unit : low;
            input.a[start + third] = row % 2 ? low : unit;
            input.a[start + tail] = triple;
        }
        for (unsigned k : {0u, second, third, tail})
            for (unsigned col = 0; col < args.n; ++col)
                input.b[batch * args.batch_b + k * args.stride_b + col] = high;
    }
}

inline problem make_problem(const verification_case& test)
{
    problem input(test.dimensions);
    auto& args = input.args;

    // Use the stricter eight-element alignment for both original vector widths.
    // The base fixture may add batch padding to B that needs rounding.
    const auto old_batch_b = args.batch_b;
    args.batch_b = (old_batch_b + aligned_operand_elements - 1) / aligned_operand_elements * aligned_operand_elements;
    input.b.resize(args.batch_b * args.batches, half_bits(-5));
    for (unsigned batch = args.batches - 1; batch > 0; --batch) {
        const auto old_begin = input.b.begin() + batch * old_batch_b;
        const auto new_end = input.b.begin() + batch * args.batch_b + old_batch_b;
        std::copy_backward(old_begin, old_begin + old_batch_b, new_end);
    }
    if (test.cancellation)
        set_row162_order_witness(input);
    return input;
}

// The input repeats along rows and columns, so the dense reference needs only 9×11 dot products per part.
class split_reference {
public:
    split_reference(const problem& input, unsigned parts, const verification_case& test)
        : parts_(parts), rows_(test.cancellation ? 2 : 9), cols_(test.cancellation ? 1 : 11),
          partials_(input.args.batches * parts_ * rows_ * cols_) {
        const auto& args = input.args;
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned part = 0; part < parts_; ++part) {
                const auto [begin, end] = part_range(args.k, parts_, part, test.depth);
                for (unsigned row = 0; row < rows_; ++row)
                    for (unsigned col = 0; col < cols_; ++col) {
                        float sum = 0;
                        for (unsigned k = begin; k < end; ++k) {
                            const auto a = input.a[batch * args.batch_a + row * args.stride_a + k];
                            const auto b = input.b[batch * args.batch_b + k * args.stride_b + col];
                            sum = std::fma(static_cast<float>(std::bit_cast<_Float16>(a)),
                                           static_cast<float>(std::bit_cast<_Float16>(b)), sum);
                        }
                        partials_[index(batch, part, row, col)] = sum;
                    }
            }
    }

    float partial(unsigned batch, unsigned part, unsigned row, unsigned col) const {
        return partials_[index(batch, part, row, col)];
    }

    float output(const problem& input, unsigned batch, unsigned row, unsigned col) const {
        float sum = partial(batch, 0, row, col);
        for (unsigned part = 1; part < parts_; ++part)
            sum += partial(batch, part, row, col);
        const auto& args = input.args;
        const auto c = input.c[batch * args.batch_c + col * args.stride_c + row];
        return args.alpha * sum + args.beta * c;
    }

private:
    unsigned index(unsigned batch, unsigned part, unsigned row, unsigned col) const {
        return ((batch * parts_ + part) * rows_ + row % rows_) * cols_ + col % cols_;
    }

    unsigned parts_, rows_, cols_;
    std::vector<float> partials_;
};

}
