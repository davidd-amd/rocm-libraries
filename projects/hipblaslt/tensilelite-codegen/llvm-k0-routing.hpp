// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "llvm-ordinary-builders.hpp"

namespace tensilelite::codegen::llvm_ordinary {

struct routed_k0 {
    arguments values;
    llvm::Value* local_workgroup;
    std::array<llvm::Value*, 4> batch_offsets; // A, B, C, D in bytes.
    llvm::Value* pointer_array;
};

struct k0_launch {
    routed_k0 route;
    traversal lane;
};

routed_k0 route_k0_arguments(ir_builder& ir, const kernel::configuration& config,
                             llvm::Value* kernarg, llvm::Value* header, llvm::Value* packed_gsu,
                             llvm::Value* flat_workgroup, llvm::BasicBlock* done);
k0_launch emit_k0_launch(ir_builder& ir, const kernel::configuration& config,
                         llvm::Value* kernarg, llvm::Value* header, llvm::Value* packed_gsu,
                         llvm::Value* packed_wgm, llvm::Value* num_workgroups,
                         llvm::Value* workgroup, llvm::Value* workitem, llvm::BasicBlock* done,
                         llvm::Function* tile_count = nullptr);
std::array<matrix_view, 2> emit_k0_operands(ir_builder& ir, const k0_launch& launch);
void emit_k0_output(ir_builder& ir, const k0_launch& launch, llvm::Value* accumulator);

}
