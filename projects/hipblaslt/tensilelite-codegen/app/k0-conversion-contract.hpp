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

constexpr std::array<std::string_view, 3> k0_conversion_symbols(k0_output_format format) {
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

// The pinned generated K0 solution resolves MultipleBuffer without StreamK.
// This is a CPU contract for its non-grouped strided F32-bias split fixtures.
inline K0OutputDispatch describe_k0_output_dispatch(const K0OutputRequest& request)
{
    using Accumulation = K0OutputDispatch::Accumulation;
    using Epilogue = K0OutputDispatch::Epilogue;
    if (request.m == 0 || request.n == 0 || request.batches == 0)
        throw std::invalid_argument("K0 output dimensions must be nonzero");
    if (request.split_count == 1)
        return {Accumulation::multiple_buffer, request.d, request.c, Epilogue::gemm, {}};
    if (request.split_count != 2 || request.workspace == 0)
        throw std::invalid_argument("K0 split-two conversion needs workspace");

    const std::uint64_t batch_stride = std::uint64_t{request.m} * request.n;
    if (batch_stride > std::numeric_limits<std::uint32_t>::max())
        throw std::overflow_error("K0 workspace batch stride does not fit the argument slot");
    const std::uint64_t elements = batch_stride * request.batches;
    if (elements > (std::numeric_limits<std::uint64_t>::max() - request.workspace) / 8)
        throw std::overflow_error("K0 workspace range overflows");

    std::size_t width_index = 0;
    if (elements > 2048 && request.m % 4 == 0)
        width_index = 2;
    else if (elements > 2048 && request.m % 2 == 0)
        width_index = 1;
    const auto width = 1u << width_index;
    const auto symbol = k0_conversion_symbols(request.output_format)[width_index];
    const std::uint32_t elements_per_group = K0OutputConversion::work_group_size * width;
    const std::uint64_t groups = (elements + elements_per_group - 1) / elements_per_group;
    if (groups > std::numeric_limits<std::uint32_t>::max() / K0OutputConversion::work_group_size)
        throw std::overflow_error("K0 conversion work item count overflows");

    const K0MatrixOutput workspace
        {request.workspace, request.m, static_cast<std::uint32_t>(batch_stride)};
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
            elements * sizeof(float),
            static_cast<std::uint32_t>(groups),
        },
    };
}
} // namespace tensilelite::codegen
