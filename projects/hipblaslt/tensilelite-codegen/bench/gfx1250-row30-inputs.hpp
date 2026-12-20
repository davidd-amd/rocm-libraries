// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "stream-k-inputs.hpp"

namespace k0_bench::gfx1250_row30 {

inline constexpr unsigned m = 128, n = 24, k = 64, batches = 128;
inline constexpr unsigned grid = 2 * batches, threads = 128, guards = 8;
inline constexpr unsigned matrix = m * n;
inline constexpr float alpha = 0.5f, beta = 0.25f, poison = -321.0f;
inline constexpr std::uint32_t flag_canary = 0x5a5aa5a5;
inline constexpr auto format = tensilelite::codegen::k0_output_format::f16;
inline constexpr tensilelite::stream_k::words schedule{1, 0, 0x80000000u, 1, grid, grid};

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

inline unsigned a_k(unsigned batch, unsigned row) { return (row + 3 * batch) % k; }
inline float a_value(unsigned batch, unsigned row) { return float(1 + batch % 8 + row / 8); }
inline float b_value(unsigned batch, unsigned col, unsigned inner) {
    return float(1 + batch / 8 + col % 7 + inner % 11);
}
inline float c_value(unsigned batch, unsigned row, unsigned col) { return float((batch ^ row ^ col) & 7); }

struct fixture {
    std::vector<std::uint16_t> a, b, c;
    fixture() : a(m * k * batches), b(k * n * batches), c(matrix * batches) {
        for (unsigned batch = 0; batch < batches; ++batch) {
            for (unsigned row = 0; row < m; ++row)
                a[batch * m * k + a_k(batch, row) * m + row] = encode_narrow(a_value(batch, row), format);
            for (unsigned col = 0; col < n; ++col) {
                for (unsigned inner = 0; inner < k; ++inner)
                    b[batch * n * k + col * k + inner] = encode_narrow(b_value(batch, col, inner), format);
                for (unsigned row = 0; row < m; ++row)
                    c[batch * matrix + col * m + row] = encode_narrow(c_value(batch, row, col), format);
            }
        }
    }
};

inline unsigned workgroup_for(unsigned output) {
    return 2 * (output / matrix) + (output % m) / 64;
}

inline std::uint16_t expected_d(unsigned output) {
    const unsigned batch = output / matrix, col = (output / m) % n, row = output % m;
    return encode_narrow(alpha * a_value(batch, row) * b_value(batch, col, a_k(batch, row))
                             + beta * c_value(batch, row, col), format);
}

}
