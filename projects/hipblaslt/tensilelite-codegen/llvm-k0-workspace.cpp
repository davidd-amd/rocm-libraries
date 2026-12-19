// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"

namespace tensilelite::codegen::llvm_ordinary {
namespace {

llvm::Value* workspace_split_offset(ir_builder& ir, const extents& size, const matrix& c,
                                    llvm::Value* split_index) {
    auto* wide = ir.getInt64Ty();
    auto* first_column = ir.CreateMul(ir.CreateZExt(size.m, wide), ir.CreateZExt(split_index, wide));
    const auto axis_offset = [&](llvm::Value* extent, llvm::Value* stride) {
        // The writer multiplies the axis extent by the split index in a 32-bit register.
        auto* last = ir.CreateSub(extent, ir.getInt32(1));
        auto* split_axis = ir.CreateMul(last, split_index);
        return ir.CreateMul(ir.CreateZExt(split_axis, wide), ir.CreateZExt(stride, wide));
    };
    auto* columns = axis_offset(size.n, c.stride);
    auto* batches = axis_offset(size.batches, c.batch_stride);
    return ir.CreateAdd(ir.CreateAdd(first_column, columns), batches, "workspace.split.offset");
}

}

void emit_workspace_output(ir_builder& ir, const extents& size, const traversal& lane,
                           const matrix& c, const matrix_view& batch_d,
                           llvm::Value* split_index, llvm::Value* accumulator) {
    auto* function = ir.GetInsertBlock()->getParent();
    auto* prepare = llvm::BasicBlock::Create(ir.getContext(), "workspace.prepare", function);
    auto* done = llvm::BasicBlock::Create(ir.getContext(), "workspace.done", function);
    ir.CreateCondBr(ir.CreateICmpULT(lane.row, size.m), prepare, done);

    ir.SetInsertPoint(prepare);
    auto* fp32 = ir.getFloatTy();
    auto* wide = ir.getInt64Ty();
    auto* columns = ir.CreateZExt(size.n, wide);
    auto* column_start = ir.CreateZExt(lane.output_column, wide);
    auto* stride = ir.CreateZExt(batch_d.stride, wide);
    auto* base = ir.CreateAdd(workspace_split_offset(ir, size, c, split_index),
                              ir.CreateZExt(lane.row, wide));

    // The companion conversion kernel owns alpha, beta, scale, bias, and activation.
    const auto count = llvm::cast<llvm::FixedVectorType>(accumulator->getType())->getNumElements();
    for (unsigned element = 0; element < count; ++element) {
        auto* store = llvm::BasicBlock::Create(ir.getContext(), "workspace.store", function);
        auto* column = ir.CreateAdd(column_start, output_element_offset(ir, lane, ir.getInt64(element)));
        ir.CreateCondBr(ir.CreateICmpULT(column, columns), store, done);

        ir.SetInsertPoint(store);
        auto* index = ir.CreateAdd(base, ir.CreateMul(column, stride));
        auto* destination = ir.CreateGEP(fp32, batch_d.base, index);
        ir.CreateStore(ir.CreateExtractElement(accumulator, ir.getInt32(element)), destination);
    }
    ir.CreateBr(done);
    ir.SetInsertPoint(done);
}

}
