// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "stream-k-inputs.hpp"

namespace k0_bench::gfx1250_row246 {

inline constexpr unsigned m = 32, n = 32, k = 4096, parts = 8, threads = 128;
inline constexpr unsigned plane = m * n;
inline constexpr float poison = -321.0f;
inline constexpr auto format = tensilelite::codegen::k0_output_format::f16;
inline constexpr tensilelite::stream_k::words schedule{64, 0x04000000u, 0, 8, parts, parts};
inline constexpr std::uint32_t identity_mapping = (1u << 10) | 1u;
inline constexpr char llvm_main_symbol[] = "tensilelite_stream_k_static_wmma_parallel_kk";

struct fixture {
    std::vector<std::uint16_t> a = std::vector<std::uint16_t>(m * k);
    std::vector<std::uint16_t> b = std::vector<std::uint16_t>(n * k);
    std::vector<std::uint16_t> c = std::vector<std::uint16_t>(plane);
    std::vector<float> workspace = std::vector<float>(parts * plane);
    std::vector<std::uint16_t> d = std::vector<std::uint16_t>(plane);

    fixture() {
        const auto left = [](unsigned part, unsigned row, unsigned endpoint) {
            return float((part + 1) * (endpoint + 1) + row % 4);
        };
        const auto right = [](unsigned part, unsigned row, unsigned col, unsigned endpoint) {
            return float(1 + part + row + 2 * col + 3 * endpoint) / 32;
        };
        constexpr unsigned part_k = k / parts;
        // Mark both ends of every interval so a wrong split or a truncated interval changes its plane.
        for (unsigned part = 0; part < parts; ++part)
            for (unsigned endpoint = 0; endpoint < 2; ++endpoint)
                for (unsigned row = 0; row < m; ++row) {
                    const unsigned block = part * part_k + (endpoint ? part_k - m : 0);
                    a[k * row + block + row] = encode_narrow(left(part, row, endpoint), format);
                    for (unsigned col = 0; col < n; ++col) {
                        const auto value = right(part, row, col, endpoint);
                        b[k * col + block + row] = encode_narrow(value, format);
                        workspace[part * plane + col * m + row] += left(part, row, endpoint) * value;
                    }
                }
        for (unsigned col = 0; col < n; ++col)
            for (unsigned row = 0; row < m; ++row) {
                const unsigned slot = m * col + row;
                const float input_c = float((row ^ col) % 4);
                c[slot] = encode_narrow(input_c, format);
                float sum = 0;
                for (unsigned part = 0; part < parts; ++part)
                    sum += workspace[part * plane + slot];
                d[slot] = encode_narrow(0.5f * sum + 0.25f * input_c, format);
            }
    }
};

inline launch_args arguments(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d) {
    launch_args args{};
    args.m = m;
    args.n = n;
    args.k = k;
    args.batches = 1;
    args.a = a;
    args.b = b;
    args.c = c;
    args.d = d;
    args.stride_a = args.stride_b = k;
    args.batch_a = m * k;
    args.batch_b = n * k;
    args.stride_c = args.stride_d = m;
    args.batch_c = args.batch_d = plane;
    args.alpha = 0.5f;
    args.beta = 0.25f;
    return args;
}

inline auto output_dispatch(const launch_args& args, std::uint64_t workspace) {
    return tensilelite::codegen::describe_k0_output_dispatch(
        split_workspace_output_request(args, workspace, format, parts));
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
                      const tensilelite::stream_k::words& words = schedule, std::uint64_t flags = 0) {
    return stream_k::pack_launch(args, std::as_bytes(std::span(&words, 1)),
                                 parts, identity_mapping, flags, workspace);
}

}
