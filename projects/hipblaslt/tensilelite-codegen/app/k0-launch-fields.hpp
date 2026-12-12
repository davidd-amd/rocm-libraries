// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gemm-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr std::array<codegen::Argument,4> pointer_array_launch_fields{{
    {"batchOffsetD", codegen::Value::U64},
    {"batchOffsetC", codegen::Value::U64},
    {"batchOffsetA", codegen::Value::U64},
    {"batchOffsetB", codegen::Value::U64},
}};

inline constexpr auto k0_launch_fields=[] {
    std::array<codegen::Argument,gemm_launch_fields.size()+pointer_array_launch_fields.size()> fields{};
    auto next=std::copy(gemm_launch_fields.begin(),gemm_launch_fields.end(),fields.begin());
    std::copy(pointer_array_launch_fields.begin(),pointer_array_launch_fields.end(),next);
    return fields;
}();

inline constexpr codegen::Layout<k0_launch_fields.size()> k0_launch_argument_layout =
    codegen::make_packed_launch_argument_layout(k0_launch_fields);

static_assert(k0_launch_argument_layout.find("A").offset==32);
static_assert(k0_launch_argument_layout.find("batchOffsetD").offset==140);
static_assert(k0_launch_argument_layout.find("batchOffsetC").offset==148);
static_assert(k0_launch_argument_layout.find("batchOffsetA").offset==156);
static_assert(k0_launch_argument_layout.find("batchOffsetB").offset==164);
static_assert(k0_launch_argument_layout.payload_bytes==172 && k0_launch_argument_layout.segment_bytes==176);

}
