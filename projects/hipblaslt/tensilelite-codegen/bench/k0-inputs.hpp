// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../app/k0-configuration.hpp"
#include "../app/k0-conversion-contract.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace k0_bench {

inline constexpr unsigned tile = 32;
inline constexpr unsigned threads = 256;
struct launch_geometry {
    unsigned rows, columns, threads;
    constexpr bool operator==(const launch_geometry&) const = default;
};

constexpr bool valid_gfx1250_geometry(launch_geometry shape) {
    return shape.threads == 128 && (shape.rows == 32 || shape.rows == 64) && (shape.columns == 32 || shape.columns == 64);
}

constexpr bool valid_gfx950_geometry(launch_geometry shape) {
    constexpr std::array configurations{
        tensilelite::app::k0_configuration, tensilelite::app::k0_32x64_configuration, tensilelite::app::k0_32x64_256_configuration,
        tensilelite::app::k0_64x32_256_mfma32_configuration, tensilelite::app::k0_64x64_256_mfma32_configuration,
        tensilelite::app::k0_128x64_512_mfma32_configuration, tensilelite::app::k0_64x128_512_mfma32_configuration,
        tensilelite::app::k0_128x128_512_mfma32_configuration, tensilelite::app::k0_256x128_512_mfma32_configuration,
        tensilelite::app::k0_256x256_1024_mfma32_configuration,
    };
    if (shape.threads == 256 && tensilelite::app::valid_k0_origami_tile(shape.rows, shape.columns))
        return true;
    for (const auto& config : configurations) {
        if (shape == launch_geometry{config.macro_tile[0], config.macro_tile[1], config.max_workgroup_size})
            return true;
    }
    return false;
}

inline constexpr float unwritten = -12345678.0f;

struct workload {
    std::string_view name;
    unsigned m, n, k, batches = 1;
    unsigned extra_stride_a = 0, extra_stride_b = 0;
    unsigned shift_a = 0, shift_b = 0; // FP16 elements.
    float beta = 0, alpha = 1;
    unsigned extra_stride_c = 5, extra_stride_d = 7;
};

inline constexpr workload workloads[] = {
    {"one-tile", 32, 32, 32},
    {"few-tiles", 64, 96, 64},
    {"short-k", 1024, 1024, 32},
    {"aligned", 1024, 1024, 1024},
    {"long-k", 512, 1024, 4096},
    {"large", 4096, 4096, 4096},
    {"m-edge", 1025, 1024, 1024},
    {"n-edge", 1024, 1025, 1024},
    {"k-tail", 1024, 1024, 1025},
    {"odd-a-stride", 1024, 1024, 1024, 1, 1, 0},
    {"odd-b-stride", 1024, 1024, 1024, 1, 0, 1},
    {"shifted-a", 1024, 1024, 1024, 1, 0, 0, 1, 0},
    {"shifted-b", 1024, 1024, 1024, 1, 0, 0, 0, 1},
    {"strided-batches", 256, 320, 512, 8},
    {"beta-active", 1024, 1024, 1024, 1, 0, 0, 0, 0, 1},
};

inline constexpr workload aligned_k_tail{"aligned-k-tail", 1024, 1024, 1025, 1, 4};
inline constexpr workload gfx90a_tail_strides[]{
    {"k-tail-odd-a-stride", 1024, 1024, 1025, 1, 1},
    {"k-tail-odd-b-stride", 1024, 1024, 1025, 1, 0, 1},
};

inline constexpr workload prefetch_workloads[] = {
    {"prefetch-seven-blocks", 64, 64, 224},
    {"prefetch-seven-blocks-tail", 64, 64, 225},
    {"prefetch-shifted-a", 64, 64, 225, 1, 0, 0, 1},
    {"prefetch-shifted-b", 64, 64, 225, 1, 0, 0, 0, 1},
    {"prefetch-odd-strides-and-edges", 65, 67, 225, 2, 1, 1, 0, 0, 2},
};

inline constexpr workload pointer_array_workloads[] = {
    {"pointer-array-batches", 35, 19, 67, 2, 1, 1, 0, 0, 2},
    {"pointer-array-staggered", 64, 47, 1031, 2, 0, 0, 0, 0, 1},
};

inline constexpr workload split_workspace_workloads[] = {
    {"split-workspace-interleaved", 33, 5, 201, 2, 0, 0, 0, 0, 2},
    {"split-workspace-coalesced", 33, 5, 201, 2, 0, 0, 0, 0, 2},
    {"split-workspace-empty-interleaved", 33, 5, 17, 2, 0, 0, 0, 0, 2},
    {"split-workspace-empty-coalesced", 33, 5, 17, 2, 0, 0, 0, 0, 2},
};

