// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-inputs.hpp"

#include <cmath>

namespace k1_bench {

enum class fp8_operand { a, b };

struct mixed_fp8_geometry {
    k0_bench::launch_geometry launch;
    unsigned depth;
    tensilelite::kernel::contiguous_axis b_axis = tensilelite::kernel::contiguous_axis::reduction;
};

inline constexpr mixed_fp8_geometry fp8_16x16_mn{{16, 16, 64}, 32, tensilelite::kernel::contiguous_axis::free};
inline constexpr mixed_fp8_geometry fp8_32x16{{32, 16, 128}, 64};
inline constexpr mixed_fp8_geometry fp8_64x16{{64, 16, 256}, 128};
inline constexpr std::array fp8_row35_cases{
    std::array{32u, 16u, 64u, 1u}, std::array{40u, 19u, 129u, 2u},
};
inline constexpr std::array fp8_row35_scales{0.75f, -0.5f, 0.5f, 2.0f};
inline constexpr float fp8_output_sentinel = -256.0f;
inline constexpr unsigned fp8_d_guard_elements = 8;

inline float decode_fp8_fnuz(std::uint8_t value) {
    if (value == 0x80)
        return std::numeric_limits<float>::quiet_NaN();
    const unsigned exponent = (value >> 3) & 0xf, fraction = value & 7;
    const float decoded = exponent == 0
        ? std::ldexp(static_cast<float>(fraction), -10)
        : std::ldexp(static_cast<float>(8 + fraction), static_cast<int>(exponent) - 11);
    return (value & 0x80) ? -decoded : decoded;
}

struct fp8_output_point {
    std::size_t slot;
    unsigned batch, row;
    float dot, c;
};

struct fp8_fixture_inputs {
    using format = tensilelite::codegen::k0_output_format;
    static constexpr auto half = format::f16;

    fp8_operand operand;
    k0_bench::launch_args args;
    std::vector<std::uint8_t> a_narrow, b_narrow;
    std::vector<std::uint16_t> a_half, b_half, c;
    std::vector<fp8_output_point> output;

    fp8_fixture_inputs(fp8_operand operand, std::array<unsigned, 4> shape, mixed_fp8_geometry geometry,
                       bool order_probe = false)
        : operand(operand) {
        const auto [m, n, k, batches] = shape;
        const auto rows = geometry.launch.rows, columns = geometry.launch.columns;
        const unsigned tile_k = (k + geometry.depth - 1) / geometry.depth * geometry.depth;
        const bool b_contiguous_n = geometry.b_axis == tensilelite::kernel::contiguous_axis::free;
        const unsigned groups = ((m + rows - 1) / rows) * ((n + columns - 1) / columns) * batches;
        args = {
            .groups=groups, .m=m, .n=n, .batches=batches, .k=k,
            .stride_a=m, .batch_a=m*tile_k + 32, .stride_b=b_contiguous_n ? n : tile_k, .batch_b=n*tile_k + 32,
            .alpha=order_probe ? std::bit_cast<float>(0x3fa014c1u) : 1.25f, .beta=0.5f,
            .stride_d=m + 8, .batch_d=(m + 8)*n + 16, .stride_c=m + 4, .batch_c=(m + 4)*n + 16,
        };
        const auto b_index = [&](unsigned batch, unsigned column, unsigned reduction) {
            return batch*args.batch_b + (b_contiguous_n ? column + reduction*args.stride_b
                                                        : reduction + column*args.stride_b);
        };
        a_narrow.resize(args.batch_a*batches);
        b_narrow.resize(args.batch_b*batches);
        a_half.resize(a_narrow.size());
        b_half.resize(b_narrow.size());
        c.resize(args.batch_c*batches, k0_bench::encode_narrow(fp8_output_sentinel, half));
        const auto logical_half = [&](unsigned batch, unsigned free, unsigned reduction) {
            if (order_probe)
                return free == 0 && reduction == 0 ? 1.0f : 0.0f;
            return 0.125f * static_cast<float>(
                static_cast<int>((batch*7 + free*5 + reduction*3 + free*reduction) % 17) - 8);
        };
        constexpr std::array<std::uint8_t, 13> codes{0x00, 0x08, 0x0a, 0x0e, 0x12, 0x40, 0x4e,
                                                    0x51, 0x58, 0x88, 0x8a, 0xc2, 0xd1};
        const auto storage_byte = [&](unsigned free, unsigned reduction, unsigned fixture_index) {
            if (order_probe)
                return static_cast<std::uint8_t>(free == 0 && reduction == 0 ? 0x40 : 0);
            return codes[fixture_index % codes.size()];
        };
        for (unsigned batch = 0; batch < batches; ++batch) {
            for (unsigned row = 0; row < m; ++row)
                for (unsigned reduction = 0; reduction < k; ++reduction) {
                    const auto index = batch*args.batch_a + row + reduction*m;
                    a_narrow[index] = storage_byte(row, reduction, batch*11 + row*3 + reduction*7 + row*reduction);
                    a_half[index] = k0_bench::encode_narrow(logical_half(batch, row, reduction), half);
                }
            for (unsigned column = 0; column < n; ++column)
                for (unsigned reduction = 0; reduction < k; ++reduction) {
                    const auto index = b_index(batch, column, reduction);
                    b_narrow[index] = storage_byte(column, reduction,
                                                   batch*9 + column*5 + reduction*7 + column*reduction);
                    b_half[index] = k0_bench::encode_narrow(logical_half(batch, column, reduction), half);
                }
        }
        output.reserve(std::size_t{m} * n * batches);
        for (unsigned batch = 0; batch < batches; ++batch)
            for (unsigned column = 0; column < n; ++column)
                for (unsigned row = 0; row < m; ++row) {
                    float dot = 0;
                    for (unsigned reduction = 0; reduction < k; ++reduction) {
                        const auto a = operand == fp8_operand::a
                            ? decode_fp8_fnuz(a_narrow[batch*args.batch_a + row + reduction*m])
                            : logical_half(batch, row, reduction);
                        const auto b = operand == fp8_operand::b
                            ? decode_fp8_fnuz(b_narrow[b_index(batch, column, reduction)])
                            : logical_half(batch, column, reduction);
                        dot += a*b;
                    }
                    const float previous = order_probe && row == 0 && column == 0
                        ? 0.0f : k0_bench::c_value(batch, row, column);
                    c[batch*args.batch_c + row + column*args.stride_c] = k0_bench::encode_narrow(previous, half);
                    const auto slot = fp8_d_guard_elements + batch*args.batch_d + row + column*args.stride_d;
                    output.push_back({slot, batch, row, dot, previous});
                }
    }

    std::span<const std::byte> a_bytes(bool narrow = true) const {
        return narrow && operand == fp8_operand::a ? std::as_bytes(std::span(a_narrow)) :
                                                     std::as_bytes(std::span(a_half));
    }

    std::span<const std::byte> b_bytes(bool narrow = true) const {
        return narrow && operand == fp8_operand::b ? std::as_bytes(std::span(b_narrow)) :
                                                     std::as_bytes(std::span(b_half));
    }

    std::size_t output_slots() const {
        return std::size_t{args.batch_d} * args.batches + 2 * fp8_d_guard_elements;
    }
};

}
