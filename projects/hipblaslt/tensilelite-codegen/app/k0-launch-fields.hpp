// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../kernel.hpp"

namespace tensilelite::app {

inline constexpr std::array<codegen::Argument, 33> k0_launch_fields{{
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
    {"AddressScaleAlphaVec", codegen::Value::F32Pointer},
    {"bias", codegen::Value::VoidPointer},
    {"biasType", codegen::Value::U32},
    {"StrideBias", codegen::Value::U32},
    {"activationAlpha", codegen::Value::F32},
    {"activationBeta", codegen::Value::F32},
    {"activationType", codegen::Value::U32},
    {"batchOffsetD", codegen::Value::U64},
    {"batchOffsetC", codegen::Value::U64},
    {"batchOffsetA", codegen::Value::U64},
    {"batchOffsetB", codegen::Value::U64},
}};

inline constexpr codegen::Layout<k0_launch_fields.size()> k0_launch_argument_layout =
    codegen::make_packed_launch_argument_layout(k0_launch_fields);

static_assert(k0_launch_argument_layout.find("A").offset==32);
static_assert(k0_launch_argument_layout.find("batchOffsetD").offset==140);
static_assert(k0_launch_argument_layout.find("batchOffsetC").offset==148);
static_assert(k0_launch_argument_layout.find("batchOffsetA").offset==156);
static_assert(k0_launch_argument_layout.find("batchOffsetB").offset==164);
static_assert(k0_launch_argument_layout.payload_bytes==172 && k0_launch_argument_layout.segment_bytes==176);

}
