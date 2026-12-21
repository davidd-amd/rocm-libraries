// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gemm-launch-fields.hpp"
#include "k0-grouped-layout.hpp"

namespace tensilelite::codegen::k1 {

// The installed ROCm 7.2 universal v2 record groups all matrices before strides.
constexpr auto make_release_v2_layout(Value cd_pointer) {
    const std::array<Argument, 22> base{{
        {"Gemm info", Value::U32}, {"kernel info0", Value::U32},
        {"kernel info1", Value::U32}, {"numWG", Value::U32},
        {"SizesFree0", Value::U32}, {"SizesFree1", Value::U32},
        {"SizesFree2", Value::U32}, {"SizesSum0", Value::U32},
        {"D", cd_pointer}, {"C", cd_pointer},
        {"A", Value::F16Pointer}, {"B", Value::F16Pointer},
        {"strideD0", Value::U32}, {"strideD1", Value::U32},
        {"strideC0", Value::U32}, {"strideC1", Value::U32},
        {"strideA0", Value::U32}, {"strideA1", Value::U32},
        {"strideB0", Value::U32}, {"strideB1", Value::U32},
        {"alpha", Value::F32}, {"beta", Value::F32},
    }};
    std::array<Argument, base.size() + app::gemm_optional_output_launch_fields.size()> fields{};
    const auto next = std::copy(base.begin(), base.end(), fields.begin());
    std::copy(app::gemm_optional_output_launch_fields.begin(), app::gemm_optional_output_launch_fields.end(), next);
    return make_packed_launch_argument_layout(fields);
}
inline constexpr auto release_v2_layout = make_release_v2_layout(Value::F32Pointer);
inline constexpr auto release_v2_hhs_layout = make_release_v2_layout(Value::F16Pointer);
static_assert(app::same_gemm_packet_shape(release_v2_layout, release_v2_hhs_layout));
static_assert(release_v2_layout.payload_bytes == 140);
static_assert(release_v2_layout.segment_bytes == 144);

inline constexpr auto external_layout=[] {
    auto layout=k0::external_layout;
    layout.stride=196;
    return layout;
}();
static_assert((external_layout.validate(),true));
static_assert(external_layout.field_address(1,ExternalField::a)==228);

inline constexpr auto scaled_fp8_a_layout =
    make_packed_launch_argument_layout(app::gemm_scaled_fp8_fields(app::matrix_launch_field::a));
inline constexpr auto scaled_fp8_b_layout =
    make_packed_launch_argument_layout(app::gemm_scaled_fp8_fields(app::matrix_launch_field::b));
static_assert(app::same_gemm_packet_shape(scaled_fp8_a_layout, scaled_fp8_b_layout));
static_assert(scaled_fp8_b_layout.slots.size() == 31);
static_assert(scaled_fp8_b_layout.payload_bytes == 156 && scaled_fp8_b_layout.segment_bytes == 160);

inline constexpr std::array<Slot, 2> scalar_ab_external_slots{{
    {app::scalar_ab_launch_fields[0], 112},
    {app::scalar_ab_launch_fields[1], 120},
}};
static_assert(scalar_ab_external_slots.back().offset + 8 <=
              external_layout.field(ExternalField::scale_alpha_vector).offset);

}
