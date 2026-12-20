// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <string>

namespace tensilelite::kernel { struct configuration; }

namespace tensilelite::codegen::llvm_ordinary {

std::string generate_static_parallel_converter(const kernel::configuration& config);

}
