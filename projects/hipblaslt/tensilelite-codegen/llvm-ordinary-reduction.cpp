// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"

#include <llvm/Config/llvm-config.h>
#include <llvm/IR/IntrinsicsAMDGPU.h>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned elements_per_lane = 4;

}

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

namespace {

llvm::Value* load_vector(ir_builder& ir, llvm::Value* base, llvm::Value* first_k,
                         llvm::Value* limit_k, llvm::Value* group_offset,
                         llvm::Value* stride_k, llvm::Value* valid_group, unsigned width,
                         unsigned second_eight_gap)
{
    auto* type = llvm::FixedVectorType::get(ir.getHalfTy(), width);
    llvm::Value* result = llvm::PoisonValue::get(type);
    for (unsigned component = 0; component != width; ++component) {
        // For 16x16x32 WMMA the second group starts 16 K elements after the first.
        const auto k_offset = component + (component >= 8 ? second_eight_gap : 0);
        auto* k = ir.CreateAdd(first_k, ir.getInt64(k_offset));
        auto* valid = ir.CreateAnd(valid_group, ir.CreateICmpULT(k, limit_k));
        auto* index = ir.CreateAdd(group_offset, ir.CreateMul(k, stride_k));
        auto* element = load_operand(ir, base, index, valid);
        result = ir.CreateInsertElement(result, element, ir.getInt32(component));
    }
    return result;
}

llvm::Value* load_gfx1250_a(ir_builder& ir, llvm::Value* base, llvm::Value* first_k,
                           llvm::Value* k_tile, llvm::Value* limit_k, llvm::Value* row_offset,
                           llvm::Value* valid_row)
{
    auto* function = ir.GetInsertBlock()->getParent();
    auto& context = ir.getContext();
    auto* wide = llvm::BasicBlock::Create(context, "operand.a.wide", function);
    auto* scalar = llvm::BasicBlock::Create(context, "operand.a.scalar", function);
    auto* join = llvm::BasicBlock::Create(context, "operand.a.ready", function);

    auto* index = ir.CreateAdd(row_offset, first_k);
    auto* address = ir.CreateGEP(ir.getHalfTy(), base, index);
    auto* raw_address = ir.CreatePtrToInt(address, ir.getInt64Ty());
    auto* aligned = ir.CreateICmpEQ(ir.CreateAnd(raw_address, 15), ir.getInt64(0));
    auto* block_end = ir.CreateAdd(k_tile, ir.getInt64(32));
    auto* full_block = ir.CreateICmpULE(block_end, limit_k);
    ir.CreateCondBr(ir.CreateAnd(valid_row, ir.CreateAnd(aligned, full_block)), wide, scalar);

    ir.SetInsertPoint(wide);
    auto* fragment = llvm::FixedVectorType::get(ir.getHalfTy(), 8);
    auto* first = ir.CreateAlignedLoad(fragment, address, llvm::Align(16));
    auto* second_address = ir.CreateGEP(ir.getHalfTy(), address, ir.getInt64(16));
    auto* second = ir.CreateAlignedLoad(fragment, second_address, llvm::Align(16));
    constexpr std::array mask{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    auto* wide_values = ir.CreateShuffleVector(first, second, mask);
    ir.CreateBr(join);

    ir.SetInsertPoint(scalar);
    auto* scalar_values = load_vector(ir, base, first_k, limit_k, row_offset,
                                     ir.getInt64(1), valid_row, 16, 8);
    auto* scalar_done = ir.GetInsertBlock();
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* values = ir.CreatePHI(wide_values->getType(), 2);
    values->addIncoming(wide_values, wide);
    values->addIncoming(scalar_values, scalar_done);
    return values;
}

}

operands emit_operands(ir_builder& ir, const extents& size, const traversal& lane,
                        const matrix_view& a, const matrix_view& b, llvm::Value* k_tile, bool wide_a)
{
    auto* word = ir.getInt64Ty();
    auto* first_k = ir.CreateAdd(k_tile, ir.CreateZExt(lane.k_lane, word), "first.k");
    auto* limit_k = ir.CreateZExt(size.k, word);
    auto* valid_row = ir.CreateICmpULT(lane.row, size.m);
    auto* valid_column = ir.CreateICmpULT(lane.operand_column, size.n);
    auto* a_row = ir.CreateMul(ir.CreateZExt(lane.row, word), ir.CreateZExt(a.stride, word));
    auto* b_column = ir.CreateZExt(lane.operand_column, word);
    const unsigned width = uses_wave32(lane.instruction) ? 16 : elements_per_lane;
    const unsigned second_eight_gap = lane.instruction == matrix_instruction::wmma_32 ? 8 : 0;
    auto* a_values = wide_a
        ? load_gfx1250_a(ir, a.base, first_k, k_tile, limit_k, a_row, valid_row)
        : load_vector(ir, a.base, first_k, limit_k, a_row, ir.getInt64(1),
                      valid_row, width, second_eight_gap);
    auto* b_values = load_vector(ir, b.base, first_k, limit_k, b_column,
                                 ir.CreateZExt(b.stride, word), valid_column, width, second_eight_gap);
    return {a_values, b_values};
}

reduction_step emit_reduction_step(ir_builder& ir, const split_plan& split, llvm::Value* step)
{
    auto* word = ir.getInt64Ty();
    auto* steps_per_block = ir.getInt64(split.depth_u / split.matrix_k);
    auto* full_blocks = ir.CreateZExt(split.full_blocks, word);
    auto* full_steps = ir.CreateMul(full_blocks, steps_per_block);
    auto* is_full = ir.CreateICmpULT(step, full_steps);
    auto* block = ir.CreateUDiv(step, steps_per_block);
    auto* inner_step = ir.CreateSub(step, ir.CreateMul(block, steps_per_block));

    // Rotate the full blocks within this split. The partial tail remains at the global end of K.
    auto* shifted = ir.CreateAdd(block, ir.CreateZExt(split.rotation, word));
    auto* wrapped = ir.CreateSub(shifted, full_blocks);
    auto* local_block = ir.CreateSelect(ir.CreateICmpUGE(shifted, full_blocks), wrapped, shifted);
    auto* global_block = ir.CreateAdd(ir.CreateZExt(split.first_block, word),
        ir.CreateMul(local_block, ir.CreateZExt(split.block_stride, word)));
    auto* full_k = ir.CreateAdd(ir.CreateMul(global_block, ir.getInt64(split.depth_u)),
                                ir.CreateMul(inner_step, ir.getInt64(split.matrix_k)));
    auto* tail_offset = ir.CreateMul(ir.CreateSub(step, full_steps), ir.getInt64(split.matrix_k));
    auto* tail_k = ir.CreateAdd(ir.CreateZExt(split.tail_start, word), tail_offset);
    auto* tail_count = ir.CreateAdd(ir.CreateZExt(split.tail_elements, word), ir.getInt64(split.matrix_k - 1));
    auto* tail_steps = ir.CreateUDiv(tail_count, ir.getInt64(split.matrix_k));
    auto* active = ir.CreateICmpULT(step, ir.CreateAdd(full_steps, tail_steps));
    return {ir.CreateSelect(is_full, full_k, tail_k, "k.tile"), active};
}

llvm::Value* emit_reduction(ir_builder& ir, const extents& size, const traversal& lane,
                            const matrix_view& a, const matrix_view& b, const split_plan* split, bool wide_a)
{
    auto* before = ir.GetInsertBlock();
    auto* function = before->getParent();
    auto& context = ir.getContext();
    auto* loop = llvm::BasicBlock::Create(context, "reduction", function);
    auto* body = llvm::BasicBlock::Create(context, "reduction.step", function);
    auto* done = llvm::BasicBlock::Create(context, "reduction.done", function);
    const bool wave32 = uses_wave32(lane.instruction);
    auto* accumulator_type = llvm::FixedVectorType::get(ir.getFloatTy(), wave32 ? 8 : elements_per_lane);
    ir.CreateBr(loop);

    ir.SetInsertPoint(loop);
    auto* step = ir.CreatePHI(ir.getInt64Ty(), 2, "reduction.index");
    auto* accumulator = ir.CreatePHI(accumulator_type, 2, "accumulator");
    step->addIncoming(ir.getInt64(0), before);
    accumulator->addIncoming(llvm::Constant::getNullValue(accumulator_type), before);
    const auto [k_tile, active] = split ? emit_reduction_step(ir, *split, step)
        : reduction_step{step, ir.CreateICmpULT(step, ir.CreateZExt(size.k, ir.getInt64Ty()))};
    ir.CreateCondBr(active, body, done);

    ir.SetInsertPoint(body);
    const auto [a_values, b_values] = emit_operands(ir, size, lane, a, b, k_tile, wide_a);
    auto* zero = ir.getInt32(0);
    // SourceSwap maps the intrinsic's accumulator columns to the GEMM rows.
    llvm::Value* next;
    switch (lane.instruction) {
    case matrix_instruction::wmma_32:
#if LLVM_VERSION_MAJOR >= 22
        next = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_wmma_f32_16x16x32_f16,
            {accumulator_type, a_values->getType()},
            {ir.getFalse(), b_values, ir.getFalse(), a_values, ir.getInt16(0), accumulator,
             ir.getFalse(), ir.getFalse()});
        break;
#else
        throw std::invalid_argument("gfx1250 requires the ROCm LLVM 22 SDK");
#endif
    case matrix_instruction::wmma_16:
        next = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_wmma_f32_16x16x16_f16,
            {accumulator_type, a_values->getType()}, {b_values, a_values, accumulator});
        break;
    case matrix_instruction::mfma:
        next = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_mfma_f32_16x16x16f16, {},
            {b_values, a_values, accumulator, zero, zero, zero});
        break;
    default:
        throw std::invalid_argument("unknown LLVM matrix instruction");
    }
    auto* next_step = ir.CreateAdd(step, ir.getInt64(split ? 1 : reduction_width(lane.instruction)));
    auto* backedge = ir.GetInsertBlock();
    ir.CreateBr(loop);
    step->addIncoming(next_step, backedge);
    accumulator->addIncoming(next, backedge);

    ir.SetInsertPoint(done);
    return accumulator;
}

}
