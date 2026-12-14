// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../external-arguments.hpp"
#include "k0-grouped-arguments.hpp"

namespace tensilelite::app {

// This branch from the ordinary K0 capture uses a 228-byte stride. The
// writer counts 32 bytes of ordinary offsets in that stride; they are not
// fields read by the external route. A grouped host record is 196 bytes.
inline constexpr codegen::external_record_layout k0_external_record=[] {
    using enum codegen::argument_type;
    codegen::external_record_layout layout{228, {{
        {{"m", u32}, 0}, {{"n", u32}, 4}, {{"batch", u32}, 8}, {{"k", u32}, 12},
        {{"D", f32_pointer}, 16}, {{"C", f32_pointer}, 24}, {{"A", f16_pointer}, 32}, {{"B", f16_pointer}, 40},
        {{"strides D", u64}, 48}, {{"strides C", u64}, 56}, {{"strides A", u64}, 64}, {{"strides B", u64}, 72},
        {{"alpha", f32}, 80}, {{"beta", f32}, 96},
        {{"scale alpha vector", f32_pointer}, 144}, {{"bias", void_pointer}, 152},
        {{"bias type", u32}, 160}, {{"reserved", u32}, 164},
        {{"activation alpha", f32}, 184}, {{"activation beta", f32}, 188}, {{"activation type", u32}, 192},
    }}};
    codegen::validate_external_record_layout(layout);
    return layout;
}();
static_assert(k0_external_record.record_bytes==228);
static_assert(k0_external_record.slot(codegen::external_field::a).offset==32);

inline codegen::external_load_registers k0_external_registers(const codegen::routed_argument_fields& fields) {
    return {{"sgprAddressD", fields.d}, {"sgprAddressC", fields.c}, {"sgprAddressA", fields.a}, {"sgprAddressB", fields.b},
        {"sgprStridesD", fields.stride_d}, {"sgprStridesC", fields.stride_c},
        {"sgprStridesA", fields.stride_a}, {"sgprStridesB", fields.stride_b}, {"sgprAlpha", fields.alpha}, fields.beta};
}

} // namespace tensilelite::app
