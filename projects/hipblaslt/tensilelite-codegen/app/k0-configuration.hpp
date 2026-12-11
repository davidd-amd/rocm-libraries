// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"
#include "k0-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr kernel::configuration k0_configuration{
    {32,32},32,{32,8,1},{16,16,16},256,k0_launch_argument_layout};
inline constexpr kernel::request k0_request{kernel::target::gfx950,0,k0_configuration};

constexpr std::string_view invalid_k0_configuration_field(const kernel::configuration& config) {
    if(config.macro_tile!=k0_configuration.macro_tile) return "macro_tile";
    if(config.depth_u!=k0_configuration.depth_u) return "depth_u";
    if(config.workgroup!=k0_configuration.workgroup) return "workgroup";
    if(config.mfma!=k0_configuration.mfma) return "mfma";
    if(config.max_workgroup_size!=k0_configuration.max_workgroup_size) return "max_workgroup_size";
    const auto layout=config.launch_layout, expected=k0_configuration.launch_layout;
    const auto same_slot=[](const codegen::Slot& left,const codegen::Slot& right) {
        return left.offset==right.offset && left.argument.name==right.argument.name
            && left.argument.type==right.argument.type;
    };
    if(layout.payload_bytes!=expected.payload_bytes || layout.segment_bytes!=expected.segment_bytes
       || layout.segment_alignment!=expected.segment_alignment || !std::ranges::equal(layout.slots,expected.slots,same_slot))
        return "launch_layout";
    return {};
}

static_assert(invalid_k0_configuration_field(k0_configuration).empty());
static_assert(k0_configuration.workgroup[0] * k0_configuration.workgroup[1]
              * k0_configuration.workgroup[2] == k0_configuration.max_workgroup_size);
static_assert((codegen::validate_argument_layout(k0_configuration.launch_layout),true));

}
