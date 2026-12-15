// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "generation.hpp"

namespace llvm {
class raw_ostream;
}

namespace tensilelite::codegen::llvm_ordinary {

kernel::generated generate(kernel::target processor, kernel::configuration_id id,
                           const kernel::configuration& config,
                           llvm::raw_ostream* optimized_ir = nullptr);

}
