// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "generation.hpp"

namespace tensilelite::codegen::llvm_ordinary {

kernel::generated generate(const kernel::configuration& config);

}
