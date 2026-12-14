// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <llvm/IR/IRBuilder.h>

#include <utility>

namespace tensilelite::codegen {
struct llvm_split_count_input;

std::pair<llvm::Value*, llvm::Value*> build_llvm_reciprocal_divider(
    llvm::IRBuilder<>& builder, const llvm_split_count_input& input,
    llvm::Value* tiles, llvm::Value* packed_gsu);
}
