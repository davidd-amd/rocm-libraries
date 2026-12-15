// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-lds-reduction.hpp"

#include <llvm/IR/IntrinsicsAMDGPU.h>

#include <algorithm>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned mfma_k = 16;
constexpr unsigned fragment_width = 4;
constexpr unsigned lds_address_space = 3;

llvm::Value* lds_element(ir_builder& ir, const OrdinaryLdsLayout& layout, llvm::Value* bank,
                         unsigned side, llvm::Value* index) {
    auto* bytes = ir.CreateMul(index, ir.getInt32(ordinary_element_bytes));
    auto* intervals = ir.CreateUDiv(bytes, ir.getInt32(layout.padding_intervals[side]));
    auto* padding = ir.CreateMul(intervals, ir.getInt32(ordinary_lds_padding_bytes[side]));
    auto* tensor = ir.CreateGEP(ir.getInt8Ty(), bank, ir.getInt32(side ? layout.tensor_stride_bytes : 0));
    return ir.CreateGEP(ir.getInt8Ty(), tensor, ir.CreateAdd(bytes, padding), "lds.element");
}

void barrier(ir_builder& ir) {
    const auto workgroup = ir.getContext().getOrInsertSyncScopeID("workgroup");
    ir.CreateFence(llvm::AtomicOrdering::Release, workgroup);
    ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_s_barrier, llvm::ArrayRef<llvm::Type*>{}, {});
    ir.CreateFence(llvm::AtomicOrdering::Acquire, workgroup);
}

}

llvm::Value* lds_bank(ir_builder& ir, const OrdinaryLdsLayout& layout,
                      llvm::Value* storage, llvm::Value* block) {
    auto* bank = ir.CreateAnd(ir.CreateTruncOrBitCast(block, ir.getInt32Ty()), ir.getInt32(1));
    return ir.CreateGEP(ir.getInt8Ty(), storage, ir.CreateMul(bank, ir.getInt32(layout.bank_bytes)));
}

namespace {

using prefetched_tile = std::array<std::vector<llvm::Value*>, 2>;

prefetched_tile prefetch_lds(ir_builder& ir, const kernel::configuration& config, const extents& size,
               const traversal& lane, const matrix_view& a, const matrix_view& b,
               llvm::Value* workitem, llvm::Value* start_k) {
    const auto [rows, columns] = config.macro_tile;
    const auto depth = config.depth_u;
    const auto threads = config.max_workgroup_size;
    auto* row_base = ir.CreateMul(lane.tile_x, ir.getInt32(rows));
    auto* column_base = ir.CreateMul(lane.tile_y, ir.getInt32(columns));
    auto* wide = ir.getInt64Ty();

    prefetched_tile tile;
    const auto fetch_matrix = [&](unsigned side, unsigned width, unsigned elements,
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
            tile[side].push_back(load_operand(ir, matrix.base, address, valid));
        }
    };
    fetch_matrix(0, depth, rows * depth, a, row_base, size.m);
    fetch_matrix(1, columns, depth * columns, b, column_base, size.n);
    return tile;
}

void publish_lds(ir_builder& ir, const kernel::configuration& config,
                 const OrdinaryLdsLayout& layout, const prefetched_tile& tile,
                 llvm::Value* workitem, llvm::Value* bank) {
    for (unsigned side = 0; side < tile.size(); ++side) {
        for (unsigned i = 0; i < tile[side].size(); ++i) {
            auto* index = ir.CreateAdd(workitem, ir.getInt32(i * config.max_workgroup_size));
            ir.CreateAlignedStore(tile[side][i], lds_element(ir, layout, bank, side, index), llvm::Align(2));
        }
    }
}

}

void stage_lds(ir_builder& ir, const kernel::configuration& config,
               const OrdinaryLdsLayout& layout, const extents& size,
               const traversal& lane, const matrix_view& a, const matrix_view& b,
               llvm::Value* workitem, llvm::Value* start_k, llvm::Value* bank) {
    auto tile = prefetch_lds(ir, config, size, lane, a, b, workitem, start_k);
    publish_lds(ir, config, layout, tile, workitem, bank);
}

