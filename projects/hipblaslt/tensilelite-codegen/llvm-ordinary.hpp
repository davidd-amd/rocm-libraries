// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "generation.hpp"
#include "llvm-amdgpu.hpp"

namespace tensilelite::codegen::llvm_ordinary {

struct compilation_pipeline {
    decltype(&make_amdgpu_machine) make_machine;
    void (*prepare_module)(llvm::Module&, llvm::Function&, kernel::llvm_scheduler);
    std::string (*emit_assembly)(llvm::Module&, llvm::TargetMachine&, llvm::StringRef, llvm::raw_ostream*);
};

const compilation_pipeline& default_pipeline();

kernel::generated generate_gfx950_grouped_release_v2(kernel::cd_format cd = kernel::cd_format::f32,
                                                    kernel::operand_layout operands = {});
enum class grouped_tensor_dma { off, b_step, b_depth, ab_depth, ab_depth_loop, ab_depth_overlap, ab_depth_loop_clipped_k, ab_depth_loop_clipped_spatial };

kernel::generated generate(kernel::target processor, kernel::configuration_id id,
                           const kernel::configuration& config,
                           llvm::raw_ostream* optimized_ir = nullptr,
                           kernel::llvm_scheduler scheduler = kernel::llvm_scheduler::default_strategy,
                           const compilation_pipeline& pipeline = default_pipeline(),
                           grouped_tensor_dma tensor_dma = grouped_tensor_dma::off);

}
