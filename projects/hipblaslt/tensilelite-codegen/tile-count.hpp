// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <string>

namespace tensilelite::codegen {

struct TileCountInstruction {
    std::string opcode;
    unsigned shift;
};

using TileCountLowering=TileCountInstruction(*)(unsigned depth_u,unsigned destination,unsigned source);

}