inline constexpr workload direct_epilogue_workloads[] = {
    {"direct-epilogue-null-c", 33, 17, 65, 2},
    {"direct-epilogue-null-ab", 33, 17, 65, 2, 0, 0, 0, 0, 2, 0},
    {"direct-epilogue-beta-active", 33, 17, 65, 2, 0, 0, 0, 0, 2},
};

// Offsets are from the independent original K0 ELF metadata. The final words
// are unused by the ordinary strided launch and stay zero.
struct alignas(8) launch_args {
    std::uint32_t header = 0, gsu = 1, wgm = 0, groups;
    std::uint32_t m, n, batches, k;
    std::uint64_t a = 0, b = 0;
    std::uint32_t stride_a, batch_a, stride_b, batch_b;
    float alpha = 1, beta;
    std::uint64_t d = 0, c = 0;
    std::uint32_t stride_d, batch_d, stride_c, batch_c;
    std::array<std::uint32_t, 18> optional{};
};

static_assert(std::endian::native == std::endian::little && sizeof(void*) == 8);
static_assert(sizeof(launch_args) == 176 && alignof(launch_args) == 8);
static_assert(offsetof(launch_args, groups) == 12 && offsetof(launch_args, m) == 16);
static_assert(offsetof(launch_args, a) == 32 && offsetof(launch_args, b) == 40);
static_assert(offsetof(launch_args, stride_a) == 48 && offsetof(launch_args, batch_a) == 52);
static_assert(offsetof(launch_args, stride_b) == 56 && offsetof(launch_args, batch_b) == 60);
static_assert(offsetof(launch_args, alpha) == 64 && offsetof(launch_args, beta) == 68);
static_assert(offsetof(launch_args, d) == 72 && offsetof(launch_args, c) == 80);
static_assert(offsetof(launch_args, stride_d) == 88 && offsetof(launch_args, batch_d) == 92);
static_assert(offsetof(launch_args, stride_c) == 96 && offsetof(launch_args, batch_c) == 100);
static_assert(offsetof(launch_args, optional) == 104);

struct epilogue_arguments {
    std::uint64_t scale = 0, bias = 0;
    std::uint32_t bias_type = 0, bias_stride = 0;
    float activation_alpha = 0, activation_beta = 0;
    std::uint32_t activation_type = 0;
};

inline constexpr std::size_t epilogue_bytes =
    offsetof(epilogue_arguments, activation_type) + sizeof(epilogue_arguments::activation_type);
static_assert(offsetof(epilogue_arguments, bias) == 8 &&
              offsetof(epilogue_arguments, bias_type) == 16 &&
              offsetof(epilogue_arguments, bias_stride) == 20 &&
              offsetof(epilogue_arguments, activation_alpha) == 24 &&
              offsetof(epilogue_arguments, activation_beta) == 28 &&
              epilogue_bytes == 36);

inline void store_epilogue(launch_args& packet, const epilogue_arguments& fields) {
    std::memcpy(packet.optional.data(), &fields, epilogue_bytes);
}

inline epilogue_arguments read_epilogue(const launch_args& packet) {
    epilogue_arguments fields;
    auto bytes = std::as_writable_bytes(std::span{&fields, 1});
    std::memcpy(bytes.data(), packet.optional.data(), epilogue_bytes);
    return fields;
}

inline constexpr std::array<std::uint64_t, 4> pointer_array_byte_offsets{4, 8, 16, 12}; // A, B, C, D.

inline launch_args pointer_array_packet(launch_args packet, const std::array<std::uint64_t, 4>& tables,
                                        unsigned stagger = 0) {
    packet.header = 3u << 30;
    packet.gsu |= stagger << 16;
    packet.a = tables[0];
    packet.b = tables[1];
    packet.c = tables[2];
    packet.d = tables[3];
    packet.batch_a = packet.batch_b = packet.batch_c = packet.batch_d = 0;
    constexpr std::array offsets{156, 164, 148, 140};
    for (std::size_t i = 0; i < offsets.size(); ++i)
        std::memcpy(reinterpret_cast<std::byte*>(&packet) + offsets[i],
                    &pointer_array_byte_offsets[i], sizeof(std::uint64_t));
    return packet;
}

constexpr int a_value(unsigned batch, unsigned row, unsigned k) {
    return static_cast<int>((7 * batch + 3 * row + k) % 9) - 4;
}

