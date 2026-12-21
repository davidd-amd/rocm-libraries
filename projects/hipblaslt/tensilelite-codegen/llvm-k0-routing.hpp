// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "llvm-ordinary-builders.hpp"
#include "app/k0-grouped-layout.hpp"

namespace tensilelite::codegen::llvm_ordinary {

inline constexpr unsigned launch_route_shift = 30;
enum class launch_route : unsigned { ordinary, packed, external, pointer_array };


struct launch_routes {
    const ExternalRecordLayout& external;
    bool pointer_array;
    bool round_extents_in_64_bits = false;
    bool compact_grouped = false;
    kernarg_abi abi = kernarg_abi::standalone_v3;
};

inline constexpr launch_routes k0_routes{k0::external_layout, true};

struct routed_arguments {
    arguments values;
    llvm::Value* local_workgroup;
    std::array<llvm::Value*, 4> batch_offsets; // A, B, C, D in bytes.
    llvm::Value* pointer_array;
};

struct gemm_launch {
    routed_arguments route;
    traversal lane;
};

routed_arguments route_arguments(ir_builder& ir, const kernel::configuration& config,
                                 llvm::Value* kernarg, llvm::Value* header, llvm::Value* packed_gsu,
                                 llvm::Value* flat_workgroup, llvm::BasicBlock* done,
                                 const launch_routes& routes = k0_routes);
gemm_launch emit_launch(ir_builder& ir, const kernel::configuration& config,
                        llvm::Value* kernarg, llvm::Value* header, llvm::Value* packed_gsu,
                        llvm::Value* packed_wgm, llvm::Value* num_workgroups,
                        llvm::Value* workgroup, llvm::Value* workitem, llvm::BasicBlock* done,
                        llvm::Function* tile_count = nullptr,
                        const launch_routes& routes = k0_routes,
                        matrix_instruction instruction = matrix_instruction::mfma,
                        llvm::Value* device_alpha = nullptr);
std::array<matrix_view, 2> emit_launch_operands(ir_builder& ir, const gemm_launch& launch,
                                               kernel::operand_layout storage = {});
void emit_launch_output(ir_builder& ir, const gemm_launch& launch, llvm::Value* accumulator,
                        const kernel::configuration& config);

}
