// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

namespace llvm {
class MachineFunctionPass;
}

namespace tensilelite::codegen {
struct llvm_split_count_input;

llvm::MachineFunctionPass* preserve_llvm_divider_schedule(const llvm_split_count_input& input);
}
