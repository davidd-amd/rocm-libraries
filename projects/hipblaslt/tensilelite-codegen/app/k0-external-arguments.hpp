// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../external-arguments.hpp"
#include "k0-grouped-arguments.hpp"

namespace tensilelite::app {

// This branch from the ordinary K0 capture uses a 228-byte stride. The
// writer counts 32 bytes of ordinary offsets in that stride; they are not
// fields read by the external route. A grouped host record is 196 bytes.
inline constexpr codegen::ExternalRecordLayout k0_external_record=[] {
    using enum codegen::Value;
    codegen::ExternalRecordLayout layout{228,{{
        {{"m",U32},0}, {{"n",U32},4}, {{"batch",U32},8}, {{"k",U32},12},
        {{"D",F32Pointer},16}, {{"C",F32Pointer},24}, {{"A",F16Pointer},32}, {{"B",F16Pointer},40},
        {{"strides D",U64},48}, {{"strides C",U64},56}, {{"strides A",U64},64}, {{"strides B",U64},72},
        {{"alpha",F32},80}, {{"beta",F32},96},
        {{"scale alpha vector",F32Pointer},144}, {{"bias",VoidPointer},152},
        {{"bias type",U32},160}, {{"reserved",U32},164},
        {{"activation alpha",F32},184}, {{"activation beta",F32},188}, {{"activation type",U32},192},
    }}};
    codegen::validate_external_record_layout(layout);
    return layout;
}();
static_assert(k0_external_record.record_bytes==228);
static_assert(k0_external_record.slot(codegen::ExternalField::a).offset==32);

inline codegen::ExternalLoadRegisters k0_external_registers(const codegen::RoutedArgumentFields& fields) {
    return {{"sgprAddressD",fields.d},{"sgprAddressC",fields.c},{"sgprAddressA",fields.a},{"sgprAddressB",fields.b},
        {"sgprStridesD",fields.stride_d},{"sgprStridesC",fields.stride_c},
        {"sgprStridesA",fields.stride_a},{"sgprStridesB",fields.stride_b},{"sgprAlpha",fields.alpha},fields.beta};
}

} // namespace tensilelite::app
