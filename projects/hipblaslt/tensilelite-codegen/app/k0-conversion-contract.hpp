// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace tensilelite::codegen
{
struct K0MatrixOutput
{
    std::uint64_t address;
    std::uint32_t column_stride;
    std::uint32_t batch_stride;
};

enum class k0_output_format { f32, f16, bf16 };

inline constexpr std::string_view fp16_static_parallel_converter =
    "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1";
inline constexpr std::string_view fp16_static_parallel_converter16 =
    "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1";

constexpr bool k0_static_parallel_split_count(unsigned count) {
    return count == 8 || count == 12 || count == 16 || count == 17;
}

constexpr std::array<std::string_view, 3> k0_conversion_symbols(k0_output_format format,
                                                                std::uint32_t split_count = 2) {
    if (format == k0_output_format::f16 && split_count == 4)
        return {"Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU4_VW1",
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU4_VW2",
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU4_VW4"};
    if (format == k0_output_format::f16 && split_count == 8)
        return {fp16_static_parallel_converter,
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW2",
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW4"};
    if (format == k0_output_format::f16 && (split_count == 12 || split_count == 16 || split_count == 17 || split_count == 19))
        return {fp16_static_parallel_converter16,
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW2",
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW4"};
    if (split_count != 2)
        throw std::invalid_argument("unsupported K0 converter split count");
    switch (format) {
    case k0_output_format::f32:
        return {"Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1",
                "Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW2",
                "Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW4"};
    case k0_output_format::f16:
        return {"Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1",
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW2",
                "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW4"};
    case k0_output_format::bf16:
        return {"Cijk_SB_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1",
                "Cijk_SB_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW2",
                "Cijk_SB_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW4"};
    }
    throw std::invalid_argument("unsupported K0 converter output format");
}

struct K0OutputRequest
{
    std::uint32_t m, n, batches;
    std::uint32_t split_count;
    K0MatrixOutput d, c;
    std::uint64_t workspace, bias, scale_alpha_vector;
    std::uint32_t bias_batch_stride;
    float alpha, beta;
    float activation_alpha, activation_beta;
    std::uint32_t activation_type;
    std::int64_t batch_offset_d, batch_offset_c;
    k0_output_format output_format = k0_output_format::f32;
};

// These fields reproduce the by-value strided F32-bias helper signature in
// KernelWriterConversion.py; the host appends the last four fields separately.
struct K0ConversionArguments
{
    std::uint64_t d, workspace, c, bias, scale_alpha_vector;
    float alpha, beta, activation_alpha, activation_beta;
    std::uint32_t activation_type;
    std::uint32_t stride_d1, stride_d2, stride_w1, stride_w2, stride_c1, stride_c2;
    std::uint32_t stride_bias, size_m, size_n, size_batch, split_count;
    std::uint32_t batch_mode, padding_per_batch;
    std::int64_t batch_offset_d, batch_offset_c;
};

static_assert(sizeof(K0ConversionArguments) == 128);
static_assert(offsetof(K0ConversionArguments, workspace) == 8);
static_assert(offsetof(K0ConversionArguments, alpha) == 40);
static_assert(offsetof(K0ConversionArguments, activation_type) == 56);
static_assert(offsetof(K0ConversionArguments, stride_w1) == 68);
static_assert(offsetof(K0ConversionArguments, split_count) == 100);
static_assert(offsetof(K0ConversionArguments, batch_mode) == 104);
static_assert(offsetof(K0ConversionArguments, batch_offset_d) == 112);
static_assert(offsetof(K0ConversionArguments, batch_offset_c) == 120);

struct K0OutputConversion
{
    std::string_view symbol;
    K0ConversionArguments arguments;
    std::uint64_t bytes_per_split;
    std::uint32_t work_groups;
    static constexpr std::uint32_t work_group_size = 256;
};

struct K0OutputDispatch
{
    enum class Accumulation { multiple_buffer = 2 };
    enum class Epilogue { gemm, conversion };
    Accumulation accumulation;
    K0MatrixOutput gemm_d, gemm_c;
    Epilogue epilogue;
    std::optional<K0OutputConversion> after_gemm;
};

constexpr unsigned k0_conversion_width_index(std::uint64_t elements, std::uint32_t m) {
    if (elements <= 2048)
        return 0;
    if (m % 4 == 0)
        return 2;
    if (m % 2 == 0)
        return 1;
    return 0;
}

struct K0WorkspaceDispatch {
    K0MatrixOutput matrix;
    std::uint64_t bytes_per_split;
    unsigned width_index;
    std::uint32_t work_groups;
};

constexpr bool k0_static_parallel_output(unsigned m, unsigned n, unsigned splits) {
    return (m == 32 && n == 32 && k0_static_parallel_split_count(splits))
        || (m == 32 && n == 146 && splits == 19)
        || (splits == 8 && ((m == 64 && n == 64) || (m == 96 && n == 32)
                          || (m == 32 && n == 63) || (m == 63 && n == 33)));
}

inline K0WorkspaceDispatch describe_k0_workspace(const K0OutputRequest& request) {
    if (request.m == 0 || request.n == 0 || request.batches == 0)
        throw std::invalid_argument("K0 output dimensions must be nonzero");
    const bool static_parallel = k0_static_parallel_output(request.m, request.n, request.split_count)
        && request.output_format == k0_output_format::f16 && request.batches == 1
        && !request.bias && !request.scale_alpha_vector && !request.activation_type;
    if ((request.split_count != 2 && request.split_count != 4 && !static_parallel) || request.workspace == 0)
        throw std::invalid_argument("K0 conversion requires a supported split count and workspace");

    const std::uint64_t batch_stride = std::uint64_t{request.m} * request.n;
    if (batch_stride > std::numeric_limits<std::uint32_t>::max())
        throw std::overflow_error("K0 workspace batch stride does not fit the argument slot");
    const std::uint64_t elements = batch_stride * request.batches;
    if (elements > (std::numeric_limits<std::uint64_t>::max() - request.workspace) /
                       (sizeof(float) * request.split_count))
        throw std::overflow_error("K0 workspace range overflows");

    const auto width_index = k0_conversion_width_index(elements, request.m);
    const auto width = 1u << width_index;
    const std::uint32_t elements_per_group = K0OutputConversion::work_group_size * width;
    const std::uint64_t groups = (elements + elements_per_group - 1) / elements_per_group;
    if (groups > std::numeric_limits<std::uint32_t>::max() / K0OutputConversion::work_group_size)
        throw std::overflow_error("K0 conversion work item count overflows");
    return {{request.workspace, request.m, static_cast<std::uint32_t>(batch_stride)},
            elements * sizeof(float), width_index, static_cast<std::uint32_t>(groups)};
}

// The converter consumes the dense FP32 planes from MultipleBuffer or static parallel reduction.
inline K0OutputDispatch describe_k0_output_dispatch(const K0OutputRequest& request)
{
    using Accumulation = K0OutputDispatch::Accumulation;
    using Epilogue = K0OutputDispatch::Epilogue;
    if (request.m == 0 || request.n == 0 || request.batches == 0)
        throw std::invalid_argument("K0 output dimensions must be nonzero");
    if (request.split_count == 1)
        return {Accumulation::multiple_buffer, request.d, request.c, Epilogue::gemm, {}};
    const auto symbols = k0_conversion_symbols(request.output_format, request.split_count);
    const auto plan = describe_k0_workspace(request);
    const auto symbol = symbols[plan.width_index];
    const auto workspace = plan.matrix;
    return {
        Accumulation::multiple_buffer, workspace, workspace, Epilogue::conversion,
        K0OutputConversion{
            symbol,
            {
                request.d.address, request.workspace, request.c.address, request.bias,
                request.scale_alpha_vector, request.alpha, request.beta,
                request.activation_alpha, request.activation_beta, request.activation_type,
                request.d.column_stride, request.d.batch_stride, workspace.column_stride,
                workspace.batch_stride, request.c.column_stride, request.c.batch_stride,
                request.bias_batch_stride, request.m, request.n, request.batches,
                request.split_count, 0, 0, request.batch_offset_d, request.batch_offset_c,
            },
            plan.bytes_per_split,
            plan.work_groups,
        },
    };
}

// The pinned gfx942 alpha/beta converter uses a 72-byte inner argument.
struct K0CompactConversionArguments {
    std::uint64_t d, workspace, c;
    float alpha, beta;
    std::uint32_t stride_d1, stride_d2, stride_w1, stride_w2, stride_c1, stride_c2;
    std::uint32_t size_m, size_n, size_batch, split_count;
    std::uint32_t batch_mode, padding_per_batch;
    std::int64_t batch_offset_d, batch_offset_c;
};

static_assert(sizeof(K0CompactConversionArguments) == 96 && alignof(K0CompactConversionArguments) == 8);
static_assert(offsetof(K0CompactConversionArguments, alpha) == 24);
static_assert(offsetof(K0CompactConversionArguments, stride_w1) == 40);
static_assert(offsetof(K0CompactConversionArguments, split_count) == 68);
static_assert(offsetof(K0CompactConversionArguments, batch_mode) == 72);
static_assert(offsetof(K0CompactConversionArguments, padding_per_batch) == 76);
static_assert(offsetof(K0CompactConversionArguments, batch_offset_d) == 80);
static_assert(offsetof(K0CompactConversionArguments, batch_offset_c) == 88);

struct K0CompactOutputConversion {
    std::string_view symbol;
    K0CompactConversionArguments arguments;
    std::uint32_t work_groups;
    static constexpr auto work_group_size = K0OutputConversion::work_group_size;
};

inline K0CompactOutputConversion describe_k0_compact_output_conversion(const K0OutputRequest& request) {
    const bool f16 = request.output_format == k0_output_format::f16;
    const bool bf16 = request.output_format == k0_output_format::bf16;
    if ((!f16 || (request.split_count != 2 && request.split_count != 4)) &&
        (!bf16 || request.split_count != 4))
        throw std::invalid_argument("Compact K0 conversion requires FP16 for two or four splits or BF16 for four");
    if (request.bias || request.scale_alpha_vector || request.bias_batch_stride ||
        request.activation_type || request.activation_alpha != 0 || request.activation_beta != 0)
        throw std::invalid_argument("Compact K0 conversion requires an alpha/beta epilogue");

    const auto plan = describe_k0_workspace(request);
    constexpr std::array two_f16{"Cijk_SH_PostGSU2_VW1", "Cijk_SH_PostGSU2_VW2", "Cijk_SH_PostGSU2_VW4"};
    constexpr std::array four_f16{"Cijk_SH_PostGSU4_VW1", "Cijk_SH_PostGSU4_VW2", "Cijk_SH_PostGSU4_VW4"};
    constexpr std::array four_bf16{"Cijk_SB_PostGSU4_VW1", "Cijk_SB_PostGSU4_VW2", "Cijk_SB_PostGSU4_VW4"};
    const auto& symbols = bf16 ? four_bf16 : request.split_count == 2 ? two_f16 : four_f16;
    return {symbols[plan.width_index],
            {request.d.address, request.workspace, request.c.address, request.alpha, request.beta,
             request.d.column_stride, request.d.batch_stride, plan.matrix.column_stride, plan.matrix.batch_stride,
             request.c.column_stride, request.c.batch_stride, request.m, request.n, request.batches,
             request.split_count, 0, 0, request.batch_offset_d, request.batch_offset_c},
            plan.work_groups};
}
} // namespace tensilelite::codegen