operands read_lds(ir_builder& ir, const kernel::configuration& config,
                  const OrdinaryLdsLayout& layout, const traversal& lane,
                  llvm::Value* inner_k, llvm::Value* bank, llvm::Align bank_alignment) {
    const auto [rows, columns] = config.macro_tile;
    auto* row = ir.CreateURem(lane.row, ir.getInt32(rows));
    auto* column = ir.CreateURem(lane.operand_column, ir.getInt32(columns));
    auto* k_base = ir.CreateAdd(inner_k, lane.k_lane);
    auto* vector = llvm::FixedVectorType::get(ir.getHalfTy(), fragment_width);
    constexpr unsigned fragment_bytes = fragment_width * ordinary_element_bytes;
    static_assert(mfma_k % fragment_width == 0);
    static_assert(ordinary_lds_alignment % fragment_bytes == 0);
    static_assert(ordinary_lds_padding_bytes[0] % fragment_bytes == 0);

    // The A row, padding boundary and MFMA step must start on fragment boundaries.
    if (config.depth_u % fragment_width || layout.padding_intervals[0] % fragment_bytes)
        throw std::invalid_argument("LDS A layout splits a matrix operand fragment");
    auto* a_index = ir.CreateAdd(ir.CreateMul(row, ir.getInt32(config.depth_u)), k_base);
    auto* a_base = lds_element(ir, layout, bank, 0, a_index);
    auto* a = ir.CreateAlignedLoad(vector, a_base, std::min(bank_alignment, llvm::Align(fragment_bytes)),
                                   "lds.a.fragment");
    llvm::Value* b = llvm::PoisonValue::get(vector);
    for (unsigned i = 0; i < fragment_width; ++i) {
        auto* k = ir.CreateAdd(k_base, ir.getInt32(i));
        auto* b_index = ir.CreateAdd(ir.CreateMul(k, ir.getInt32(columns)), column);
        auto* b_value = ir.CreateAlignedLoad(ir.getHalfTy(), lds_element(ir, layout, bank, 1, b_index),
                                             llvm::Align(2));
        b = ir.CreateInsertElement(b, b_value, ir.getInt32(i));
    }
    return {a, b};
}

