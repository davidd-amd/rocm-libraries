// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "kernel.hpp"

namespace tensilelite::codegen {

struct OutputLanes {
    Reg m,n; // Single VGPRs with coordinates in the full output matrix.
    Reg c_row,d_row; // Single VGPRs with local N times the C/D row stride, in elements.
};

} // namespace tensilelite::codegen
