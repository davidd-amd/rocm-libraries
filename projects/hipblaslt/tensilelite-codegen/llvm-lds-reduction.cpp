// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-lds-reduction.hpp"
#include "app/ordinary-lds-layout.hpp"

#include <llvm/IR/IntrinsicsAMDGPU.h>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned mfma_k = 16;
constexpr unsigned fragment_width = 4;
constexpr unsigned lds_address_space = 3;

llvm::Value* lds_element(ir_builder& ir, const kernel::configuration& config, llvm::Value* bank,
                         unsigned side, llvm::Value* index) {
    auto* bytes = ir.CreateMul(index, ir.getInt32(ordinary_element_bytes));
    auto* intervals = ir.CreateUDiv(bytes, ir.getInt32(ordinary_lds_padding_intervals[side]));
    auto* padding = ir.CreateMul(intervals, ir.getInt32(ordinary_lds_padding_bytes[side]));
    const auto layout = make_ordinary_lds_layout(config);
    auto* tensor = ir.CreateGEP(ir.getInt8Ty(), bank, ir.getInt32(side ? layout.tensor_stride_bytes : 0));
    return ir.CreateGEP(ir.getInt8Ty(), tensor, ir.CreateAdd(bytes, padding), "lds.element");
}

void barrier(ir_builder& ir) {
    const auto workgroup = ir.getContext().getOrInsertSyncScopeID("workgroup");
    ir.CreateFence(llvm::AtomicOrdering::Release, workgroup);
    ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_s_barrier, {}, {});
    ir.CreateFence(llvm::AtomicOrdering::Acquire, workgroup);
}

}

llvm::Value* lds_bank(ir_builder& ir, const kernel::configuration& config,
                      llvm::Value* storage, llvm::Value* block) {
    const auto layout = make_ordinary_lds_layout(config);
    auto* bank = ir.CreateAnd(ir.CreateTruncOrBitCast(block, ir.getInt32Ty()), ir.getInt32(1));
    return ir.CreateGEP(ir.getInt8Ty(), storage, ir.CreateMul(bank, ir.getInt32(layout.bank_bytes)));
}

void stage_lds(ir_builder& ir, const kernel::configuration& config, const extents& size,
               const traversal& lane, const matrix_view& a, const matrix_view& b,
               llvm::Value* workitem, llvm::Value* start_k, llvm::Value* bank) {
    const auto [rows, columns] = config.macro_tile;
    const auto depth = config.depth_u;
    const auto threads = config.max_workgroup_size;
    auto* row_base = ir.CreateMul(lane.tile_x, ir.getInt32(rows));
    auto* column_base = ir.CreateMul(lane.tile_y, ir.getInt32(columns));
    auto* wide = ir.getInt64Ty();

    const auto stage_matrix = [&](unsigned side, unsigned width, unsigned elements,
                                  const matrix_view& matrix, llvm::Value* base, llvm::Value* extent) {
        if (elements % threads)
            throw std::invalid_argument("LDS pilot requires an even distribution of tile elements");
        for (unsigned first = 0; first < elements; first += threads) {
            auto* index = ir.CreateAdd(workitem, ir.getInt32(first));
            auto* major = ir.CreateUDiv(index, ir.getInt32(width));
            auto* minor = ir.CreateURem(index, ir.getInt32(width));
            auto* free = ir.CreateAdd(base, side ? minor : major);
            auto* k = ir.CreateAdd(start_k, ir.CreateZExt(side ? major : minor, wide));
            auto* valid = ir.CreateAnd(ir.CreateICmpULT(free, extent),
                                       ir.CreateICmpULT(k, ir.CreateZExt(size.k, wide)));
            auto* free64 = ir.CreateZExt(free, wide);
            auto* address = ir.CreateAdd(
                ir.CreateMul(side ? k : free64, ir.CreateZExt(matrix.stride, wide)),
                side ? free64 : k);
            auto* value = load_operand(ir, matrix.base, address, valid);
            ir.CreateAlignedStore(value, lds_element(ir, config, bank, side, index), llvm::Align(2));
        }
    };
    stage_matrix(0, depth, rows * depth, a, row_base, size.m);
    stage_matrix(1, columns, depth * columns, b, column_base, size.n);
}

