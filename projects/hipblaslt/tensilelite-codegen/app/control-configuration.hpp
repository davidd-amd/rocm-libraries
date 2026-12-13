// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"
#include "k0-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr kernel::configuration k0_16x16_configuration{
    {16,16},32,{16,4,1},{16,16,16},64,k0_launch_argument_layout};
inline constexpr kernel::request k0_16x16_request{
    kernel::target::gfx950,0,k0_16x16_configuration,kernel::configuration_id::k0_16x16};

static_assert(k0_16x16_configuration.workgroup[0]*k0_16x16_configuration.workgroup[1]
    *k0_16x16_configuration.workgroup[2]==k0_16x16_configuration.max_workgroup_size);

}
