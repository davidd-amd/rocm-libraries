// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-conversion-contract.hpp"

#include <cassert>
#include <cstring>

namespace
{
namespace codegen = tensilelite::codegen;

constexpr codegen::K0OutputRequest request{
    33, 5, 2, 1, {0x1000, 48, 240}, {0x2000, 40, 200}, 0x8000, 0x3000, 0x4000,
    33, 1.5f, -0.5f, 0.25f, -0.25f, 5, -16, 32,
};

void check_direct_output()
{
    auto direct = request;
    direct.workspace = 0;
    const auto dispatch = codegen::describe_k0_output_dispatch(direct);
    assert(dispatch.accumulation == codegen::K0OutputDispatch::Accumulation::multiple_buffer);
    assert(dispatch.epilogue == codegen::K0OutputDispatch::Epilogue::gemm);
    assert(!dispatch.after_gemm);
    assert(dispatch.gemm_d.address == 0x1000 && dispatch.gemm_c.address == 0x2000);
    assert(dispatch.gemm_d.column_stride == 48 && dispatch.gemm_d.batch_stride == 240);
    assert(dispatch.gemm_c.column_stride == 40 && dispatch.gemm_c.batch_stride == 200);
}

void check_split_output()
{
    auto split = request;
    split.split_count = 2;
    const auto dispatch = codegen::describe_k0_output_dispatch(split);
    assert(dispatch.accumulation == codegen::K0OutputDispatch::Accumulation::multiple_buffer);
    assert(dispatch.epilogue == codegen::K0OutputDispatch::Epilogue::conversion);
    assert(dispatch.gemm_c.address == 0x8000 && dispatch.gemm_d.address == 0x8000);
    assert(dispatch.gemm_c.column_stride == 33 && dispatch.gemm_d.column_stride == 33);
    assert(dispatch.gemm_c.batch_stride == 165 && dispatch.gemm_d.batch_stride == 165);
    const auto& convert = dispatch.after_gemm.value();
    assert(convert.symbol == "Cijk_SS_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1");
    assert(convert.work_group_size == 256 && convert.work_groups == 2);
    assert(convert.bytes_per_split == 1320);

    // Compare each little-endian argument word at its offset in the host buffer.
    constexpr std::uint32_t expected[]{
        0x1000, 0, 0x8000, 0, 0x2000, 0, 0x3000, 0, 0x4000, 0,
        0x3fc00000, 0xbf000000, 0x3e800000, 0xbe800000, 5,
        48, 240, 33, 165, 40, 200, 33, 33, 5, 2, 2, 0, 0,
        0xfffffff0, 0xffffffff, 32, 0,
    };
    static_assert(sizeof(expected) == sizeof(codegen::K0ConversionArguments));
    assert(std::memcmp(&convert.arguments, expected, sizeof(expected)) == 0);
}

void check_vector_width()
{
    auto split = request;
    split.split_count = 2;
    split.m = 32;
    split.n = 32;
    assert(codegen::describe_k0_output_dispatch(split).after_gemm->symbol.back() == '1');
    split.n = 33;
    assert(codegen::describe_k0_output_dispatch(split).after_gemm->symbol.back() == '4');
    split.m = 34;
    assert(codegen::describe_k0_output_dispatch(split).after_gemm->symbol.back() == '2');
}

void check_narrow_conversion_symbols()
{
    auto split = request;
    split.split_count = 2;
    const auto ordinary = codegen::describe_k0_output_dispatch(split).after_gemm.value();
    split.output_format = codegen::k0_output_format::f16;
    const auto fp16 = codegen::describe_k0_output_dispatch(split).after_gemm.value();
    split.output_format = codegen::k0_output_format::bf16;
    const auto bf16 = codegen::describe_k0_output_dispatch(split).after_gemm.value();
    assert(fp16.symbol == "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1");
    assert(bf16.symbol == "Cijk_SB_BiasS_HAS_ScaleAlphaVec_PostGSU2_VW1");
    assert(fp16.bytes_per_split == ordinary.bytes_per_split && bf16.bytes_per_split == ordinary.bytes_per_split);
    assert(std::memcmp(&fp16.arguments, &ordinary.arguments, sizeof(ordinary.arguments)) == 0);
    assert(std::memcmp(&bf16.arguments, &ordinary.arguments, sizeof(ordinary.arguments)) == 0);
}

void check_compact_conversion()
{
    auto split = request;
    split.split_count = 2;
    split.output_format = codegen::k0_output_format::f16;
    split.bias = split.scale_alpha_vector = split.bias_batch_stride = 0;
    split.activation_alpha = split.activation_beta = 0;
    split.activation_type = 0;
    const auto convert = codegen::describe_k0_compact_output_conversion(split);
    assert(convert.symbol == "Cijk_SH_PostGSU2_VW1");
    assert(convert.work_group_size == 256 && convert.work_groups == 2);

    constexpr std::uint32_t expected[]{
        0x1000, 0, 0x8000, 0, 0x2000, 0, 0x3fc00000, 0xbf000000,
        48, 240, 33, 165, 40, 200, 33, 5, 2, 2, 0, 0,
        0xfffffff0, 0xffffffff, 32, 0,
    };
    static_assert(sizeof(expected) == sizeof(codegen::K0CompactConversionArguments));
    assert(std::memcmp(&convert.arguments, expected, sizeof(expected)) == 0);

    split.m = 32;
    split.n = 32;
    assert(codegen::describe_k0_compact_output_conversion(split).symbol == "Cijk_SH_PostGSU2_VW1");
    split.n = 33;
    assert(codegen::describe_k0_compact_output_conversion(split).symbol == "Cijk_SH_PostGSU2_VW4");
    split.m = 34;
    assert(codegen::describe_k0_compact_output_conversion(split).symbol == "Cijk_SH_PostGSU2_VW2");

    const auto rejects = [](const codegen::K0OutputRequest& bad) {
        try {
            (void)codegen::describe_k0_compact_output_conversion(bad);
            assert(false);
        } catch (const std::invalid_argument&) {
        }
    };
    auto invalid = split;
    invalid.bias = 1;
    rejects(invalid);
    invalid = split;
    invalid.output_format = codegen::k0_output_format::bf16;
    rejects(invalid);
    invalid = split;
    invalid.workspace = 0;
    rejects(invalid);
    invalid = split;
    invalid.split_count = 1;
    rejects(invalid);
}

void check_four_plane_conversion()
{
    auto split = request;
    split.split_count = 4;
    split.output_format = codegen::k0_output_format::f16;
    const auto convert = codegen::describe_k0_output_dispatch(split).after_gemm.value();
    assert(convert.symbol == "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU4_VW1");
    assert(convert.arguments.split_count == 4 && convert.bytes_per_split == 1320);
    assert(convert.arguments.stride_w1 == 33 && convert.arguments.stride_w2 == 165);

    split.bias = split.scale_alpha_vector = split.bias_batch_stride = 0;
    split.activation_alpha = split.activation_beta = 0;
    split.activation_type = 0;
    const auto compact = codegen::describe_k0_compact_output_conversion(split);
    assert(compact.symbol == "Cijk_SH_PostGSU4_VW1");
    assert(compact.arguments.split_count == 4 && compact.arguments.stride_w2 == 165);

    split.workspace = std::numeric_limits<std::uint64_t>::max() -
        3u * convert.bytes_per_split;
    try {
        (void)codegen::describe_k0_output_dispatch(split);
        assert(false && "four workspace planes exceed the address range");
    } catch (const std::overflow_error&) {
    }
    split.output_format = codegen::k0_output_format::bf16;
    try {
        (void)codegen::describe_k0_output_dispatch(split);
        assert(false && "four-plane BF16 converter is unsupported");
    } catch (const std::invalid_argument&) {
    }
}

void check_four_plane_bf16_conversion()
{
    auto split = request;
    split.split_count = 4;
    split.output_format = codegen::k0_output_format::bf16;
    split.bias = split.scale_alpha_vector = split.bias_batch_stride = 0;
    split.activation_alpha = split.activation_beta = 0;
    split.activation_type = 0;

    const auto workspace = codegen::describe_k0_workspace(split);
    assert(workspace.matrix.address == split.workspace && workspace.matrix.column_stride == split.m);
    assert(workspace.matrix.batch_stride == split.m * split.n && workspace.bytes_per_split == 1320);
    const auto compact = codegen::describe_k0_compact_output_conversion(split);
    assert(compact.symbol == "Cijk_SB_PostGSU4_VW1");
    assert(compact.arguments.split_count == 4 && compact.arguments.stride_w2 == split.m * split.n);
    split.m = 32;
    split.n = 33;
    assert(codegen::describe_k0_compact_output_conversion(split).symbol == "Cijk_SB_PostGSU4_VW4");
    split.m = 34;
    assert(codegen::describe_k0_compact_output_conversion(split).symbol == "Cijk_SB_PostGSU4_VW2");
}

void check_static_parallel_conversion()
{
    const codegen::K0OutputRequest parallel{
        .m = 32, .n = 32, .batches = 1, .split_count = 8,
        .d = {request.d.address, 32, 1024}, .c = {request.c.address, 32, 1024},
        .workspace = request.workspace, .bias = 0, .scale_alpha_vector = 0, .bias_batch_stride = 0,
        .alpha = 0.5f, .beta = 0.25f, .activation_alpha = 0, .activation_beta = 0,
        .activation_type = 0, .batch_offset_d = 0, .batch_offset_c = 0,
        .output_format = codegen::k0_output_format::f16};
    const auto dispatch = codegen::describe_k0_output_dispatch(parallel);
    const auto& convert = dispatch.after_gemm.value();
    assert(dispatch.gemm_d.address == parallel.workspace && dispatch.gemm_c.address == parallel.workspace);
    assert(convert.symbol == "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU8_VW1");
    assert(convert.work_groups == 4 && convert.bytes_per_split == 4096);
    assert(convert.arguments.alpha == parallel.alpha && convert.arguments.beta == parallel.beta);
    assert(convert.arguments.split_count == 8 && convert.arguments.stride_w2 == 1024);

    auto seventeen = parallel;
    seventeen.split_count = 17;
    const auto seventeen_dispatch = codegen::describe_k0_output_dispatch(seventeen);
    const auto& seventeen_conversion = seventeen_dispatch.after_gemm.value();
    assert(seventeen_conversion.symbol == "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW1");
    assert(seventeen_conversion.arguments.split_count == 17 && seventeen_conversion.work_groups == 4);
    assert(seventeen_conversion.bytes_per_split * seventeen.split_count == 69632);

    const auto rejects = [](const auto& unsupported) {
        try {
            (void)codegen::describe_k0_output_dispatch(unsupported);
            assert(false && "unsupported static parallel converter request");
        } catch (const std::invalid_argument&) {
        }
    };
    auto unsupported = parallel;
    unsupported.batches = 2;
    rejects(unsupported);
    unsupported = parallel;
    unsupported.bias = request.bias;
    rejects(unsupported);
    unsupported = seventeen;
    unsupported.split_count = 18;
    rejects(unsupported);
}

void reject_missing_workspace()
{
    auto split = request;
    split.split_count = 2;
    split.workspace = 0;
    try
    {
        (void) codegen::describe_k0_output_dispatch(split);
        assert(false);
    }
    catch (const std::invalid_argument&)
    {
    }
}

void reject_workspace_overflow()
{
    auto split = request;
    split.split_count = 2;
    split.workspace = std::numeric_limits<std::uint64_t>::max() - 1;
    try
    {
        (void) codegen::describe_k0_output_dispatch(split);
        assert(false && "workspace byte range overflowed");
    }
    catch (const std::overflow_error&)
    {
    }

    split = request;
    split.split_count = 2;
    split.m = split.n = 65536;
    try
    {
        (void) codegen::describe_k0_output_dispatch(split);
        assert(false && "workspace batch stride exceeded the argument width");
    }
    catch (const std::overflow_error&)
    {
    }
}
} // namespace

int main()
{
    check_direct_output();
    check_split_output();
    check_vector_width();
    check_narrow_conversion_symbols();
    check_compact_conversion();
    check_four_plane_conversion();
    check_four_plane_bf16_conversion();
    check_static_parallel_conversion();
    reject_missing_workspace();
    reject_workspace_overflow();
}
