// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-grouped-layout.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr auto external_layout=[] {
    auto layout=k0::external_layout;
    layout.stride=196;
    return layout;
}();
static_assert((external_layout.validate(),true));
static_assert(external_layout.field_address(1,ExternalField::a)==228);

}