constexpr int b_value(unsigned batch, unsigned k, unsigned column) {
    return static_cast<int>((5 * batch + 4 * k + 3 * column) % 11) - 5;
}

constexpr int c_value(unsigned batch, unsigned row, unsigned column) {
    return static_cast<int>((3 * batch + column + 2 * row) % 7) - 3;
}

constexpr std::uint16_t half_bits(int value) {
    constexpr std::array<std::uint16_t, 11> bits{
        0xc500, 0xc400, 0xc200, 0xc000, 0xbc00, 0, 0x3c00, 0x4000, 0x4200, 0x4400, 0x4500};
    return bits[value + 5];
}

struct problem {
    launch_args args{};
    std::vector<std::uint16_t> a, b;
    std::vector<float> c, expected;

    explicit problem(const workload& size) {
        args.m = size.m;
        args.n = size.n;
        args.k = size.k;
        args.batches = size.batches;
        args.groups = ((size.m + tile - 1) / tile) * ((size.n + tile - 1) / tile) * size.batches;
        args.stride_a = ((size.k + 3) / 4) * 4 + size.extra_stride_a;
        args.stride_b = ((size.n + 3) / 4) * 4 + size.extra_stride_b;
        args.stride_c = size.m + size.extra_stride_c;
        args.stride_d = size.m + size.extra_stride_d;
        args.batch_a = args.stride_a * size.m + 8;
        args.batch_b = args.stride_b * size.k + 12;
        args.batch_c = args.stride_c * size.n + 16;
        args.batch_d = args.stride_d * size.n + 24;
        args.alpha = size.alpha;
        args.beta = size.beta;
        a.assign(args.batch_a * size.batches, half_bits(5));
        b.assign(args.batch_b * size.batches, half_bits(-5));
        c.assign(args.batch_c * size.batches, 5.0f);
        expected.assign(args.batch_d * size.batches, unwritten);
        for (unsigned batch = 0; batch < size.batches; ++batch) {
            for (unsigned row = 0; row < size.m; ++row)
                for (unsigned k = 0; k < size.k; ++k)
                    a[batch * args.batch_a + row * args.stride_a + k] = half_bits(a_value(batch, row, k));
            for (unsigned k = 0; k < size.k; ++k)
                for (unsigned col = 0; col < size.n; ++col)
                    b[batch * args.batch_b + k * args.stride_b + col] = half_bits(b_value(batch, k, col));

            // A repeats every nine rows and B every eleven columns. Reuse
            // those independent dot products, including every K contribution.
            int dot[9][11]{};
            for (unsigned row = 0; row < 9; ++row)
                for (unsigned col = 0; col < 11; ++col)
                    for (unsigned k = 0; k < size.k; ++k)
                        dot[row][col] += a_value(batch, row, k) * b_value(batch, k, col);
            for (unsigned col = 0; col < size.n; ++col)
                for (unsigned row = 0; row < size.m; ++row) {
                    const auto c_index = batch * args.batch_c + col * args.stride_c + row;
                    const auto d_index = batch * args.batch_d + col * args.stride_d + row;
                    c[c_index] = c_value(batch, row, col);
                    expected[d_index] = args.alpha * dot[row % 9][col % 11] + args.beta * c[c_index];
                }
        }
    }
};

inline std::uint16_t encode_narrow(float value, tensilelite::codegen::k0_output_format format)
{
    if (format == tensilelite::codegen::k0_output_format::f16)
        return std::bit_cast<std::uint16_t>(static_cast<_Float16>(value));
    const auto bits = std::bit_cast<std::uint32_t>(value);
    return static_cast<std::uint16_t>((bits + 0x7fff + ((bits >> 16) & 1)) >> 16);
}

inline float decode_narrow(std::uint16_t bits, tensilelite::codegen::k0_output_format format)
{
    if (format == tensilelite::codegen::k0_output_format::f16)
        return static_cast<float>(std::bit_cast<_Float16>(bits));
    return std::bit_cast<float>(static_cast<std::uint32_t>(bits) << 16);
}

inline void encode_bf16_inputs(problem& data)
{
    for (auto* values : {&data.a, &data.b})
        for (auto& bits : *values)
            bits = encode_narrow(decode_narrow(bits, tensilelite::codegen::k0_output_format::f16), tensilelite::codegen::k0_output_format::bf16);
}

