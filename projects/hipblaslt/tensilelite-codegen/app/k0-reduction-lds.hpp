// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-entry.hpp"
#include "k0-reference-assembly.hpp"
#include "../reduction-lds-setup.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr ReductionLdsGeometry lds_geometry{
    64,16,2,2,32,32,{{{32,4,64,512,32,128,8,0},{1,128,128,16,1024,256,32,2176}}}};

inline ReductionLdsSetup emit_lds_setup(const RoutedFields& fields,bool grouped) {
    const auto aliases=entry_aliases();
    const auto binding=[&](std::string_view name) { return resolve_reference_alias(aliases,name); };
    return emit_reduction_lds_setup({
        binding("vgprSerial"),v(6,10),s(16),
        {binding("vgprLocalReadAddrA"),binding("vgprLocalReadAddrB")},
        {binding("vgprLocalWriteAddrA"),binding("vgprLocalWriteAddrB")},
        {fields.m,fields.n},{binding("sgprNumWorkGroups0"),binding("sgprNumWorkGroups1")}},
        lds_geometry,grouped?entry_inputs().ordinary_pool_setup:std::string{});
}

}
