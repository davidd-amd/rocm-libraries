// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "llvm-ordinary-builders.hpp"
#include "app/ordinary-lds-layout.hpp"

namespace tensilelite::codegen::llvm_ordinary {

enum class staging_mode { scalar, wide, wide_a, wide_b, wide_transpose, wide_lds_transpose };
enum class lds_publication { normal, early, alternating };

llvm::Value* load_operand(ir_builder& ir, llvm::Value* base, llvm::Value* index, llvm::Value* valid);

llvm::Value* lds_bank(ir_builder& ir, const OrdinaryLdsLayout& layout,
                      llvm::Value* storage, llvm::Value* block);
void stage_lds(ir_builder& ir, const kernel::configuration& config,
               const OrdinaryLdsLayout& layout, const extents& size,
               const traversal& lane, const matrix_view& a, const matrix_view& b,
               llvm::Value* workitem, llvm::Value* start_k, llvm::Value* bank);
operands read_lds(ir_builder& ir, const kernel::configuration& config,
                  const OrdinaryLdsLayout& layout, const traversal& lane,
                  llvm::Value* inner_k, llvm::Value* bank, llvm::Align bank_alignment);
llvm::Value* emit_lds_reduction(ir_builder& ir, const kernel::configuration& config,
                               const OrdinaryLdsLayout& layout, const extents& size,
                               const traversal& lane, const matrix_view& a, const matrix_view& b,
                               const split_plan& split, llvm::Value* workitem,
                               kernel::global_read_prefetch mode, staging_mode staging,
                               lds_publication publication, kernel::lds_tail_staging tail_staging);

}
