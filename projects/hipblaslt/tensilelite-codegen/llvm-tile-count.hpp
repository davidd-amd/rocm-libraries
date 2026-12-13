// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "tile-count.hpp"

namespace tensilelite::codegen {

TileCountInstruction lower_llvm_tile_count(unsigned depth_u,unsigned destination,unsigned source);

}
