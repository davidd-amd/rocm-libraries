// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "descriptor.hpp"
#include "generation.hpp"
#include "tile-count.hpp"

namespace tensilelite::codegen {

KernelDescriptor write_ordinary_kernel(std::ostream& out,const kernel::configuration& config,
                                       std::string& symbol,TileCountLowering lower_full_tile_count);
KernelDescriptor write_k1_kernel(std::ostream& out,const kernel::configuration& config);

}
