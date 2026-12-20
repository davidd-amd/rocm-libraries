// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "stream-k-inputs.hpp"

#include <stdexcept>

namespace k0_bench::gfx1250_row246 {

inline constexpr unsigned m = 32, n = 32, parts = 8, threads = 128;
inline constexpr float poison = -321.0f;
inline constexpr auto format = tensilelite::codegen::k0_output_format::f16;
inline constexpr unsigned block_depth = 64;
inline constexpr std::uint32_t identity_mapping = (1u << 10) | 1u;

struct parallel_profile {
    std::string_view option;
    std::array<unsigned, 2> matrix;
    tensilelite::stream_k::words schedule;
    const char* llvm_main;
    std::string_view converter;
    unsigned converter_groups = 4;
    unsigned tail_k = 0;
    std::array<bool, 2> dense_operands{};
    std::string_view report_prefix = "row246";

    constexpr unsigned padded_operand_stride() const { return schedule.iterations_per_tile * block_depth; }
    constexpr unsigned k_elements() const { return tail_k ? tail_k : padded_operand_stride(); }
    constexpr std::array<unsigned, 2> operand_strides() const {
        const auto padded = padded_operand_stride();
        return {dense_operands[0] ? k_elements() : padded, dense_operands[1] ? k_elements() : padded};
    }
    constexpr unsigned split_count() const { return schedule.stream_tiles; }
};

inline constexpr std::array dense_operand_cases{
    std::array{false, false}, std::array{true, true}, std::array{true, false}, std::array{false, true},
};

constexpr auto operand_stride_cases(const parallel_profile& profile) {
    return std::span{dense_operand_cases}.first(profile.tail_k ? dense_operand_cases.size() : 1);
}

inline constexpr std::array parallel_profiles{
    parallel_profile{"--gfx1250-row246-parallel", {m, n}, {64, 0x04000000u, 0, 8, parts, parts},
        "tensilelite_stream_k_static_wmma_parallel_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1"},
    parallel_profile{"--gfx1250-row246-parallel12", {m, n}, {96, 0xaaaaaaabu, 6, 8, 12, 12},
        "tensilelite_stream_k_static_wmma_parallel12_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1"},
    parallel_profile{"--gfx1250-row246-parallel16", {m, n}, {128, 0x02000000u, 0, 8, 16, 16},
        "tensilelite_stream_k_static_wmma_parallel16_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1"},
    parallel_profile{"--gfx1250-row246-parallel64", {64, 64}, {64, 0x04000000u, 0, 8, 32, 8},
        "tensilelite_stream_k_static_wmma_parallel_64x64_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW4"},
    parallel_profile{"--gfx1250-row246-parallel96", {96, 32}, {64, 0x04000000u, 0, 8, 24, 8},
        "tensilelite_stream_k_static_wmma_parallel_96x32_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW4", 3},
    parallel_profile{"--gfx1250-row246-parallel63", {32, 63}, {64, 0x04000000u, 0, 8, 16, 8},
        "tensilelite_stream_k_static_wmma_parallel_32x63_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1", 8},
    parallel_profile{"--gfx1250-row246-parallel63x33", {63, 33}, {64, 0x04000000u, 0, 8, 32, 8},
        "tensilelite_stream_k_static_wmma_parallel_63x33_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1", 9},
    parallel_profile{"--gfx1250-row246-parallel-k4097", {32, 32}, {65, 0xfc0fc0fdu, 6, 8, 8, 8},
        "tensilelite_stream_k_static_wmma_parallel_k4097_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1", 4, 4097},
    parallel_profile{"--gfx1250-row246-parallel12-k6145", {32, 32}, {97, 0x51d07eafu, 0x80000007u, 8, 12, 12},
        "tensilelite_stream_k_static_wmma_parallel12_k6145_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1", 4, 6145},
    parallel_profile{"--gfx1250-row246-parallel16-k8193", {32, 32}, {129, 0x0fe03f81u, 3, 8, 16, 16},
        "tensilelite_stream_k_static_wmma_parallel16_k8193_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1", 4, 8193},
    parallel_profile{"--gfx1250-row246-parallel17-k8641", {32, 32}, {136, 0xf0f0f0f1u, 7, 8, 17, 17},
        "tensilelite_stream_k_static_wmma_parallel17_k8641_kk", "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1", 4, 8641},
};

inline constexpr parallel_profile row641_parallel{
    .option = "--gfx1250-row641-parallel19",
    .matrix = {32, 146},
    .schedule = {161, 0xcb8727c1u, 7, 8, 95, 19},
    .llvm_main = "tensilelite_stream_k_static_wmma_parallel_32x146_k10243_kk",
    .converter = "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW4",
    .converter_groups = 5,
    .tail_k = 10243,
    .report_prefix = "row641",
};

constexpr const parallel_profile* find_parallel_profile(std::string_view option) {
    if (option == row641_parallel.option)
        return &row641_parallel;
    for (const auto& profile : parallel_profiles)
        if (profile.option == option)
            return &profile;
    return nullptr;
}

struct fixture {
    std::vector<std::uint16_t> a, b, c;
    std::vector<float> workspace;
    std::vector<std::uint16_t> d;

