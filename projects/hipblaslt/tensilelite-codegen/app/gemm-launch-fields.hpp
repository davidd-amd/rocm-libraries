// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../launch-arguments.hpp"

namespace tensilelite::app {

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

}
