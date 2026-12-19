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

struct row162_case {
    workload dimensions;
    unsigned grid;
    bool cancellation;
};

inline constexpr row162_case row162_edge{
    {"row162-cancellation-edge", 321, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f}, 11, true};
inline constexpr row162_case row162_dense{
    {"row162-dense", 2560, 1024, 4096, 1, 0, 0, 0, 0, 2, 0.5f}, 256, false};
inline constexpr unsigned row162_depth = 128;
inline constexpr unsigned row162_operand_vector = 8;

constexpr std::array<unsigned, 2> row162_part_range(unsigned k, unsigned parts, unsigned part)
{
    const auto iterations = (k + row162_depth - 1) / row162_depth;
    const auto base = iterations / parts;
    const auto remainder = iterations % parts;
    const auto start = part * base + std::min(part, remainder);
    const auto end = start + base + (part < remainder);
    return {start * row162_depth, std::min(k, end * row162_depth)};
}

static_assert(row162_part_range(513, 2, 1) == std::array{384u, 513u});
static_assert(row162_part_range(513, 3, 1) == std::array{256u, 512u});
static_assert(row162_part_range(513, 4, 3) == std::array{512u, 513u});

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

inline problem make_row162_problem(const row162_case& test)
{
    problem input(test.dimensions);
    auto& args = input.args;

    // The original uses eight FP16 elements per global read. Keep batch B aligned
    // as well as its leading stride when the base fixture adds batch padding.
    const auto old_batch_b = args.batch_b;
    args.batch_b = (old_batch_b + row162_operand_vector - 1) / row162_operand_vector * row162_operand_vector;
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
class row162_reference {
public:
    row162_reference(const problem& input, unsigned parts, bool cancellation)
        : parts_(parts), rows_(cancellation ? 2 : 9), cols_(cancellation ? 1 : 11),
          partials_(input.args.batches * parts_ * rows_ * cols_) {
        const auto& args = input.args;
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned part = 0; part < parts_; ++part) {
                const auto [begin, end] = row162_part_range(args.k, parts_, part);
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