    explicit fixture(const parallel_profile& profile)
        : a(profile.matrix[0] * profile.operand_strides()[0]), b(profile.matrix[1] * profile.operand_strides()[1]),
          c(profile.matrix[0] * profile.matrix[1]), workspace(profile.split_count() * c.size()), d(c.size()) {
        const auto [m, n] = profile.matrix;
        const auto k_elements = profile.k_elements();
        const auto [stride_a, stride_b] = profile.operand_strides();
        const auto split_count = profile.split_count();
        const auto plane = m * n;
        const auto left = [](unsigned part, unsigned row, unsigned endpoint) {
            return float((part + 1) * (endpoint + 1) + row % 4);
        };
        const auto right = [](unsigned part, unsigned row, unsigned col, unsigned endpoint) {
            return float(1 + part + row + 2 * col + 3 * endpoint) / 32;
        };
        const unsigned base_blocks = profile.schedule.iterations_per_tile / split_count;
        const unsigned extra_blocks = profile.schedule.iterations_per_tile % split_count;
        const unsigned full_k = k_elements / block_depth * block_depth;
        // Mark both ends of every interval so a wrong split or a truncated interval changes its plane.
        for (unsigned part = 0; part < split_count; ++part) {
            const auto first = (part * base_blocks + std::min(part, extra_blocks)) * block_depth;
            const auto end = first + (base_blocks + (part < extra_blocks)) * block_depth;
            const auto full_end = std::min(full_k, end);
            for (unsigned endpoint = 0; endpoint < 2; ++endpoint)
                for (unsigned row = 0; row < m; ++row) {
                    const unsigned at = (endpoint ? full_end - m : first) + row;
                    a[stride_a * row + at] = encode_narrow(left(part, row, endpoint), format);
                    for (unsigned col = 0; col < n; ++col) {
                        const auto value = right(part, row, col, endpoint);
                        b[stride_b * col + at] = encode_narrow(value, format);
                        workspace[part * plane + col * m + row] += left(part, row, endpoint) * value;
                    }
                }
            // Distinct markers cover every live element in the final partial K block.
            for (unsigned at = full_k; end > full_k && at < k_elements; ++at)
                for (unsigned row = 0; row < m; ++row) {
                    const auto tail = at - full_k;
                    const auto value_a = left(part, row, 2 + tail);
                    a[stride_a * row + at] = encode_narrow(value_a, format);
                    for (unsigned col = 0; col < n; ++col) {
                        const auto value_b = float(1 + col + 2 * tail) / 16;
                        b[stride_b * col + at] = encode_narrow(value_b, format);
                        workspace[part * plane + col * m + row] += value_a * value_b;
                    }
                }
        }
        // Padding is mapped but outside logical K. Nonzero padding detects a missing mask.
        const auto padding = encode_narrow(7.0f, format);
        const auto fill_padding = [&](std::vector<std::uint16_t>& operand, unsigned extent, unsigned stride) {
            if (stride > k_elements)
                for (unsigned index = 0; index < extent; ++index)
                    std::fill_n(operand.begin() + index * stride + k_elements, stride - k_elements, padding);
        };
        fill_padding(a, m, stride_a);
        fill_padding(b, n, stride_b);
        for (unsigned col = 0; col < n; ++col)
            for (unsigned row = 0; row < m; ++row) {
                const unsigned slot = m * col + row;
                const float input_c = float((row ^ col) % 4);
                c[slot] = encode_narrow(input_c, format);
                float sum = 0;
                for (unsigned part = 0; part < split_count; ++part)
                    sum += workspace[part * plane + slot];
                d[slot] = encode_narrow(0.5f * sum + 0.25f * input_c, format);
            }
    }
};

inline launch_args arguments(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d,
                             const parallel_profile& profile) {
    const auto [m, n] = profile.matrix;
    const auto k_elements = profile.k_elements();
    const auto [stride_a, stride_b] = profile.operand_strides();
    launch_args args{};
    args.m = m;
    args.n = n;
    args.k = k_elements;
    args.batches = 1;
    args.a = a;
    args.b = b;
    args.c = c;
    args.d = d;
    args.stride_a = stride_a;
    args.stride_b = stride_b;
    args.batch_a = m * stride_a;
    args.batch_b = n * stride_b;
    args.stride_c = args.stride_d = m;
    args.batch_c = args.batch_d = m * n;
    args.alpha = 0.5f;
    args.beta = 0.25f;
    return args;
}

inline auto output_dispatch(const launch_args& args, std::uint64_t workspace, const parallel_profile& profile) {
    auto output = tensilelite::codegen::describe_k0_output_dispatch(
        split_workspace_output_request(args, workspace, format, profile.split_count()));
    const auto bytes_per_split = sizeof(float) * profile.matrix[0] * profile.matrix[1];
    if (!output.after_gemm || output.gemm_c.address != workspace || output.gemm_d.address != workspace
        || output.after_gemm->symbol != profile.converter || output.after_gemm->work_groups != profile.converter_groups
        || output.after_gemm->bytes_per_split != bytes_per_split)
        throw std::runtime_error("row246 parallel output does not match the pinned workspace and converter");
    return output;
}

inline launch_args bind_workspace(launch_args args, const tensilelite::codegen::K0OutputDispatch& output) {
    args.c = output.gemm_c.address;
    args.d = output.gemm_d.address;
    args.stride_c = output.gemm_c.column_stride;
    args.stride_d = output.gemm_d.column_stride;
    args.batch_c = output.gemm_c.batch_stride;
    args.batch_d = output.gemm_d.batch_stride;
    return args;
}

inline auto pack_gemm(const launch_args& args, std::uint64_t workspace,
                      const tensilelite::stream_k::words& words, std::uint64_t flags = 0) {
    return stream_k::pack_launch(args, std::as_bytes(std::span(&words, 1)),
                                 words.workgroups, identity_mapping, flags, workspace);
}

}
