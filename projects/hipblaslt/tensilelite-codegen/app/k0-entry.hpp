// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gfx950-gemm-entry.hpp"
#include "k0-configuration.hpp"

namespace tensilelite::codegen::k0 {

inline KernelEntryInputs entry_inputs(layout_view layout=app::k0_configuration.launch_layout) {
    return gfx950_gemm_entry_inputs(layout,12672,true);
}

inline constexpr auto entry_registers=gfx950_gemm_entry_registers(v(26));
inline constexpr std::array tile_counts{s(14),s(15)};

}
