// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../kernel.hpp"

namespace tensilelite::app {

inline constexpr std::array<codegen::launch_argument, 33> k0_launch_fields{{
    {"Gemm info", codegen::argument_type::u32},
    {"kernel info0", codegen::argument_type::u32},
    {"kernel info1", codegen::argument_type::u32},
    {"numWG", codegen::argument_type::u32},
    {"SizesFree0", codegen::argument_type::u32},
    {"SizesFree1", codegen::argument_type::u32},
    {"SizesFree2", codegen::argument_type::u32},
    {"SizesSum0", codegen::argument_type::u32},
    {"A", codegen::argument_type::f16_pointer},
    {"B", codegen::argument_type::f16_pointer},
    {"strideA0", codegen::argument_type::u32},
    {"strideA1", codegen::argument_type::u32},
    {"strideB0", codegen::argument_type::u32},
    {"strideB1", codegen::argument_type::u32},
    {"alpha", codegen::argument_type::f32},
    {"beta", codegen::argument_type::f32},
    {"D", codegen::argument_type::f32_pointer},
    {"C", codegen::argument_type::f32_pointer},
    {"strideD0", codegen::argument_type::u32},
    {"strideD1", codegen::argument_type::u32},
    {"strideC0", codegen::argument_type::u32},
    {"strideC1", codegen::argument_type::u32},
    {"AddressScaleAlphaVec", codegen::argument_type::f32_pointer},
    {"bias", codegen::argument_type::void_pointer},
    {"biasType", codegen::argument_type::u32},
    {"StrideBias", codegen::argument_type::u32},
    {"activationAlpha", codegen::argument_type::f32},
    {"activationBeta", codegen::argument_type::f32},
    {"activationType", codegen::argument_type::u32},
    {"batchOffsetD", codegen::argument_type::u64},
    {"batchOffsetC", codegen::argument_type::u64},
    {"batchOffsetA", codegen::argument_type::u64},
    {"batchOffsetB", codegen::argument_type::u64},
}};

inline constexpr codegen::argument_layout<k0_launch_fields.size()> k0_launch_argument_layout =
    codegen::make_packed_launch_argument_layout(k0_launch_fields);

static_assert(k0_launch_argument_layout.find("A").offset==32);
static_assert(k0_launch_argument_layout.find("batchOffsetD").offset==140);
static_assert(k0_launch_argument_layout.find("batchOffsetC").offset==148);
static_assert(k0_launch_argument_layout.find("batchOffsetA").offset==156);
static_assert(k0_launch_argument_layout.find("batchOffsetB").offset==164);
static_assert(k0_launch_argument_layout.payload_bytes==172 && k0_launch_argument_layout.segment_bytes==176);

}
