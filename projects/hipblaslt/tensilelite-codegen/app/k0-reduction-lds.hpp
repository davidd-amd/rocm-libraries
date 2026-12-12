// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-entry.hpp"
#include "k0-reference-assembly.hpp"
#include "../reduction-lds-setup.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr ReductionLdsGeometry lds_geometry{
    64,16,2,2,32,4,{32,32},{{{32,4,64,512,128,8,0,32},{1,128,128,16,256,32,2176,32}}}};

inline ReductionLdsSetup emit_lds_setup(const RoutedFields& fields,bool grouped,
                                         const kernel::configuration& config=app::k0_configuration) {
    const auto aliases=entry_aliases();
    const auto binding=[&](std::string_view name) { return resolve_reference_alias(aliases,name); };
    auto geometry=lds_geometry;
    geometry.matrix_n=config.mfma[1];
    for(auto& tensor:geometry.tensor) tensor.write_lane_divisor=config.workgroup[0];
    geometry.depth_u=config.depth_u;
    geometry.macro_tile=config.macro_tile;
    return emit_reduction_lds_setup({
        binding("vgprSerial"),v(6,10),s(16),
        {binding("vgprLocalReadAddrA"),binding("vgprLocalReadAddrB")},
        {binding("vgprLocalWriteAddrA"),binding("vgprLocalWriteAddrB")},
        {fields.m,fields.n},tile_counts},
        geometry,grouped?entry_inputs(config.launch_layout).ordinary_pool_setup:std::string{});
}

}
