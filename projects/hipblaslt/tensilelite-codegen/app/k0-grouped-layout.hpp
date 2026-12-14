// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../argument-record-layout.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr PackedRecordLayout grouped_layout{124,4,16,80};
inline constexpr ExternalRecordLayout external_layout{228,{{
    {{"M",Value::U32},0},{{"N",Value::U32},4},{{"BatchCount",Value::U32},8},{{"K",Value::U32},12},
    {{"D",Value::F32Pointer},16},{{"C",Value::F32Pointer},24},
    {{"A",Value::F16Pointer},32},{{"B",Value::F16Pointer},40},
    {{"stridesD",Value::U64},48},{{"stridesC",Value::U64},56},
    {{"stridesA",Value::U64},64},{{"stridesB",Value::U64},72},
    {{"alpha",Value::F32},80},{{"beta",Value::F32},96},
    {{"AddressScaleAlphaVec",Value::F32Pointer},144},{{"bias",Value::VoidPointer},152},
    {{"biasType",Value::U32},160},{{"StrideBias",Value::U32},164},
    {{"activationAlpha",Value::F32},184},{{"activationBeta",Value::F32},188},
    {{"activationType",Value::U32},192},
}}};
static_assert((external_layout.validate(),true));

}
