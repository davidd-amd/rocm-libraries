// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"

#include <llvm/IR/IntrinsicsAMDGPU.h>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned elements_per_lane = 4;
constexpr unsigned k_per_mfma = 16;

llvm::Value* load_operand(ir_builder& ir, llvm::Value* matrix_base, llvm::Value* index,
                          llvm::Value* valid)
{
    auto* before = ir.GetInsertBlock();
    auto* function = before->getParent();
    auto* read = llvm::BasicBlock::Create(ir.getContext(), "operand.read", function);
    auto* join = llvm::BasicBlock::Create(ir.getContext(), "operand.join", function);
    auto* half = ir.getHalfTy();
    ir.CreateCondBr(valid, read, join);

    ir.SetInsertPoint(read);
    auto* address = ir.CreateGEP(half, matrix_base, index);
    auto* loaded = ir.CreateAlignedLoad(half, address, llvm::Align(2));
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* result = ir.CreatePHI(half, 2);
    result->addIncoming(llvm::Constant::getNullValue(half), before);
    result->addIncoming(loaded, read);
    return result;
}

llvm::Value* load_vector(ir_builder& ir, llvm::Value* base, llvm::Value* first_k,
                         llvm::Value* limit_k, llvm::Value* group_offset,
                         llvm::Value* stride_k, llvm::Value* valid_group)
{
    auto* type = llvm::FixedVectorType::get(ir.getHalfTy(), elements_per_lane);
    llvm::Value* result = llvm::PoisonValue::get(type);
    for (unsigned component = 0; component != elements_per_lane; ++component) {
        auto* k = ir.CreateAdd(first_k, ir.getInt64(component));
        auto* valid = ir.CreateAnd(valid_group, ir.CreateICmpULT(k, limit_k));
        auto* index = ir.CreateAdd(group_offset, ir.CreateMul(k, stride_k));
        auto* element = load_operand(ir, base, index, valid);
        result = ir.CreateInsertElement(result, element, ir.getInt32(component));
    }
    return result;
}

}

operands emit_operands(ir_builder& ir, const extents& size, const traversal& lane,
                        const matrix_view& a, const matrix_view& b, llvm::Value* k_tile)
{
    auto* word = ir.getInt64Ty();
    auto* first_k = ir.CreateAdd(k_tile, ir.CreateZExt(lane.k_lane, word), "first.k");
    auto* limit_k = ir.CreateZExt(size.k, word);
    auto* valid_row = ir.CreateICmpULT(lane.row, size.m);
    auto* valid_column = ir.CreateICmpULT(lane.operand_column, size.n);
    auto* a_row = ir.CreateMul(ir.CreateZExt(lane.row, word), ir.CreateZExt(a.stride, word));
    auto* b_column = ir.CreateZExt(lane.operand_column, word);
    auto* a_values = load_vector(ir, a.base, first_k, limit_k, a_row, ir.getInt64(1), valid_row);
    auto* b_values = load_vector(ir, b.base, first_k, limit_k, b_column,
                                 ir.CreateZExt(b.stride, word), valid_column);
    return {a_values, b_values};
}

llvm::Value* emit_reduction(ir_builder& ir, const extents& size, const traversal& lane,
                            const matrix_view& a, const matrix_view& b)
{
    auto* before = ir.GetInsertBlock();
    auto* function = before->getParent();
    auto& context = ir.getContext();
    auto* loop = llvm::BasicBlock::Create(context, "reduction", function);
    auto* body = llvm::BasicBlock::Create(context, "reduction.step", function);
    auto* done = llvm::BasicBlock::Create(context, "reduction.done", function);
    auto* accumulator_type = llvm::FixedVectorType::get(ir.getFloatTy(), elements_per_lane);
    auto* k = ir.CreateZExt(size.k, ir.getInt64Ty());
    ir.CreateBr(loop);

    ir.SetInsertPoint(loop);
    auto* tile = ir.CreatePHI(ir.getInt64Ty(), 2, "k.tile");
    auto* accumulator = ir.CreatePHI(accumulator_type, 2, "accumulator");
    tile->addIncoming(ir.getInt64(0), before);
    accumulator->addIncoming(llvm::Constant::getNullValue(accumulator_type), before);
    ir.CreateCondBr(ir.CreateICmpULT(tile, k), body, done);

    ir.SetInsertPoint(body);
    const auto [a_values, b_values] = emit_operands(ir, size, lane, a, b, tile);
    auto* zero = ir.getInt32(0);
    // SourceSwap maps the intrinsic's accumulator columns to the GEMM rows.
    auto* next = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_mfma_f32_16x16x16f16, {},
                                    {b_values, a_values, accumulator, zero, zero, zero});
    auto* next_tile = ir.CreateAdd(tile, ir.getInt64(k_per_mfma));
    auto* backedge = ir.GetInsertBlock();
    ir.CreateBr(loop);
    tile->addIncoming(next_tile, backedge);
    accumulator->addIncoming(next, backedge);

    ir.SetInsertPoint(done);
    return accumulator;
}

}
