// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "stream-k-inputs.hpp"

namespace k0_bench::gfx1250_row39 {

inline constexpr unsigned m = 64, n = 24, batches = 128, k = 192, depth = 64, threads = 128;
inline constexpr unsigned matrix = m * n, tile = m * 32, guards = 8;
inline constexpr auto format = tensilelite::codegen::k0_output_format::f16;
inline constexpr float poison = -321.0f, alpha = 0.5f, beta = 0.25f;
inline constexpr std::uint32_t flag_canary = 0x5a5aa5a5;

struct launch {
    unsigned grid;
    bool reads_peers;
    unsigned base_blocks;
    unsigned extra_blocks;

    constexpr unsigned begin_block(unsigned rank) const {
        return rank * base_blocks + std::min(rank, extra_blocks);
    }

    constexpr tensilelite::stream_k::words schedule() const {
        return {3, 0xaaaaaaabu, 1, base_blocks, grid, batches};
    }

    auto packet(const launch_args& args, std::uint64_t flags, std::uint64_t workspace) const {
        const auto words = schedule();
        return stream_k::pack_launch(args, std::as_bytes(std::span(&words, 1)), grid, 0x401,
                                     flags, reads_peers ? workspace : 0);
    }
};

inline constexpr launch tree{85, true, 4, 44}, whole{128, false, 3, 0};

inline launch_args arguments(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d) {
    launch_args args{};
    args.m = m;
    args.n = n;
    args.k = k;
    args.batches = batches;
    args.a = a;
    args.b = b;
    args.c = c;
    args.d = d;
    args.stride_a = args.stride_c = args.stride_d = m;
    args.stride_b = k;
    args.batch_a = m * k;
    args.batch_b = n * k;
    args.batch_c = args.batch_d = matrix;
    args.alpha = alpha;
    args.beta = beta;
    return args;
}

// Nonzero slices distinguish the batch, K block, and output coordinates independently.
inline float a_value(unsigned batch, unsigned row, unsigned block) {
    return float(1 + batch % 8 + row % 4 + block);
}

inline float b_value(unsigned batch, unsigned col, unsigned block) {
    return float(1 + batch / 8 + col % 5 + 2 * block);
}

inline float c_value(unsigned batch, unsigned row, unsigned col) {
    return float((batch ^ row ^ col) & 3);
}

inline float partial(unsigned batch, unsigned row, unsigned col, unsigned first_block) {
    float sum = 0;
    for (unsigned block = first_block; block < k / depth; ++block)
        sum += a_value(batch, row, block) * b_value(batch, col, block);
    return sum;
}

struct fixture {
    std::vector<std::uint16_t> a, b, c;

    fixture() : a(batches * m * k), b(batches * n * k), c(batches * matrix) {
        for (unsigned batch = 0; batch < batches; ++batch) {
            for (unsigned block = 0; block < k / depth; ++block) {
                for (unsigned row = 0; row < m; ++row)
                    a[batch * m * k + (block * depth + row) * m + row] =
                        encode_narrow(a_value(batch, row, block), format);
                for (unsigned col = 0; col < n; ++col)
                    for (unsigned inner = 0; inner < depth; ++inner)
                        b[batch * n * k + col * k + block * depth + inner] =
                            encode_narrow(b_value(batch, col, block), format);
            }
            for (unsigned col = 0; col < n; ++col)
                for (unsigned row = 0; row < m; ++row)
                    c[batch * matrix + col * m + row] = encode_narrow(c_value(batch, row, col), format);
        }
    }
};

inline float expected_d(unsigned slot) {
    if (slot < guards || slot >= guards + batches * matrix)
        return poison;
    const auto output = slot - guards;
    const auto batch = output / matrix, row = output % m, col = (output % matrix) / m;
    return decode_narrow(encode_narrow(alpha * partial(batch, row, col, 0) + beta * c_value(batch, row, col), format),
                         format);
}

inline float expected_workspace(launch route, unsigned slot) {
    const auto rank = slot / tile;
    if (rank >= route.grid || route.begin_block(rank) % 3 == 0)
        return poison;
    // One tile per batch. Native writes groups of eight FP32 entries per lane.
    const auto local = slot % tile;
    const auto serial = (local / 8) % threads, wave = serial / 32, lane = serial % 32;
    const auto row = 16 * (wave % 2) + 8 * (lane / 16) + 32 * (local / 1024) + local % 8;
    const auto col = 16 * (wave / 2) + lane % 16;
    const auto begin = route.begin_block(rank);
    return col < n ? partial(begin / 3, row, col, begin % 3) : 0.0f;
}

}