operands read_lds(ir_builder& ir, const kernel::configuration& config, const traversal& lane,
                  llvm::Value* inner_k, llvm::Value* bank) {
    const auto [rows, columns] = config.macro_tile;
    auto* row = ir.CreateURem(lane.row, ir.getInt32(rows));
    auto* column = ir.CreateURem(lane.operand_column, ir.getInt32(columns));
    auto* k_base = ir.CreateAdd(inner_k, lane.k_lane);
    auto* vector = llvm::FixedVectorType::get(ir.getHalfTy(), fragment_width);
    llvm::Value* a = llvm::PoisonValue::get(vector);
    llvm::Value* b = llvm::PoisonValue::get(vector);
    for (unsigned i = 0; i < fragment_width; ++i) {
        auto* k = ir.CreateAdd(k_base, ir.getInt32(i));
        auto* a_index = ir.CreateAdd(ir.CreateMul(row, ir.getInt32(config.depth_u)), k);
        auto* b_index = ir.CreateAdd(ir.CreateMul(k, ir.getInt32(columns)), column);
        auto* a_value = ir.CreateAlignedLoad(ir.getHalfTy(), lds_element(ir, config, bank, 0, a_index),
                                             llvm::Align(2));
        auto* b_value = ir.CreateAlignedLoad(ir.getHalfTy(), lds_element(ir, config, bank, 1, b_index),
                                             llvm::Align(2));
        a = ir.CreateInsertElement(a, a_value, ir.getInt32(i));
        b = ir.CreateInsertElement(b, b_value, ir.getInt32(i));
    }
    return {a, b};
}

llvm::Value* emit_lds_reduction(ir_builder& ir, const kernel::configuration& config, const extents& size,
                               const traversal& lane, const matrix_view& a, const matrix_view& b,
                               const split_plan& split, llvm::Value* workitem) {
    if (config.depth_u != 2 * mfma_k || split.depth_u != config.depth_u)
        throw std::invalid_argument("LDS pilot requires two MFMA steps per block");

    auto* entry = ir.GetInsertBlock();
    auto* function = entry->getParent();
    auto& context = ir.getContext();
    auto* storage_type = llvm::ArrayType::get(ir.getInt8Ty(), make_ordinary_lds_layout(config).allocated_bytes);
    auto* storage = new llvm::GlobalVariable(*function->getParent(), storage_type, false,
        llvm::GlobalValue::InternalLinkage, llvm::UndefValue::get(storage_type), function->getName() + ".lds",
        nullptr, llvm::GlobalVariable::NotThreadLocal, lds_address_space);
    storage->setAlignment(llvm::Align(ordinary_lds_alignment));

    const auto block = [&](llvm::StringRef name) { return llvm::BasicBlock::Create(context, name, function); };
    auto* loop = block("lds.reduction");
    auto* stage = block("lds.stage");
    auto* second = block("lds.second.mfma");
    auto* release = block("lds.release");
    auto* done = block("lds.done");
    auto* accumulator_type = llvm::FixedVectorType::get(ir.getFloatTy(), fragment_width);
    ir.CreateBr(loop);

    ir.SetInsertPoint(loop);
    auto* index = ir.CreatePHI(ir.getInt64Ty(), 2, "lds.block.index");
    auto* accumulator = ir.CreatePHI(accumulator_type, 2, "lds.accumulator");
    index->addIncoming(ir.getInt64(0), entry);
    accumulator->addIncoming(llvm::Constant::getNullValue(accumulator_type), entry);
    auto* first_step = ir.CreateMul(index, ir.getInt64(2));
    const auto first = emit_reduction_step(ir, split, first_step);
    ir.CreateCondBr(first.active, stage, done);

    ir.SetInsertPoint(stage);
    auto* bank = lds_bank(ir, config, storage, index);
    stage_lds(ir, config, size, lane, a, b, workitem, first.k_tile, bank);
    barrier(ir);
    const auto mfma = [&](unsigned inner, llvm::Value* acc) {
        const auto fragment = read_lds(ir, config, lane, ir.getInt32(inner), bank);
        auto* zero = ir.getInt32(0);
        return ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_mfma_f32_16x16x16f16, {},
                                  {fragment.b, fragment.a, acc, zero, zero, zero});
    };
    auto* after_first = mfma(0, accumulator);
    auto* first_end = ir.GetInsertBlock();
    auto* next_step = ir.CreateAdd(first_step, ir.getInt64(1));
    ir.CreateCondBr(emit_reduction_step(ir, split, next_step).active, second, release);

    ir.SetInsertPoint(second);
    auto* after_second = mfma(mfma_k, after_first);
    ir.CreateBr(release);

    ir.SetInsertPoint(release);
    auto* result = ir.CreatePHI(accumulator_type, 2);
    result->addIncoming(after_first, first_end);
    result->addIncoming(after_second, second);
    // Every wave finishes reading this bank before any wave starts another block.
    barrier(ir);
    auto* next = ir.CreateAdd(index, ir.getInt64(1));
    ir.CreateBr(loop);
    index->addIncoming(next, release);
    accumulator->addIncoming(result, release);

    ir.SetInsertPoint(done);
    return accumulator;
}

}