llvm::Value* emit_lds_reduction(ir_builder& ir, const kernel::configuration& config,
                               const OrdinaryLdsLayout& layout, const extents& size,
                               const traversal& lane, const matrix_view& a, const matrix_view& b,
                               const split_plan& split, llvm::Value* workitem,
                               kernel::global_read_prefetch mode) {
    if (config.depth_u != 2 * mfma_k || split.depth_u != config.depth_u)
        throw std::invalid_argument("LDS pilot requires two MFMA steps per block");

    const bool queued_block = mode == kernel::global_read_prefetch::two_blocks_ahead;
    const bool prefetch_next = mode != kernel::global_read_prefetch::none;
    auto* entry = ir.GetInsertBlock();
    auto* function = entry->getParent();
    auto& context = ir.getContext();
    auto* storage_type = llvm::ArrayType::get(ir.getInt8Ty(), layout.allocated_bytes);
    auto* storage = new llvm::GlobalVariable(*function->getParent(), storage_type, false,
        llvm::GlobalValue::InternalLinkage, llvm::UndefValue::get(storage_type), function->getName() + ".lds",
        nullptr, llvm::GlobalVariable::NotThreadLocal, lds_address_space);
    storage->setAlignment(llvm::Align(ordinary_lds_alignment));

    const auto block = [&](llvm::StringRef name) { return llvm::BasicBlock::Create(context, name, function); };
    auto* loop = block("lds.reduction");
    auto* initial = block("lds.initial");
    auto* prefetch = prefetch_next ? block("lds.prefetch") : nullptr;
    auto* compute = block("lds.compute");
    auto* publish = block("lds.publish");
    auto* second = block("lds.second.mfma");
    auto* release = block("lds.release");
    auto* done = block("lds.done");
    auto* accumulator_type = llvm::FixedVectorType::get(ir.getFloatTy(), fragment_width);
    const auto fetch_if_active = [&](const reduction_step& step, llvm::BasicBlock* issue,
                                     llvm::BasicBlock* ready) {
        auto* skipped = ir.GetInsertBlock();
        ir.CreateCondBr(step.active, issue, ready);
        ir.SetInsertPoint(issue);
        auto tile = prefetch_lds(ir, config, size, lane, a, b, workitem, step.k_tile);
        auto* fetched = ir.GetInsertBlock();
        ir.CreateBr(ready);

        ir.SetInsertPoint(ready);
        for (auto& tensor : tile) {
            for (auto*& value : tensor) {
                auto* operand = ir.CreatePHI(ir.getHalfTy(), 2);
                operand->addIncoming(value, fetched);
                operand->addIncoming(llvm::PoisonValue::get(ir.getHalfTy()), skipped);
                value = operand;
            }
        }
        return tile;
    };
    const auto first = emit_reduction_step(ir, split, ir.getInt64(0));
    ir.CreateCondBr(first.active, initial, done);

    ir.SetInsertPoint(initial);
    stage_lds(ir, config, layout, size, lane, a, b, workitem, first.k_tile, storage);
    prefetched_tile carried;
    if (queued_block) {
        // Prime the register queue with block 1 after placing block 0 in LDS.
        const auto next = emit_reduction_step(ir, split, ir.getInt64(2));
        auto* issue = block("lds.prefetch.initial");
        auto* ready = block("lds.prefetch.ready");
        carried = fetch_if_active(next, issue, ready);
    }
    auto* staged = ir.GetInsertBlock();
    ir.CreateBr(loop);

    ir.SetInsertPoint(loop);
    auto* index = ir.CreatePHI(ir.getInt64Ty(), 2, "lds.block.index");
    auto* accumulator = ir.CreatePHI(accumulator_type, 2, "lds.accumulator");
    accumulator->addIncoming(llvm::Constant::getNullValue(accumulator_type), staged);
    index->addIncoming(ir.getInt64(0), staged);
    for (auto& tensor : carried) {
        for (auto*& value : tensor) {
            auto* operand = ir.CreatePHI(ir.getHalfTy(), 2, "lds.carried");
            operand->addIncoming(value, staged);
            value = operand;
        }
    }
    barrier(ir);
    auto* bank = lds_bank(ir, layout, storage, index);
    auto* first_step = ir.CreateMul(index, ir.getInt64(2));
    auto* next_index = ir.CreateAdd(index, ir.getInt64(1));
    const auto upcoming = emit_reduction_step(ir, split, ir.CreateAdd(first_step, ir.getInt64(2)));
    prefetched_tile queued;
    if (prefetch_next) {
        // A reduction step advances 16 elements. Two steps make an LDS block.
        const auto to_fetch = queued_block
            ? emit_reduction_step(ir, split, ir.CreateAdd(first_step, ir.getInt64(4)))
            : upcoming;
        queued = fetch_if_active(to_fetch, prefetch, compute);
    } else {
        ir.CreateBr(compute);
        ir.SetInsertPoint(compute);
    }
    const auto mfma = [&](unsigned inner, llvm::Value* acc) {
        const auto fragment = read_lds(ir, config, layout, lane, ir.getInt32(inner), bank,
                                       llvm::Align(ordinary_lds_alignment));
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
    // All LDS readers leave the current bank before the pipeline advances.
    barrier(ir);
    ir.CreateCondBr(upcoming.active, publish, done);

    ir.SetInsertPoint(publish);
    auto* next_bank = lds_bank(ir, layout, storage, next_index);
    if (prefetch_next)
        publish_lds(ir, config, layout, queued_block ? carried : queued, workitem, next_bank);
    else
        stage_lds(ir, config, layout, size, lane, a, b, workitem, upcoming.k_tile, next_bank);
    auto* published = ir.GetInsertBlock();
    ir.CreateBr(loop);
    index->addIncoming(next_index, published);
    accumulator->addIncoming(result, published);
    // The carried operands belong to the next block. Both paths use the same
    // publish guard, so inactive queue entries cannot reach an LDS store.
    for (unsigned side = 0; side < carried.size(); ++side) {
        for (unsigned i = 0; i < carried[side].size(); ++i)
            llvm::cast<llvm::PHINode>(carried[side][i])->addIncoming(queued[side][i], published);
    }

    ir.SetInsertPoint(done);
    auto* final = ir.CreatePHI(accumulator_type, 2);
    final->addIncoming(llvm::Constant::getNullValue(accumulator_type), entry);
    final->addIncoming(result, release);
    return final;
}

}