inline void pack_operands(problem& data, const workload& workload, tensilelite::kernel::operand_layout layout)
{
    using tensilelite::kernel::contiguous_axis;
    auto& args = data.args;
    const auto transpose_storage = [&](auto& values, unsigned& stride, unsigned& batch_stride,
                                       unsigned outer, unsigned inner, unsigned padding) {
        const auto new_stride = ((outer + 3) / 4) * 4 + padding;
        const auto new_batch = new_stride * inner + 16;
        std::vector<std::uint16_t> packed(new_batch * args.batches, half_bits(5));
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned i = 0; i < outer; ++i)
                for (unsigned j = 0; j < inner; ++j)
                    packed[batch * new_batch + j * new_stride + i] =
                        values[batch * batch_stride + i * stride + j];
        values = std::move(packed);
        stride = new_stride;
        batch_stride = new_batch;
    };
    if (layout.a == contiguous_axis::free)
        transpose_storage(data.a, args.stride_a, args.batch_a, args.m, args.k, workload.extra_stride_a);
    if (layout.b == contiguous_axis::reduction)
        transpose_storage(data.b, args.stride_b, args.batch_b, args.k, args.n, workload.extra_stride_b);
}

inline auto split_workspace_output_request(const launch_args& packet, std::uint64_t workspace,
                                           tensilelite::codegen::k0_output_format output,
                                           unsigned split_count = 2) {
    return tensilelite::codegen::K0OutputRequest{
        packet.m, packet.n, packet.batches, split_count,
        {packet.d, packet.stride_d, packet.batch_d}, {packet.c, packet.stride_c, packet.batch_c},
        workspace, 0, 0, 0, packet.alpha, packet.beta, 0, 0, 0, 0, 0, output};
}

inline auto split_workspace_dispatch(const launch_args& packet, std::uint64_t workspace,
                                     tensilelite::codegen::k0_output_format output =
                                         tensilelite::codegen::k0_output_format::f32,
                                     unsigned split_count = 2) {
    return tensilelite::codegen::describe_k0_output_dispatch(
        split_workspace_output_request(packet, workspace, output, split_count));
}

inline launch_args split_workspace_packet(
    launch_args packet, std::uint64_t workspace, bool coalesced, unsigned split_count = 2,
    bool round_robin = false,
    tensilelite::codegen::k0_output_format output = tensilelite::codegen::k0_output_format::f32) {
    const auto request = split_workspace_output_request(packet, workspace, output, split_count);
    const auto matrix = tensilelite::codegen::describe_k0_workspace(request).matrix;
    packet.gsu = split_count | (coalesced ? 0x8000u : 0u) | (round_robin ? 0x4000u : 0u);
    packet.groups *= split_count;
    packet.d = packet.c = matrix.address;
    packet.stride_d = packet.stride_c = matrix.column_stride;
    packet.batch_d = packet.batch_c = matrix.batch_stride;
    return packet;
}

struct split_workspace_reference {
    const std::size_t plane;
    const unsigned split_count;
    std::vector<float> values;

    split_workspace_reference(const launch_args& args, bool coalesced, unsigned depth = 32,
                              unsigned splits = 2)
        : plane(std::size_t(args.m) * args.n * args.batches), split_count(splits),
          values(split_count * plane) {
        if (coalesced && split_count != 2)
            throw std::invalid_argument("The coalesced fixture checks two splits");
        const unsigned blocks = args.k / depth;
        const unsigned midpoint = (blocks + 1) / 2;
        const unsigned tail_owner = coalesced ? (blocks != 0) : blocks % split_count;
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned col = 0; col < args.n; ++col)
                for (unsigned row = 0; row < args.m; ++row) {
                    const auto slot = (std::size_t(batch) * args.n + col) * args.m + row;
                    for (unsigned k = 0; k < args.k; ++k) {
                        const unsigned block = k / depth;
                        const unsigned split = block == blocks ? tail_owner
                            : coalesced ? (block >= midpoint) : block % split_count;
                        values[split * plane + slot] += a_value(batch, row, k) * b_value(batch, k, col);
                    }
                }
    }

    void finish(const problem& data, std::span<const float> workspace, std::span<float> output) const {
        const auto& args = data.args;
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned col = 0; col < args.n; ++col)
                for (unsigned row = 0; row < args.m; ++row) {
                    const auto slot = (std::size_t(batch) * args.n + col) * args.m + row;
                    const auto d = std::size_t(batch) * args.batch_d + col * args.stride_d + row;
                    const auto c = std::size_t(batch) * args.batch_c + col * args.stride_c + row;
                    auto sum = workspace[slot];
                    for (unsigned split = 1; split < split_count; ++split)
                        sum += workspace[split * plane + slot];
                    output[d] = args.alpha * sum + args.beta * data.c[c];
                }
    }
};

}
