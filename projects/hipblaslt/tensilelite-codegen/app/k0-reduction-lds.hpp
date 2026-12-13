// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-entry.hpp"
#include "k0-reference-assembly.hpp"
#include "../reduction-lds-setup.hpp"

namespace tensilelite::codegen::k0 {

constexpr ReductionLdsGeometry ordinary_lds_geometry(const kernel::configuration& config,
                                                    OrdinaryLdsLayout lds) {
    constexpr unsigned wavefront=64;
    constexpr unsigned inputs_per_lane=4;
    const auto matrix_n=config.mfma[1];
    const auto depth=config.depth_u;
    const auto waves_m=config.macro_tile[0]/config.mfma[0];
    return {wavefront,matrix_n,waves_m,ordinary_element_bytes,depth,config.max_workgroup_size/wavefront,
            config.macro_tile,
            {{{depth,inputs_per_lane,wavefront,depth*matrix_n,ordinary_lds_padding_intervals[0],
               ordinary_lds_padding_bytes[0],0,depth},
              {1,config.macro_tile[1]*inputs_per_lane,wavefront*waves_m,matrix_n,
               ordinary_lds_padding_intervals[1],ordinary_lds_padding_bytes[1],lds.tensor_stride_bytes,
               config.macro_tile[1]}}}};
}

inline constexpr auto lds_geometry=
    ordinary_lds_geometry(app::k0_configuration,make_ordinary_lds_layout(app::k0_configuration));

inline ReductionLdsSetup emit_lds_setup(const RoutedFields& fields,bool grouped,
                                         const kernel::configuration& config=app::k0_configuration) {
    const auto aliases=entry_aliases();
    const auto binding=[&](std::string_view name) { return resolve_reference_alias(aliases,name); };
    const auto geometry=ordinary_lds_geometry(config,make_ordinary_lds_layout(config));
    return emit_reduction_lds_setup({
        binding("vgprSerial"),v(6,10),s(16),
        {binding("vgprLocalReadAddrA"),binding("vgprLocalReadAddrB")},
        {binding("vgprLocalWriteAddrA"),binding("vgprLocalWriteAddrB")},
        {fields.m,fields.n},tile_counts},
        geometry,grouped?entry_inputs(config.launch_layout).ordinary_pool_setup:std::string{});
}

}
