// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../launch-arguments.hpp"

namespace tensilelite::app {

enum class matrix_launch_field : std::size_t { a = 8, b = 9, d = 16, c = 17 };

constexpr bool same_gemm_packet_shape(codegen::layout_view reference, codegen::layout_view candidate) {
    return reference.segment_bytes == candidate.segment_bytes &&
           reference.payload_bytes == candidate.payload_bytes &&
           reference.segment_alignment == candidate.segment_alignment &&
           std::ranges::equal(reference.slots, candidate.slots, [](auto lhs, auto rhs) {
               return lhs.argument.name == rhs.argument.name && lhs.offset == rhs.offset &&
                      codegen::bytes(lhs.argument.type) == codegen::bytes(rhs.argument.type);
           });
}

inline constexpr std::array<codegen::Argument, 22> gemm_base_launch_fields{{
    {"Gemm info", codegen::Value::U32},
    {"kernel info0", codegen::Value::U32},
    {"kernel info1", codegen::Value::U32},
    {"numWG", codegen::Value::U32},
    {"SizesFree0", codegen::Value::U32},
    {"SizesFree1", codegen::Value::U32},
    {"SizesFree2", codegen::Value::U32},
    {"SizesSum0", codegen::Value::U32},
    {"A", codegen::Value::F16Pointer},
    {"B", codegen::Value::F16Pointer},
    {"strideA0", codegen::Value::U32},
    {"strideA1", codegen::Value::U32},
    {"strideB0", codegen::Value::U32},
    {"strideB1", codegen::Value::U32},
    {"alpha", codegen::Value::F32},
    {"beta", codegen::Value::F32},
    {"D", codegen::Value::F32Pointer},
    {"C", codegen::Value::F32Pointer},
    {"strideD0", codegen::Value::U32},
    {"strideD1", codegen::Value::U32},
    {"strideC0", codegen::Value::U32},
    {"strideC1", codegen::Value::U32},
}};

inline constexpr std::array<codegen::Argument, 7> gemm_optional_output_launch_fields{{
    {"AddressScaleAlphaVec", codegen::Value::F32Pointer},
    {"bias", codegen::Value::VoidPointer},
    {"biasType", codegen::Value::U32},
    {"StrideBias", codegen::Value::U32},
    {"activationAlpha", codegen::Value::F32},
    {"activationBeta", codegen::Value::F32},
    {"activationType", codegen::Value::U32},
}};

inline constexpr auto gemm_launch_fields = [] {
    std::array<codegen::Argument, gemm_base_launch_fields.size() + gemm_optional_output_launch_fields.size()> fields{};
    const auto next = std::copy(gemm_base_launch_fields.begin(), gemm_base_launch_fields.end(), fields.begin());
    std::copy(gemm_optional_output_launch_fields.begin(), gemm_optional_output_launch_fields.end(), next);
    return fields;
}();

inline constexpr std::array<codegen::Argument, 2> scalar_ab_launch_fields{{
    {"AddressScaleA", codegen::Value::F32Pointer},
    {"AddressScaleB", codegen::Value::F32Pointer},
}};

constexpr auto gemm_scaled_fp8_fields(matrix_launch_field side) {
    std::array<codegen::Argument, gemm_launch_fields.size() + scalar_ab_launch_fields.size()> fields{};
    const auto scale = std::copy(gemm_base_launch_fields.begin(), gemm_base_launch_fields.end(), fields.begin());
    const auto epilogue = std::copy(scalar_ab_launch_fields.begin(), scalar_ab_launch_fields.end(), scale);
    std::copy(gemm_optional_output_launch_fields.begin(), gemm_optional_output_launch_fields.end(), epilogue);
    fields[static_cast<std::size_t>(side)].type = codegen::Value::FP8FnuzPointer;
    fields[static_cast<std::size_t>(matrix_launch_field::c)].type = codegen::Value::F16Pointer;
    fields[static_cast<std::size_t>(matrix_launch_field::d)].type = codegen::Value::F16Pointer;
    return fields;
}

}
