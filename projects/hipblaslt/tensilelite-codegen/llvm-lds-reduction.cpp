// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-lds-reduction.hpp"

#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/CFG.h>
#include <llvm/IR/IntrinsicsAMDGPU.h>
#include <llvm/Transforms/Utils/Cloning.h>

#include <algorithm>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned lds_address_space = 3;
constexpr unsigned wide_staging_elements = 4;
constexpr unsigned wide_staging_bytes = wide_staging_elements * ordinary_element_bytes;
constexpr unsigned mfma_wave_size = 64;

llvm::Value* exchange_b_groups(ir_builder& ir, const OrdinaryLdsLayout& layout, llvm::Value* index) {
    if (!layout.b_xor_shift)
        return index;
    // Keep each 16-byte vector contiguous while the row chooses its column group.
    auto* row = ir.CreateUDiv(index, ir.getInt32(layout.b_columns));
    auto* groups = ir.CreateShl(ir.CreateLShr(row, ir.getInt32(*layout.b_xor_shift)), ir.getInt32(3));
    return ir.CreateXor(index, ir.CreateAnd(groups, ir.getInt32(layout.b_columns - 8)));
}

llvm::Value* lds_element(ir_builder& ir, const OrdinaryLdsLayout& layout, llvm::Value* bank,
                         unsigned side, llvm::Value* index, bool physical_index = false) {
    if (side == 1 && !physical_index)
        index = exchange_b_groups(ir, layout, index);
    auto* bytes = ir.CreateMul(index, ir.getInt32(ordinary_element_bytes));
    auto* intervals = ir.CreateUDiv(bytes, ir.getInt32(layout.padding_intervals[side]));
    auto* padding = ir.CreateMul(intervals, ir.getInt32(layout.padding_bytes[side]));
    auto* tensor = ir.CreateGEP(ir.getInt8Ty(), bank, ir.getInt32(side ? layout.tensor_stride_bytes : 0));
    return ir.CreateGEP(ir.getInt8Ty(), tensor, ir.CreateAdd(bytes, padding), "lds.element");
}


}

llvm::Value* lds_bank(ir_builder& ir, const OrdinaryLdsLayout& layout,
                      llvm::Value* storage, llvm::Value* block) {
    if (layout.banks == 1)
        return storage;
    auto* index = ir.CreateTruncOrBitCast(block, ir.getInt32Ty());
    auto* bank = layout.banks == 2 ? ir.CreateAnd(index, ir.getInt32(1))
                                  : ir.CreateURem(index, ir.getInt32(layout.banks));
    return ir.CreateGEP(ir.getInt8Ty(), storage, ir.CreateMul(bank, ir.getInt32(layout.bank_bytes)));
}

namespace {

using prefetched_tile = std::array<std::vector<llvm::Value*>, 2>;

bool paired_lds_reads(const kernel::configuration& config) {
    return config.operand_copy == kernel::lds_operand_copy::wide_ab_paired_lds;
}

bool b_k_major_lds(const kernel::configuration& config) {
    return config.operand_copy == kernel::lds_operand_copy::wide_ab_k_major_b || paired_lds_reads(config);
}

llvm::Value* paired_lds_index(ir_builder& ir, llvm::Value* index) {
    // Interleave the original first and second K16 four-half groups within each K32 pair.
    auto* lane_group = ir.CreateShl(ir.CreateAnd(index, ir.getInt32(12)), 1);
    auto* second_step = ir.CreateLShr(ir.CreateAnd(index, ir.getInt32(16)), 2);
    return ir.CreateOr(ir.CreateAnd(index, ir.getInt32(~28u)), ir.CreateOr(lane_group, second_step));
}

bool groups_b_by_k(const kernel::configuration& config) {
    return config.operands.b == kernel::contiguous_axis::reduction &&
        (kernel::explicit_register_128_b_copy(config.operand_copy)
         || b_k_major_lds(config));
}
using staging_widths = std::array<unsigned, 2>;
using staging_global_bases = std::array<llvm::Value*, 2>;
constexpr staging_widths scalar_widths{1, 1};
struct lds_copy_destination {
    const OrdinaryLdsLayout& layout;
    llvm::Value* bank;
};


std::array<llvm::Value*, 2> staging_first_elements(ir_builder& ir, llvm::Value* workitem,
                                                  const staging_widths& widths) {
    const auto first_element = [&](unsigned width) {
        return width == 1 ? workitem : ir.CreateMul(workitem, ir.getInt32(width));
    };
    auto* a = first_element(widths[0]);
    auto* b = widths[1] == widths[0] ? a : first_element(widths[1]);
    return {a, b};
}

struct staged_group {
    llvm::BasicBlock* skipped = nullptr;
    llvm::BasicBlock* ready = nullptr;
};

staged_group begin_staged_group(ir_builder& ir, llvm::Value* workitem,
                                unsigned available_groups, unsigned threads) {
    if (available_groups >= threads)
        return {};
    auto* skipped = ir.GetInsertBlock();
    auto* function = skipped->getParent();
    auto* active = llvm::BasicBlock::Create(ir.getContext(), "lds.copy.active", function);
    auto* ready = llvm::BasicBlock::Create(ir.getContext(), "lds.copy.ready", function);
    ir.CreateCondBr(ir.CreateICmpULT(workitem, ir.getInt32(available_groups)), active, ready);
    ir.SetInsertPoint(active);
    return {skipped, ready};
}

llvm::Value* end_staged_group(ir_builder& ir, const staged_group& group, llvm::Value* value = nullptr) {
    if (!group.ready)
        return value;
    auto* active = ir.GetInsertBlock();
    ir.CreateBr(group.ready);
    ir.SetInsertPoint(group.ready);
    if (!value)
        return nullptr;
    auto* selected = ir.CreatePHI(value->getType(), 2);
    selected->addIncoming(value, active);
    selected->addIncoming(llvm::PoisonValue::get(value->getType()), group.skipped);
    return selected;
}

llvm::Value* preshuffled_offset(ir_builder& ir, llvm::Value* free, llvm::Value* k,
                                   llvm::Value* logical_k) {
    auto* padded_k = ir.CreateAnd(ir.CreateAdd(logical_k, ir.getInt64(31)), ir.getInt64(~31ull));
    auto* free_block_offset = ir.CreateMul(ir.CreateAnd(free, ir.getInt64(~15ull)), padded_k);
    auto* flat_k_block_offset = ir.CreateShl(ir.CreateAnd(k, ir.getInt64(~7ull)), 4);
    auto* free_lane_offset = ir.CreateShl(ir.CreateAnd(free, ir.getInt64(15)), 3);
    auto* k_lane_offset = ir.CreateAnd(k, ir.getInt64(7));
    return ir.CreateAdd(ir.CreateAdd(free_block_offset, flat_k_block_offset),
                        ir.CreateAdd(free_lane_offset, k_lane_offset));
}

llvm::Value* aligned_operand(ir_builder& ir, const matrix_view& matrix, unsigned elements) {
    auto* address = ir.CreatePtrToInt(matrix.base, ir.getInt64Ty());
    auto* base_aligned = ir.CreateICmpEQ(ir.CreateAnd(address, elements * ordinary_element_bytes - 1), ir.getInt64(0));
    auto* stride_aligned = ir.CreateICmpEQ(ir.CreateAnd(matrix.stride, elements - 1), ir.getInt32(0));
    return ir.CreateAnd(base_aligned, stride_aligned);
}

llvm::Value* bounded_operand_offset(ir_builder& ir, llvm::Value* major_extent, llvm::Value* minor_extent,
                                    llvm::Value* stride, llvm::StringRef name) {
    auto* i64 = ir.getInt64Ty();
    auto* last_major = ir.CreateZExt(ir.CreateSub(major_extent, ir.getInt32(1)), i64);
    auto* last_row = ir.CreateMul(last_major, ir.CreateZExt(stride, i64));
    auto* extent_elements = ir.CreateAdd(last_row, ir.CreateZExt(minor_extent, i64));
    // The last complete vector and its entire byte range must fit the narrow offset.
    auto* fits = ir.CreateICmpULE(extent_elements, ir.getInt64(UINT32_MAX / ordinary_element_bytes));
    return ir.CreateAnd(ir.CreateICmpNE(major_extent, ir.getInt32(0)), fits, name);
}

llvm::Value* uniform_operand_base(ir_builder& ir, const matrix_view& matrix) {
    // The workgroup ticket broadcast gives every lane the same effective batch base.
    auto* i64 = ir.getInt64Ty();
    auto* address = ir.CreatePtrToInt(matrix.base, i64);
    auto* base = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_readfirstlane, {i64}, {address});
    return ir.CreateIntToPtr(base, matrix.base->getType());
}

llvm::Value* whole_tile_axis(ir_builder& ir, llvm::Value* tile, unsigned width, llvm::Value* extent) {
    return ir.CreateICmpULT(tile, ir.CreateUDiv(extent, ir.getInt32(width)));
}

llvm::Value* complete_k_panel(ir_builder& ir, llvm::Value* start, unsigned depth, llvm::Value* size) {
    auto* end = ir.CreateAdd(start, ir.getInt64(depth));
    return ir.CreateICmpULE(end, ir.CreateZExt(size, ir.getInt64Ty()));
}

void join_operand_fragments(ir_builder& ir, std::vector<llvm::Value*>& selected,
                            const std::vector<llvm::Value*>& fallback,
                            llvm::BasicBlock* selected_end, llvm::BasicBlock* fallback_end) {
    for (unsigned part = 0; part < selected.size(); ++part) {
        auto*& value = selected[part];
        auto* phi = ir.CreatePHI(value->getType(), 2);
        phi->addIncoming(value, selected_end);
        phi->addIncoming(fallback[part], fallback_end);
        value = phi;
    }
}

prefetched_tile load_lds_operands(ir_builder& ir, const kernel::configuration& config, const extents& size,
                             const traversal& lane, const matrix_view& a, const matrix_view& b,
                             llvm::Value* workitem, llvm::Value* start_k, const staging_widths& widths,
                             bool partial_k = false, const lds_copy_destination* direct = nullptr,
                             staging_global_bases global_bases = {}) {
    const auto [rows, columns] = config.macro_tile;
    const auto depth = config.depth_u;
    auto* row_base = ir.CreateMul(lane.tile_x, ir.getInt32(rows));
    auto* column_base = ir.CreateMul(lane.tile_y, ir.getInt32(columns));
    auto* wide = ir.getInt64Ty();
    const auto first_element = staging_first_elements(ir, workitem, widths);
    const bool store_64 = kernel::lds_store_64(config.operand_copy);

    prefetched_tile tile;
    const auto fetch_matrix = [&](unsigned side, unsigned width, unsigned elements,
                                  const matrix_view& matrix, llvm::Value* base, llvm::Value* extent,
                                  bool vector_read = false) {
        const auto elements_per_load = widths[side];
        const auto elements_per_step = config.max_workgroup_size * elements_per_load;
        const bool scalar = elements_per_load == 1;
        const bool b_k_group = side == 1 && (!scalar || b_k_major_lds(config)) && groups_b_by_k(config);
        const bool k_in_minor = side == 0 || b_k_group;
        const auto group_width = b_k_group ? depth : width;
        if (group_width % elements_per_load || elements % elements_per_load
            || (elements % elements_per_step && !kernel::register_128_copy(config.operand_copy)))
            throw std::invalid_argument("LDS staging groups must fit evenly within each tile");
        for (unsigned first = 0; first < elements; first += elements_per_step) {
            const auto group = begin_staged_group(ir, workitem, (elements - first) / elements_per_load,
                                                  config.max_workgroup_size);
            auto* index = ir.CreateAdd(first_element[side], ir.getInt32(first));
            // Direct copies write to fixed contiguous lane offsets, so permute the source B groups.
            auto* logical = direct && side == 1 ? exchange_b_groups(ir, direct->layout, index) : index;
            auto* major = ir.CreateUDiv(logical, ir.getInt32(group_width));
            auto* minor = ir.CreateURem(logical, ir.getInt32(group_width));
            auto* free = ir.CreateAdd(base, k_in_minor ? major : minor);
            auto* k = ir.CreateAdd(start_k, ir.CreateZExt(k_in_minor ? minor : major, wide));
            auto* valid = scalar ? ir.CreateAnd(ir.CreateICmpULT(free, extent),
                                                ir.CreateICmpULT(k, ir.CreateZExt(size.k, wide))) : nullptr;
            auto* free64 = ir.CreateZExt(free, wide);
            const auto contiguous = side ? config.operands.b : config.operands.a;
            const bool free_contiguous = contiguous == kernel::contiguous_axis::free;
            const auto order = side ? config.operands.b_order : config.operands.a_order;
            auto* narrow_base = global_bases[side];
            const auto address = [&]() -> llvm::Value* {
                if (narrow_base)
                    return nullptr;
                if (order == kernel::storage_order::col16_4r8)
                    return preshuffled_offset(ir, free64, k, ir.CreateZExt(size.k, wide));
                return ir.CreateAdd(ir.CreateMul(free_contiguous ? k : free64,
                                                ir.CreateZExt(matrix.stride, wide)),
                                    free_contiguous ? free64 : k);
            }();
            llvm::Value* fragment = nullptr;
            if (narrow_base) {
                // Wide eligibility bounds the entire matrix view and makes every vector complete.
                auto* k32 = ir.CreateTrunc(k, ir.getInt32Ty());
                auto* major_index = free_contiguous ? k32 : free;
                auto* minor_index = free_contiguous ? free : k32;
                auto* offset = ir.CreateMul(ir.CreateAdd(ir.CreateMul(major_index, matrix.stride), minor_index),
                                            ir.getInt32(ordinary_element_bytes),
                                            side ? "b.global.offset" : "a.global.offset");
                auto* group = llvm::FixedVectorType::get(ir.getHalfTy(), elements_per_load);
                auto* pointer = ir.CreateGEP(ir.getInt8Ty(), narrow_base, ir.CreateZExt(offset, wide));
                fragment = ir.CreateAlignedLoad(group, pointer,
                    llvm::Align(elements_per_load * ordinary_element_bytes),
                    side ? "b.global.fragment" : "a.global.fragment");
            } else if (direct) {
                // The instruction's LDS address is the base of a wave's contiguous range.
                auto* wave_base = ir.CreateAnd(index, ir.getInt32(~(mfma_wave_size * elements_per_load - 1)));
                auto* lds = lds_element(ir, direct->layout, direct->bank, side, wave_base, true);
                auto* source = ir.CreateGEP(ir.getHalfTy(), matrix.base, address);
                ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_global_load_lds, {},
                    {source, lds, ir.getInt32(elements_per_load * ordinary_element_bytes),
                     ir.getInt32(0), ir.getInt32(0)});
            } else if (scalar) {
                fragment = load_operand(ir, matrix.base, address, valid, config.operands.encodings[side]);
            } else if (partial_k || (store_64 && !vector_read)) {
                auto* group = llvm::FixedVectorType::get(ir.getHalfTy(), elements_per_load);
                fragment = llvm::PoisonValue::get(group);
                for (unsigned element = 0; element < elements_per_load; ++element) {
                    llvm::Value* offset = ir.getInt64(element);
                    auto* element_k = k_in_minor ? ir.CreateAdd(k, offset) : k;
                    auto* in_bounds = ir.CreateICmpULT(element_k, ir.CreateZExt(size.k, wide));
                    if (store_64) {
                        // A groups four K values in LDS. B groups four columns but reads K-contiguous global rows.
                        auto* element_free = k_in_minor ? free : ir.CreateAdd(free, ir.getInt32(element));
                        in_bounds = ir.CreateAnd(in_bounds, ir.CreateICmpULT(element_free, extent));
                        if (!k_in_minor)
                            offset = ir.CreateMul(offset, ir.CreateZExt(matrix.stride, wide));
                    }
                    auto* value = load_operand(ir, matrix.base, ir.CreateAdd(address, offset), in_bounds);
                    fragment = ir.CreateInsertElement(fragment, value, ir.getInt32(element));
                }
            } else {
                auto* address_ptr = ir.CreateGEP(ir.getHalfTy(), matrix.base, address);
                auto* group = llvm::FixedVectorType::get(ir.getHalfTy(), elements_per_load);
                const auto alignment = llvm::Align(elements_per_load * ordinary_element_bytes);
                fragment = ir.CreateAlignedLoad(group, address_ptr, alignment, "staging.fragment");
            }
            if (auto* loaded = end_staged_group(ir, group, fragment))
                tile[side].push_back(loaded);
        }
    };
    const auto fetch_operand = [&](unsigned side, unsigned packed_extent, unsigned free_extent,
                                   const matrix_view& matrix, llvm::Value* base, llvm::Value* extent,
                                   llvm::Value* tile_index, bool vectorize) {
        if (!vectorize || global_bases[side]) {
            fetch_matrix(side, packed_extent, free_extent * depth, matrix, base, extent);
            return;
        }
        auto* function = ir.GetInsertBlock()->getParent();
        const llvm::StringRef prefix = side == 0 ? "lds.a." : "lds.b.";
        auto* vector = llvm::BasicBlock::Create(ir.getContext(), prefix + "vector", function);
        auto* scalar = llvm::BasicBlock::Create(ir.getContext(), prefix + "scalar", function);
        auto* ready = llvm::BasicBlock::Create(ir.getContext(), prefix + "ready", function);
        // The effective batch view and K origin must align every four-half read.
        auto* operand_aligned = aligned_operand(ir, matrix, widths[side]);
        auto* k_aligned = ir.CreateICmpEQ(ir.CreateAnd(start_k, ir.getInt64(widths[side] - 1)), ir.getInt64(0));
        auto* full_k = complete_k_panel(ir, start_k, depth, size.k);
        auto* full_tile = whole_tile_axis(ir, tile_index, free_extent, extent);
        ir.CreateCondBr(ir.CreateAnd(ir.CreateAnd(operand_aligned, k_aligned), ir.CreateAnd(full_k, full_tile)),
                        vector, scalar);

        ir.SetInsertPoint(vector);
        fetch_matrix(side, packed_extent, free_extent * depth, matrix, base, extent, true);
        auto vector_values = std::move(tile[side]);
        tile[side].clear();
        auto* vector_end = ir.GetInsertBlock();
        ir.CreateBr(ready);

        ir.SetInsertPoint(scalar);
        fetch_matrix(side, packed_extent, free_extent * depth, matrix, base, extent);
        auto* scalar_end = ir.GetInsertBlock();
        ir.CreateBr(ready);

        ir.SetInsertPoint(ready);
        join_operand_fragments(ir, vector_values, tile[side], vector_end, scalar_end);
        tile[side] = std::move(vector_values);
    };
    const bool wide_b = b_k_major_lds(config);
    const bool wide_a = wide_b || config.operand_copy == kernel::lds_operand_copy::wide_a_store_64;
    fetch_operand(0, depth, rows, a, row_base, size.m, lane.tile_x, wide_a);
    fetch_operand(1, columns, columns, b, column_base, size.n, lane.tile_y, wide_b);
    return tile;
}

prefetched_tile prefetch_lds(ir_builder& ir, const kernel::configuration& config, const extents& size,
                             const traversal& lane, const matrix_view& a, const matrix_view& b,
                             llvm::Value* workitem, llvm::Value* start_k, const staging_widths& widths,
                             bool wide_k_tail = false, staging_global_bases global_bases = {}) {
    if (!wide_k_tail)
        return load_lds_operands(ir, config, size, lane, a, b, workitem, start_k, widths,
                                false, nullptr, global_bases);

    auto* function = ir.GetInsertBlock()->getParent();
    auto* full = llvm::BasicBlock::Create(ir.getContext(), "lds.full.k", function);
    auto* tail = llvm::BasicBlock::Create(ir.getContext(), "lds.partial.k", function);
    auto* ready = llvm::BasicBlock::Create(ir.getContext(), "lds.k.ready", function);
    ir.CreateCondBr(complete_k_panel(ir, start_k, config.depth_u, size.k), full, tail);
    ir.SetInsertPoint(full);
    auto complete = load_lds_operands(ir, config, size, lane, a, b, workitem, start_k, widths);
    auto* full_end = ir.GetInsertBlock();
    ir.CreateBr(ready);
    ir.SetInsertPoint(tail);
    auto partial = load_lds_operands(ir, config, size, lane, a, b, workitem, start_k, widths, true);
    auto* tail_end = ir.GetInsertBlock();
    ir.CreateBr(ready);
    ir.SetInsertPoint(ready);
    for (unsigned side = 0; side < complete.size(); ++side)
        join_operand_fragments(ir, complete[side], partial[side], full_end, tail_end);
    return complete;
}

void publish_lds(ir_builder& ir, const kernel::configuration& config,
                 const OrdinaryLdsLayout& layout, const prefetched_tile& tile,
                 llvm::Value* workitem, llvm::Value* bank, const staging_widths& widths) {
    const auto first_element = staging_first_elements(ir, workitem, widths);
    for (unsigned side = 0; side < tile.size(); ++side) {
        const auto elements = config.depth_u * config.macro_tile[side];
        const auto step = config.max_workgroup_size * widths[side];
        auto alignment = llvm::commonAlignment(llvm::Align(widths[side] * ordinary_element_bytes),
                                               layout.padding_bytes[side]);
        if (side)
            alignment = llvm::commonAlignment(alignment, layout.tensor_stride_bytes);
        alignment = llvm::commonAlignment(alignment, layout.bank_bytes);
        for (unsigned i = 0; i < tile[side].size(); ++i) {
            const auto first = i * step;
            // The last A group in a 160×32 tile has 128 active workitems.
            const auto group = begin_staged_group(ir, workitem, (elements - first) / widths[side],
                                                  config.max_workgroup_size);
            auto* index = ir.CreateAdd(first_element[side], ir.getInt32(first));
            if (side == 1 && widths[side] > 1 && groups_b_by_k(config) && !b_k_major_lds(config)) {
                // B is grouped by K in registers and stored by column in LDS.
                auto* depth = ir.getInt32(config.depth_u);
                const auto columns = config.macro_tile[1];
                auto* column = ir.CreateUDiv(index, depth);
                auto* k = ir.CreateURem(index, depth);
                auto* first_lds = ir.CreateAdd(ir.CreateMul(k, ir.getInt32(columns)), column);
                for (unsigned element = 0; element < widths[side]; ++element) {
                    auto* lds_index = ir.CreateAdd(first_lds, ir.getInt32(element * columns));
                    auto* value = ir.CreateExtractElement(tile[side][i], ir.getInt32(element));
                    ir.CreateAlignedStore(value, lds_element(ir, layout, bank, side, lds_index),
                                          llvm::Align(ordinary_element_bytes));
                }
            } else {
                if (paired_lds_reads(config))
                    index = paired_lds_index(ir, index);
                ir.CreateAlignedStore(tile[side][i], lds_element(ir, layout, bank, side, index), alignment);
            }
            end_staged_group(ir, group);
        }
    }
}

void stage_tile(ir_builder& ir, const kernel::configuration& config,
                const OrdinaryLdsLayout& layout, const extents& size,
                const traversal& lane, const matrix_view& a, const matrix_view& b,
                llvm::Value* workitem, llvm::Value* start_k, llvm::Value* bank,
                const staging_widths& widths, bool wide_k_tail = false, staging_global_bases global_bases = {}) {
    if (kernel::direct_lds_copy(config.operand_copy) && widths != scalar_widths) {
        const lds_copy_destination destination{layout, bank};
        load_lds_operands(ir, config, size, lane, a, b, workitem, start_k, widths, false, &destination);
        return;
    }
    auto tile = prefetch_lds(ir, config, size, lane, a, b, workitem, start_k, widths, wide_k_tail, global_bases);
    publish_lds(ir, config, layout, tile, workitem, bank, widths);
}

}

void stage_lds(ir_builder& ir, const kernel::configuration& config,
               const OrdinaryLdsLayout& layout, const extents& size,
               const traversal& lane, const matrix_view& a, const matrix_view& b,
               llvm::Value* workitem, llvm::Value* start_k, llvm::Value* bank) {
    stage_tile(ir, config, layout, size, lane, a, b, workitem, start_k, bank, scalar_widths);
}

namespace {

llvm::Value* read_lds_b_transpose(ir_builder& ir, const OrdinaryLdsLayout& layout, unsigned columns,
                                  llvm::Value* column, llvm::Value* k_base, llvm::Value* bank) {
    // Each group of 16 lanes reads four adjacent columns per source lane.
    // The instruction returns four K values from those lanes for one destination column.
    auto* lane = ir.CreateAnd(column, ir.getInt32(15));
    auto* column_group = ir.CreateAnd(column, ir.getInt32(~15u));
    auto* source_row = ir.CreateAdd(k_base, ir.CreateLShr(lane, 2));
    auto* source_column = ir.CreateAdd(column_group, ir.CreateShl(ir.CreateAnd(lane, ir.getInt32(3)), 2));
    const auto read = [&](llvm::Value* row) {
        auto* index = ir.CreateAdd(ir.CreateMul(row, ir.getInt32(columns)), source_column);
        auto* address = lds_element(ir, layout, bank, 1, index);
        auto* values = llvm::FixedVectorType::get(ir.getHalfTy(), 4);
        return ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_ds_read_tr16_b64, {values}, {address});
    };
    auto* low = read(source_row);
    auto* high = read(ir.CreateAdd(source_row, ir.getInt32(4)));
    return ir.CreateShuffleVector(low, high, std::array{0, 1, 2, 3, 4, 5, 6, 7});
}

llvm::Value* read_lds_k_major(ir_builder& ir, const kernel::configuration& config,
                              const OrdinaryLdsLayout& layout, llvm::Value* free, llvm::Value* k_base,
                              llvm::Value* bank, llvm::FixedVectorType* vector, llvm::Align bank_alignment,
                              unsigned side) {
    const auto fragment_width = vector->getNumElements();
    const unsigned fragment_bytes = fragment_width * ordinary_element_bytes;

    // Each row of A or column of B begins on a fragment boundary.
    if (config.depth_u % fragment_width || layout.padding_intervals[side] % fragment_bytes)
        throw std::invalid_argument("K-major LDS layout splits a matrix operand fragment");
    auto* index = ir.CreateAdd(ir.CreateMul(free, ir.getInt32(config.depth_u)), k_base);
    auto* address = lds_element(ir, layout, bank, side, index);
    auto alignment = llvm::commonAlignment(std::min(bank_alignment, llvm::Align(fragment_bytes)),
                                           layout.padding_bytes[side]);
    if (side)
        alignment = llvm::commonAlignment(alignment, layout.tensor_stride_bytes);
    return ir.CreateAlignedLoad(vector, address, alignment, side ? "lds.b.fragment" : "lds.a.fragment");
}

llvm::Value* read_lds_b(ir_builder& ir, const kernel::configuration& config, const OrdinaryLdsLayout& layout,
                       llvm::Value* column, llvm::Value* k_base, llvm::Value* bank,
                       llvm::FixedVectorType* vector, llvm::Align bank_alignment = llvm::Align(ordinary_lds_alignment)) {
    if (b_k_major_lds(config))
        return read_lds_k_major(ir, config, layout, column, k_base, bank, vector, bank_alignment, 1);
    const auto columns = config.macro_tile[1];
    if (config.transpose_lds_b)
        return read_lds_b_transpose(ir, layout, columns, column, k_base, bank);
    llvm::Value* b = llvm::PoisonValue::get(vector);
    for (unsigned i = 0; i < vector->getNumElements(); ++i) {
        auto* k = ir.CreateAdd(k_base, ir.getInt32(i));
        auto* b_index = ir.CreateAdd(ir.CreateMul(k, ir.getInt32(columns)), column);
        auto* b_value = ir.CreateAlignedLoad(ir.getHalfTy(), lds_element(ir, layout, bank, 1, b_index),
                                             llvm::Align(2));
        b = ir.CreateInsertElement(b, b_value, ir.getInt32(i));
    }
    return b;
}

}


operands read_lds(ir_builder& ir, const kernel::configuration& config,
                  const OrdinaryLdsLayout& layout, const traversal& lane,
                  llvm::Value* inner_k, llvm::Value* bank, llvm::Align bank_alignment) {
    const auto [rows, columns] = config.macro_tile;
    auto* row = ir.CreateURem(lane.row, ir.getInt32(rows));
    auto* column = ir.CreateURem(lane.operand_column, ir.getInt32(columns));
    auto* k_base = ir.CreateAdd(inner_k, lane.k_lane);
    const unsigned fragment_width = config.mfma[2] * matrix_extent(lane.instruction) / mfma_wave_size;
    auto* vector = llvm::FixedVectorType::get(ir.getHalfTy(), fragment_width);
    auto* a = read_lds_k_major(ir, config, layout, row, k_base, bank, vector, bank_alignment, 0);
    return {a, read_lds_b(ir, config, layout, column, k_base, bank, vector, bank_alignment)};
}

namespace {

void alternate_reduction_phases(llvm::ArrayRef<llvm::BasicBlock*> phase,
                                llvm::BasicBlock* entry, llvm::BasicBlock* latch,
                                llvm::BasicBlock* exiting, llvm::PHINode* result) {
    auto* header = phase.front();
    llvm::ValueToValueMapTy copies;
    for (auto* block : phase)
        copies[block] = llvm::CloneBasicBlock(block, copies, ".odd", header->getParent());
    for (auto* block : phase)
        for (auto& instruction : *llvm::cast<llvm::BasicBlock>(copies.lookup(block)))
            llvm::RemapInstruction(&instruction, copies,
                                   llvm::RF_NoModuleLevelChanges | llvm::RF_IgnoreMissingLocals);

    auto* next = llvm::cast<llvm::BasicBlock>(copies.lookup(header));
    auto* next_latch = llvm::cast<llvm::BasicBlock>(copies.lookup(latch));
    latch->getTerminator()->replaceUsesOfWith(header, next);
    next_latch->getTerminator()->replaceUsesOfWith(next, header);
    // An entry begins in the even phase. Each backedge then feeds its carried values to the other phase.
    for (auto& phi : header->phis()) {
        const auto edge = phi.getBasicBlockIndex(latch);
        auto* carried = phi.getIncomingValue(edge);
        auto* next_phi = llvm::cast<llvm::PHINode>(copies.lookup(&phi));
        auto* next_carried = next_phi->getIncomingValueForBlock(next_latch);
        next_phi->removeIncomingValue(entry, false);
        next_phi->removeIncomingValue(next_latch, false);
        next_phi->addIncoming(carried, latch);
        phi.setIncomingBlock(edge, next_latch);
        phi.setIncomingValue(edge, next_carried);
    }
    result->addIncoming(copies.lookup(result->getIncomingValueForBlock(exiting)),
                        llvm::cast<llvm::BasicBlock>(copies.lookup(exiting)));
}

struct wave_fragments {
    std::array<llvm::Value*, kernel::fragment_grid::mfma32_axis_limit> a, b;
};

llvm::Value* next_lds_a(ir_builder& ir, const kernel::configuration& config,
                        const OrdinaryLdsLayout& layout, const traversal& lane, llvm::Value* bank,
                        llvm::Value* k_base, llvm::FixedVectorType* vector, unsigned fragment) {
    const auto next = output_fragment(ir, lane, fragment * lane.wave_fragments.columns);
    auto* row = ir.CreateURem(next.row, ir.getInt32(config.macro_tile[0]));
    return read_lds_k_major(ir, config, layout, row, k_base, bank, vector, llvm::Align(ordinary_lds_alignment), 0);
}

llvm::Value* next_lds_b(ir_builder& ir, const kernel::configuration& config,
                        const OrdinaryLdsLayout& layout, const traversal& lane, llvm::Value* bank,
                        llvm::Value* k_base, llvm::FixedVectorType* vector, unsigned fragment) {
    const auto next = output_fragment(ir, lane, fragment);
    auto* column = ir.CreateURem(next.operand_column, ir.getInt32(config.macro_tile[1]));
    return read_lds_b(ir, config, layout, column, k_base, bank, vector);
}

wave_fragments read_all_fragments(ir_builder& ir, const kernel::configuration& config,
                                  const OrdinaryLdsLayout& layout, const traversal& lane, llvm::Value* bank,
                                  std::optional<unsigned> k_pair = std::nullopt) {
    auto* k_base = lane.k_lane;
    const auto first = [&] {
        if (!k_pair)
            return read_lds(ir, config, layout, lane, ir.getInt32(0), bank,
                            llvm::Align(ordinary_lds_alignment));
        k_base = ir.CreateAdd(ir.CreateShl(lane.k_lane, 1), ir.getInt32(*k_pair));
        auto* pair = llvm::FixedVectorType::get(ir.getHalfTy(), 8);
        return operands{next_lds_a(ir, config, layout, lane, bank, k_base, pair, 0),
                        next_lds_b(ir, config, layout, lane, bank, k_base, pair, 0)};
    }();
    auto* type = llvm::cast<llvm::FixedVectorType>(first.a->getType());
    wave_fragments values{{first.a}, {first.b}};
    for (unsigned m = 1; m < lane.wave_fragments.rows; ++m)
        values.a[m] = next_lds_a(ir, config, layout, lane, bank, k_base, type, m);
    for (unsigned n = 1; n < lane.wave_fragments.columns; ++n)
        values.b[n] = next_lds_b(ir, config, layout, lane, bank, k_base, type, n);
    return values;
}

std::array<wave_fragments, 2> split_lds_pairs(ir_builder& ir, const wave_fragments& pairs,
                                              const kernel::fragment_grid& grid) {
    std::array<wave_fragments, 2> fragments{};
    const auto split = [&](const auto& source, auto& low, auto& high, unsigned count) {
        for (unsigned i = 0; i < count; ++i) {
            auto* poison = llvm::PoisonValue::get(source[i]->getType());
            low[i] = ir.CreateShuffleVector(source[i], poison, std::array{0, 1, 2, 3});
            high[i] = ir.CreateShuffleVector(source[i], poison, std::array{4, 5, 6, 7});
        }
    };
    split(pairs.a, fragments[0].a, fragments[1].a, grid.rows);
    split(pairs.b, fragments[0].b, fragments[1].b, grid.columns);
    return fragments;
}

struct lds_a_immediates {
    llvm::Value* base = nullptr;
    unsigned fragment_stride_bytes = 0;
};

llvm::Value* read_lds_a_immediate(ir_builder& ir, const lds_a_immediates& addresses,
                                  llvm::FixedVectorType* vector, unsigned inner, unsigned fragment) {
    const unsigned offset = inner * ordinary_element_bytes + fragment * addresses.fragment_stride_bytes;
    auto* address = ir.CreateConstGEP1_32(ir.getInt8Ty(), addresses.base, offset);
    return ir.CreateAlignedLoad(vector, address, llvm::Align(16), "lds.a.fragment");
}

llvm::Value* compute_lds_fragment(ir_builder& ir, const kernel::configuration& config,
                                  const OrdinaryLdsLayout& layout, const traversal& lane,
                                  llvm::Value* bank, unsigned inner, llvm::Value* acc,
                                  const wave_fragments* ready = nullptr, lds_a_immediates addresses = {}) {
    auto* accumulator_type = llvm::cast<llvm::FixedVectorType>(acc->getType());
    const auto fragment = [&] {
        if (ready)
            return operands{ready->a[0], ready->b[0]};
        if (!addresses.base)
            return read_lds(ir, config, layout, lane, ir.getInt32(inner), bank, llvm::Align(ordinary_lds_alignment));

        const auto columns = config.macro_tile[1];
        auto* column = ir.CreateURem(lane.operand_column, ir.getInt32(columns));
        auto* k_base = ir.CreateAdd(ir.getInt32(inner), lane.k_lane);
        const unsigned fragment_width = config.mfma[2] * matrix_extent(lane.instruction) / mfma_wave_size;
        auto* vector = llvm::FixedVectorType::get(ir.getHalfTy(), fragment_width);
        return operands{read_lds_a_immediate(ir, addresses, vector, inner, 0),
                        read_lds_b(ir, config, layout, column, k_base, bank, vector)};
    }();
    const auto update = [&](llvm::Value* a, llvm::Value* b, llvm::Value* c) {
        return emit_mfma(ir, lane.instruction, config.ab, {a, b}, c);
    };
    if (lane.wave_fragments.size() == 1)
        return update(fragment.a, fragment.b, acc);

    const auto [fragment_rows, fragment_columns] = lane.wave_fragments;
    const auto accumulator_elements = accumulator_width(lane.instruction);
    auto* k_base = ir.CreateAdd(ir.getInt32(inner), lane.k_lane);
    auto* vector = llvm::cast<llvm::FixedVectorType>(fragment.a->getType());
    std::array<llvm::Value*, kernel::fragment_grid::mfma32_axis_limit> b_fragments{fragment.b};
    llvm::Value* result = llvm::PoisonValue::get(accumulator_type);
    // Each A row fragment is shared across N and each B column fragment across M.
    for (unsigned m = 0; m < fragment_rows; ++m) {
        auto* a = fragment.a;
        if (m) {
            if (ready)
                a = ready->a[m];
            else if (addresses.base)
                a = read_lds_a_immediate(ir, addresses, vector, inner, m);
            else
                a = next_lds_a(ir, config, layout, lane, bank, k_base, vector, m);
        }
        for (unsigned n = 0; n < fragment_columns; ++n) {
            if (!m && n)
                b_fragments[n] = ready ? ready->b[n] : next_lds_b(ir, config, layout, lane, bank, k_base, vector, n);
            const auto i = m * fragment_columns + n;
            auto* value = update(a, b_fragments[n], accumulator_fragment(ir, acc, i, accumulator_elements));
            result = ir.CreateIntrinsic(llvm::Intrinsic::vector_insert, {accumulator_type, value->getType()},
                {result, value, ir.getInt64(i * accumulator_elements)});
        }
    }
    return result;
}

llvm::Value* emit_reduction_loop(ir_builder& ir, const kernel::configuration& config,
                                 const OrdinaryLdsLayout& layout, const extents& size,
                                 const traversal& lane, const matrix_view& a, const matrix_view& b,
                                 const split_plan& split, llvm::Value* workitem, llvm::Value* storage,
                                 kernel::global_read_prefetch mode, const staging_widths& widths,
                                 lds_publication publication = lds_publication::normal,
                                 bool wide_k_tail = false,
                                 staging_global_bases global_bases = {}) {
    const auto steps_per_block = split.depth_u / split.matrix_k;
    const bool early_publish = publication != lds_publication::normal;
    const bool double_buffer = early_publish && (widths == scalar_widths || split.matrix_k == 32);
    const bool queued_block = mode == kernel::global_read_prefetch::two_blocks_ahead;
    const bool prefetch_next = mode != kernel::global_read_prefetch::none;
    const bool prefetch_to_lds = kernel::direct_lds_copy(config.operand_copy)
        && widths != scalar_widths && prefetch_next;
    const bool interleaved = prefetch_to_lds && config.operand_copy == kernel::lds_operand_copy::interleaved_128;
    auto* entry = ir.GetInsertBlock();
    auto* function = entry->getParent();
    auto& context = ir.getContext();
    const auto block = [&](llvm::StringRef name) {
        return llvm::BasicBlock::Create(context,
            widths == scalar_widths ? llvm::Twine(name) : llvm::Twine(name) + ".wide", function);
    };
    auto* loop = block("lds.reduction");
    auto* initial = block("lds.initial");
    auto* prefetch = prefetch_next ? block("lds.prefetch") : nullptr;
    auto* compute = block("lds.compute");
    auto* publish = block("lds.publish");
    llvm::BasicBlock* check_drain = nullptr;
    llvm::BasicBlock* drain = nullptr;
    auto* second = steps_per_block > 1 ? block("lds.second.mfma") : nullptr;
    auto* release = block("lds.release");
    auto* done = block("lds.done");
    const auto fragment_values = accumulator_width(lane.instruction);
    const auto fragment_count = lane.wave_fragments.size();
    auto* accumulator_type = llvm::FixedVectorType::get(ir.getFloatTy(), fragment_values * fragment_count);
    auto* fragment_type = llvm::FixedVectorType::get(ir.getFloatTy(), fragment_values);
    const auto pack_accumulators = [&](llvm::ArrayRef<llvm::PHINode*> parts) {
        llvm::Value* value = llvm::PoisonValue::get(accumulator_type);
        for (unsigned i = 0; i < parts.size(); ++i)
            value = ir.CreateIntrinsic(llvm::Intrinsic::vector_insert, {accumulator_type, fragment_type},
                {value, parts[i], ir.getInt64(i * fragment_values)});
        return value;
    };
    const auto join_prefetch = [&](prefetched_tile tile, llvm::BasicBlock* skipped,
                                   llvm::BasicBlock* ready) {
        auto* fetched = ir.GetInsertBlock();
        ir.CreateBr(ready);

        ir.SetInsertPoint(ready);
        for (auto& tensor : tile) {
            for (auto*& value : tensor) {
                auto* operand = ir.CreatePHI(value->getType(), 2);
                operand->addIncoming(value, fetched);
                operand->addIncoming(llvm::PoisonValue::get(value->getType()), skipped);
                value = operand;
            }
        }
        return tile;
    };
    const auto fetch_if_active = [&](const reduction_step& step, llvm::BasicBlock* issue,
                                     llvm::BasicBlock* ready, const prefetched_tile* older = nullptr,
                                     llvm::Value* destination = nullptr) {
        auto* skipped = ir.GetInsertBlock();
        ir.CreateCondBr(step.active, issue, ready);
        ir.SetInsertPoint(issue);
        auto tile = prefetch_lds(ir, config, size, lane, a, b, workitem, step.k_tile, widths, wide_k_tail, global_bases);
        if (older)
            publish_lds(ir, config, layout, *older, workitem, destination, widths);
        return join_prefetch(std::move(tile), skipped, ready);
    };
    lds_a_immediates a_addresses;
    if (config.tile_local_lds_a_offsets && widths != scalar_widths) {
        const auto rows = config.macro_tile[0];
        const auto fragment_rows = matrix_extent(lane.instruction);
        const auto row_bytes = config.depth_u * ordinary_element_bytes;
        const auto row_pitch = row_bytes + layout.padding_bytes[0];
        constexpr unsigned ds_offset_range_bytes = 1u << 16;
        if (widths != staging_widths{8, 8} || layout.banks != 1
            || lane.instruction != matrix_instruction::mfma_32 || row_pitch % 16 != 0
            || layout.padding_intervals[0] != row_bytes
            || rows % (fragment_rows * lane.wave_fragments.rows) != 0
            || rows * row_pitch > ds_offset_range_bytes)
            throw std::invalid_argument("Tile-local LDS A offsets require aligned, row-padded FP16 MFMA32 staging");
        // The global tile origin and local wave row are added by emit_traversal.
        // Removing the origin leaves the first row per lane without a per-fragment remainder.
        auto* tile_origin = ir.CreateMul(lane.tile_x, ir.getInt32(rows));
        auto* local_row = ir.CreateSub(lane.row, tile_origin);
        auto* row_offset = ir.CreateMul(local_row, ir.getInt32(row_pitch));
        auto* lane_offset = ir.CreateMul(lane.k_lane, ir.getInt32(ordinary_element_bytes));
        a_addresses = {ir.CreateGEP(ir.getInt8Ty(), storage, ir.CreateAdd(row_offset, lane_offset)),
                       fragment_rows * row_pitch};
    }
    const auto first = emit_reduction_step(ir, split, ir.getInt64(0));
    ir.CreateCondBr(first.active, initial, done);

    ir.SetInsertPoint(initial);
    if (!early_publish)
        stage_tile(ir, config, layout, size, lane, a, b, workitem, first.k_tile, storage, widths, wide_k_tail, global_bases);
    prefetched_tile carried;
    if (prefetch_to_lds) {
        emit_workgroup_barrier(ir);
        if (queued_block) {
            const auto next = emit_reduction_step(ir, split, ir.getInt64(steps_per_block));
            auto* issue = block("lds.prefetch.initial");
            auto* ready = block("lds.prefetch.ready");
            ir.CreateCondBr(next.active, issue, ready);
            ir.SetInsertPoint(issue);
            auto* next_bank = lds_bank(ir, layout, storage, ir.getInt64(1));
            stage_tile(ir, config, layout, size, lane, a, b, workitem, next.k_tile, next_bank, widths, false, global_bases);
            ir.CreateBr(ready);
            ir.SetInsertPoint(ready);
        }
    } else if (queued_block) {
        // Prime the register queue with block 1 after placing block 0 in LDS.
        const auto next = emit_reduction_step(ir, split, ir.getInt64(steps_per_block));
        auto* issue = block("lds.prefetch.initial");
        auto* ready = block("lds.prefetch.ready");
        if (early_publish) {
            auto* single = block("lds.initial.single");
            ir.CreateCondBr(next.active, issue, single);
            ir.SetInsertPoint(single);
            stage_tile(ir, config, layout, size, lane, a, b, workitem, first.k_tile, storage, widths, false, global_bases);
            auto* single_staged = ir.GetInsertBlock();
            ir.CreateBr(ready);

            ir.SetInsertPoint(issue);
            auto first_tile = prefetch_lds(ir, config, size, lane, a, b, workitem, first.k_tile, widths, false, global_bases);
            // Keep the VMEM groups ordered and the first LDS writes on this path.
            // The single-thread fences constrain IR motion, not workgroup memory.
            ir.CreateFence(llvm::AtomicOrdering::SequentiallyConsistent, llvm::SyncScope::SingleThread);
            ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_sched_barrier, {}, {ir.getInt32(0)});
            auto next_tile = prefetch_lds(ir, config, size, lane, a, b, workitem, next.k_tile, widths, false, global_bases);
            ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_sched_barrier, {}, {ir.getInt32(0)});
            publish_lds(ir, config, layout, first_tile, workitem, storage, widths);
            ir.CreateFence(llvm::AtomicOrdering::SequentiallyConsistent, llvm::SyncScope::SingleThread);
            carried = join_prefetch(std::move(next_tile), single_staged, ready);
        } else {
            carried = fetch_if_active(next, issue, ready);
        }
    }
    auto* staged = ir.GetInsertBlock();
    ir.CreateBr(loop);

    ir.SetInsertPoint(loop);
    auto* index = ir.CreatePHI(ir.getInt64Ty(), 2, "lds.block.index");
    llvm::PHINode* packed_accumulator = nullptr;
    llvm::SmallVector<llvm::PHINode*, 8> accumulator_fragments;
    if (config.fragment_accumulator_phis) {
        for (unsigned i = 0; i < fragment_count; ++i) {
            auto* phi = ir.CreatePHI(fragment_type, 2, "lds.accumulator.fragment");
            phi->addIncoming(llvm::Constant::getNullValue(fragment_type), staged);
            accumulator_fragments.push_back(phi);
        }
    } else {
        packed_accumulator = ir.CreatePHI(accumulator_type, 2, "lds.accumulator");
        packed_accumulator->addIncoming(llvm::Constant::getNullValue(accumulator_type), staged);
    }
    index->addIncoming(ir.getInt64(0), staged);
    for (auto& tensor : carried) {
        for (auto*& value : tensor) {
            auto* operand = ir.CreatePHI(value->getType(), 2, "lds.carried");
            operand->addIncoming(value, staged);
            value = operand;
        }
    }
    auto* accumulator = config.fragment_accumulator_phis
        ? pack_accumulators(accumulator_fragments) : packed_accumulator;
    if (!prefetch_to_lds)
        emit_workgroup_barrier(ir, double_buffer ? workgroup_memory::lds : workgroup_memory::all);
    auto* bank = lds_bank(ir, layout, storage, index);
    auto* first_step = ir.CreateMul(index, ir.getInt64(steps_per_block));
    auto* next_index = ir.CreateAdd(index, ir.getInt64(1));
    const auto upcoming = emit_reduction_step(ir, split, ir.CreateAdd(first_step, ir.getInt64(steps_per_block)));
    std::optional<wave_fragments> operands;
    if (interleaved) {
        // Read the current bank before issuing the next bank's global copies.
        operands = read_all_fragments(ir, config, layout, lane, bank);
        ir.CreateFence(llvm::AtomicOrdering::SequentiallyConsistent, llvm::SyncScope::SingleThread);
        ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_sched_barrier, {}, {ir.getInt32(0)});
    }
    prefetched_tile queued;
    if (prefetch_to_lds) {
        const auto distance = queued_block ? 2 : 1;
        const auto ahead = emit_reduction_step(ir, split, ir.CreateAdd(first_step, ir.getInt64(distance * steps_per_block)));
        ir.CreateCondBr(ahead.active, prefetch, compute);
        ir.SetInsertPoint(prefetch);
        auto* ready_bank = lds_bank(ir, layout, storage, ir.CreateAdd(index, ir.getInt64(distance)));
        stage_tile(ir, config, layout, size, lane, a, b, workitem, ahead.k_tile, ready_bank, widths, false, global_bases);
        if (interleaved)
            ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_sched_barrier, {}, {ir.getInt32(0)});
        ir.CreateBr(compute);
        ir.SetInsertPoint(compute);
    } else if (prefetch_next) {
        // Queue distance counts complete LDS blocks, independent of the MFMA depth.
        const auto to_fetch = queued_block
            ? emit_reduction_step(ir, split, ir.CreateAdd(first_step, ir.getInt64(2 * steps_per_block)))
            : upcoming;
        if (early_publish) {
            auto* next_bank = lds_bank(ir, layout, storage, next_index);
            check_drain = block("lds.check.drain");
            drain = block("lds.drain");
            // The top barrier releases the previous readers of the other bank.
            // Issue the younger reads before publishing the carried tile to that bank.
            queued = fetch_if_active(to_fetch, prefetch, check_drain, &carried, next_bank);
            ir.CreateCondBr(ir.CreateAnd(upcoming.active, ir.CreateNot(to_fetch.active)),
                            drain, compute);
            ir.SetInsertPoint(drain);
            publish_lds(ir, config, layout, carried, workitem, next_bank, widths);
            ir.CreateBr(compute);
            ir.SetInsertPoint(compute);
        } else {
            queued = fetch_if_active(to_fetch, prefetch, compute);
        }
    } else {
        ir.CreateBr(compute);
        ir.SetInsertPoint(compute);
    }
    std::array<wave_fragments, 2> paired{};
    const auto compute_step = [&](unsigned step, llvm::Value* value) {
        const auto inner = step * split.matrix_k;
        const auto* ready = step == 0 && operands ? &*operands : nullptr;
        if (paired_lds_reads(config)) {
            if (step % 2 == 0)
                paired = split_lds_pairs(ir, read_all_fragments(ir, config, layout, lane, bank, inner),
                                         lane.wave_fragments);
            ready = &paired[step % 2];
        }
        return compute_lds_fragment(ir, config, layout, lane, bank, inner, value, ready, a_addresses);
    };
    auto* after_first = compute_step(0, accumulator);
    llvm::Value* result = after_first;
    if (second) {
        llvm::SmallVector<std::pair<llvm::Value*, llvm::BasicBlock*>, 4> completed;
        auto* step_block = second;
        for (unsigned step = 1; step < steps_per_block; ++step) {
            completed.emplace_back(result, ir.GetInsertBlock());
            auto* next_step = ir.CreateAdd(first_step, ir.getInt64(step));
            ir.CreateCondBr(emit_reduction_step(ir, split, next_step).active, step_block, release);
            ir.SetInsertPoint(step_block);
            result = compute_step(step, result);
            if (step + 1 < steps_per_block)
                step_block = block("lds.next.mfma");
        }
        completed.emplace_back(result, ir.GetInsertBlock());
        ir.CreateBr(release);

        ir.SetInsertPoint(release);
        if (config.fragment_accumulator_phis) {
            llvm::SmallVector<llvm::PHINode*, 8> parts;
            for (unsigned i = 0; i < fragment_count; ++i) {
                auto* phi = ir.CreatePHI(fragment_type, completed.size(), "lds.completed.fragment");
                for (const auto& [value, predecessor] : completed) {
                    llvm::IRBuilderBase::InsertPointGuard incoming(ir);
                    ir.SetInsertPoint(predecessor->getTerminator());
                    phi->addIncoming(accumulator_fragment(ir, value, i, fragment_values), predecessor);
                }
                parts.push_back(phi);
            }
            result = pack_accumulators(parts);
        } else {
            auto* accumulated = ir.CreatePHI(accumulator_type, completed.size());
            for (const auto& [value, predecessor] : completed)
                accumulated->addIncoming(value, predecessor);
            result = accumulated;
        }
    } else {
        ir.CreateBr(release);
        ir.SetInsertPoint(release);
    }
    // The next turn's barrier covers both reads from this bank and writes to the other bank.
    auto* drained = double_buffer ? block("lds.drained") : release;
    if (!double_buffer)
        emit_workgroup_barrier(ir);
    ir.CreateCondBr(upcoming.active, publish, double_buffer ? drained : done);
    if (double_buffer) {
        ir.SetInsertPoint(drained);
        emit_workgroup_barrier(ir, workgroup_memory::lds);
        ir.CreateBr(done);
    }

    ir.SetInsertPoint(publish);
    if (!early_publish && !prefetch_to_lds) {
        auto* next_bank = lds_bank(ir, layout, storage, next_index);
        if (prefetch_next)
            publish_lds(ir, config, layout, queued_block ? carried : queued,
                        workitem, next_bank, widths);
        else
            stage_tile(ir, config, layout, size, lane, a, b, workitem, upcoming.k_tile,
                       next_bank, widths, false, global_bases);
    }
    auto* published = ir.GetInsertBlock();
    if (config.fragment_accumulator_phis) {
        for (unsigned i = 0; i < fragment_count; ++i)
            accumulator_fragments[i]->addIncoming(accumulator_fragment(ir, result, i, fragment_values), published);
    } else {
        packed_accumulator->addIncoming(result, published);
    }
    ir.CreateBr(loop);
    index->addIncoming(next_index, published);
    // The carried operands belong to the next block. Both paths use the same
    // publish guard, so inactive queue entries cannot reach an LDS store.
    for (unsigned side = 0; side < carried.size(); ++side) {
        for (unsigned i = 0; i < carried[side].size(); ++i)
            llvm::cast<llvm::PHINode>(carried[side][i])->addIncoming(queued[side][i], published);
    }

    ir.SetInsertPoint(done);
    auto* final = ir.CreatePHI(accumulator_type, 2);
    final->addIncoming(llvm::Constant::getNullValue(accumulator_type), entry);
    final->addIncoming(result, drained);
#ifdef TL_LLVM_K0_ALTERNATE_LOAD_REGISTERS
    if (publication == lds_publication::alternating)
        alternate_reduction_phases({loop, prefetch, check_drain, drain, compute, second, release, publish},
                                   staged, published, release, final);
#endif
    if (config.alternate_operand_registers && widths != scalar_widths) {
        // Clone the wide loop, including the guarded load blocks, but share its exit.
        llvm::SmallPtrSet<llvm::BasicBlock*, 16> visited{done, loop};
        llvm::SmallVector<llvm::BasicBlock*, 16> phase{loop};
        for (unsigned i = 0; i < phase.size(); ++i)
            for (auto* successor : llvm::successors(phase[i]))
                if (visited.insert(successor).second)
                    phase.push_back(successor);
        alternate_reduction_phases(phase, staged, published, drained, final);
    }
    return final;
}

llvm::Value* wide_staging_eligible(ir_builder& ir, const kernel::configuration& config,
                                   const extents& size, const traversal& lane,
                                   const matrix_view& a, const matrix_view& b,
                                   const staging_widths& widths, bool wide_k_tail) {
    const auto copy_elements = kernel::lds_copy_bytes(config.operand_copy) / ordinary_element_bytes;
    const auto aligned_elements = copy_elements ? copy_elements : wide_staging_elements;
    // Each active staging step starts at a DepthU boundary, including split-K and stagger.
    auto* whole_k = wide_k_tail ? ir.getTrue()
        : ir.CreateICmpEQ(ir.CreateURem(size.k, ir.getInt32(config.depth_u)), ir.getInt32(0));
    auto* whole_m = whole_tile_axis(ir, lane.tile_x, config.macro_tile[0], size.m);
    auto* whole_n = whole_tile_axis(ir, lane.tile_y, config.macro_tile[1], size.n);
    // Only the widened operands require an aligned base and stride.
    auto* aligned_a = widths[0] == 1 ? nullptr : aligned_operand(ir, a, aligned_elements);
    auto* aligned_b = widths[1] == 1 ? nullptr : aligned_operand(ir, b, aligned_elements);
    const auto eligible_operands = [&]() {
        if (aligned_a && aligned_b)
            return ir.CreateAnd(aligned_a, aligned_b);
        return aligned_a ? aligned_a : aligned_b;
    };
    return ir.CreateAnd(ir.CreateAnd(whole_k, ir.CreateAnd(whole_m, whole_n)),
                        eligible_operands(), "staging.wide.eligible");
}

}

llvm::Value* emit_lds_reduction(ir_builder& ir, const kernel::configuration& config,
                               kernel::target processor, const OrdinaryLdsLayout& layout, const extents& size,
                               const traversal& lane, const matrix_view& a, const matrix_view& b,
                               const split_plan& split, llvm::Value* workitem,
                               kernel::global_read_prefetch mode, staging_mode staging,
                               lds_publication publication, kernel::lds_tail_staging tail_staging) {
    const bool guarded_tail = tail_staging == kernel::lds_tail_staging::guarded;
    const bool separate_tail = tail_staging == kernel::lds_tail_staging::separate;
    const auto copy_elements = kernel::lds_copy_bytes(config.operand_copy) / ordinary_element_bytes;
    const bool register_single_operand = kernel::register_128_copy(config.operand_copy) &&
        (staging == staging_mode::wide_a || staging == staging_mode::wide_b);
    if (copy_elements && staging != staging_mode::wide && !register_single_operand)
        throw std::invalid_argument("LDS copies require both-wide staging or single-operand register128");
    if ((guarded_tail || separate_tail) && staging == staging_mode::scalar)
        throw std::invalid_argument("Experimental LDS K tails require wide staging");
    if (config.transpose_lds_b && split.matrix_k != 32)
        throw std::invalid_argument("Transposing LDS B reads require MFMA32");
    const bool scalar_early = publication == lds_publication::early && staging == staging_mode::scalar;
    const bool wide_early = publication == lds_publication::early && split.matrix_k == 32
        && config.operand_copy == kernel::lds_operand_copy::register_128;
    if (scalar_early || wide_early) {
        if (split.matrix_k != 32 || config.depth_u != 32 || layout.banks != 2 ||
            (scalar_early && copy_elements) || (wide_early && tail_staging != kernel::lds_tail_staging::scalar) ||
            mode != kernel::global_read_prefetch::two_blocks_ahead)
            throw std::invalid_argument("Early MFMA32 publication requires two LDS banks, prefetch 2 and scalar tails");
    } else if ((split.matrix_k != 16 || config.depth_u != 32) && publication != lds_publication::normal) {
        throw std::invalid_argument("Alternate publication requires the two-step MFMA16 loop");
    }
    if (split.matrix_k != reduction_width(lane.instruction) || split.matrix_k != config.mfma[2] ||
        split.depth_u != config.depth_u || (config.depth_u != 32 && config.depth_u != 64 && config.depth_u != 128))
        throw std::invalid_argument("LDS reduction requires DepthU 32, 64 or 128 and a matching MFMA instruction");
    const bool wide_stream_k_panel = config.depth_u == 64 && split.matrix_k == 32
        && config.schedule == kernel::tile_schedule::stream_k_dynamic_split
        && config.stream_k_parts == kernel::stream_k_part_count::four
        && config.operand_copy == kernel::lds_operand_copy::register_128
        && staging == staging_mode::wide && layout.banks == 1 && publication == lds_publication::normal
        && tail_staging == kernel::lds_tail_staging::scalar;
    if (config.depth_u > 32 && !wide_stream_k_panel
        && (staging != staging_mode::scalar || copy_elements || guarded_tail || separate_tail))
        throw std::invalid_argument("DepthU above 32 requires ordinary scalar LDS staging");

    auto* function = ir.GetInsertBlock()->getParent();
    auto& context = ir.getContext();
    auto* storage_type = llvm::ArrayType::get(ir.getInt8Ty(), layout.allocated_bytes);
    auto* storage = new llvm::GlobalVariable(*function->getParent(), storage_type, false,
        llvm::GlobalValue::InternalLinkage, llvm::UndefValue::get(storage_type), function->getName() + ".lds",
        nullptr, llvm::GlobalVariable::NotThreadLocal, lds_address_space);
    storage->setAlignment(llvm::Align(ordinary_lds_alignment));

    if (staging == staging_mode::scalar) {
        auto widths = scalar_widths;
        if (kernel::lds_store_64(config.operand_copy)) {
            constexpr auto k = kernel::contiguous_axis::reduction;
            const auto aligned = [](unsigned bytes) { return bytes % wide_staging_bytes == 0; };
            const bool gfx942_paired_depth128 = processor == kernel::target::gfx942 && paired_lds_reads(config)
                && config.depth_u == 128 && config.macro_tile == std::array{64u, 48u}
                && config.wave_fragments == kernel::fragment_grid{1, 3};
            const bool gfx942_grouped_bbs = gfx942_paired_depth128 && config.ab == kernel::ab_format::bf16
                && config.cd == kernel::cd_format::bf16 && config.enable_bf16_bias
                && config.launch == kernel::launch_restriction::grouped_single_split;
            if (config.operands != kernel::operand_layout{k, k}
                || (config.ab != kernel::ab_format::f16 && !gfx942_grouped_bbs)
                || split.matrix_k != 16 || (config.depth_u != 64 && !gfx942_paired_depth128) || layout.banks != 1
                || mode != kernel::global_read_prefetch::two_blocks_ahead || publication != lds_publication::normal
                || layout.b_xor_shift || !aligned(layout.tensor_stride_bytes)
                || !std::ranges::all_of(layout.padding_intervals, aligned)
                || !std::ranges::all_of(layout.padding_bytes, aligned))
                throw std::invalid_argument("64-bit LDS stores require aligned FP16 K/K single-bank DepthU64 staging");
            if (paired_lds_reads(config)) {
                const auto pair_aligned = [](unsigned bytes) { return bytes % (2 * wide_staging_bytes) == 0; };
                if (!pair_aligned(layout.tensor_stride_bytes)
                    || !std::ranges::all_of(layout.padding_intervals, pair_aligned)
                    || !std::ranges::all_of(layout.padding_bytes, pair_aligned))
                    throw std::invalid_argument("Paired LDS reads require 16-byte operand alignment");
            }
            widths = {wide_staging_elements, wide_staging_elements};
        }
        if (!paired_lds_reads(config) || !config.bounded_global_a || !config.bounded_global_b)
            return emit_reduction_loop(ir, config, layout, size, lane, a, b, split, workitem,
                                       storage, mode, widths, publication);

        // Check both complete matrix views before selecting the prefetch queue.
        auto* narrow = llvm::BasicBlock::Create(context, "staging.offset32", function);
        auto* regular = llvm::BasicBlock::Create(context, "staging.address64", function);
        auto* joined = llvm::BasicBlock::Create(context, "staging.join", function);
        auto* fits_a = bounded_operand_offset(ir, size.m, size.k, a.stride, "staging.a.fits.offset32");
        auto* fits_b = bounded_operand_offset(ir, size.n, size.k, b.stride, "staging.b.fits.offset32");
        auto* complete = wide_staging_eligible(ir, config, size, lane, a, b, widths, false);
        ir.CreateCondBr(ir.CreateAnd(complete, ir.CreateAnd(fits_a, fits_b)), narrow, regular);

        ir.SetInsertPoint(narrow);
        const staging_global_bases bases{uniform_operand_base(ir, a), uniform_operand_base(ir, b)};
        auto* bounded = emit_reduction_loop(ir, config, layout, size, lane, a, b, split, workitem,
                                            storage, mode, widths, publication, false, bases);
        auto* narrow_end = ir.GetInsertBlock();
        ir.CreateBr(joined);

        ir.SetInsertPoint(regular);
        auto* unbounded = emit_reduction_loop(ir, config, layout, size, lane, a, b, split, workitem,
                                              storage, mode, widths, publication);
        auto* regular_end = ir.GetInsertBlock();
        ir.CreateBr(joined);

        ir.SetInsertPoint(joined);
        auto* result = ir.CreatePHI(bounded->getType(), 2, "staging.paired.accumulator");
        result->addIncoming(bounded, narrow_end);
        result->addIncoming(unbounded, regular_end);
        return result;
    }

    const auto width_a = config.macro_tile[1] == 64 ? 2 : wide_staging_elements;
    const staging_widths wide_widths{
        staging == staging_mode::wide_b ? 1 : copy_elements ? copy_elements : width_a,
        staging == staging_mode::wide_a ? 1 : copy_elements ? copy_elements : wide_staging_elements,
    };
    static_assert(ordinary_lds_alignment % 16 == 0);
    for (unsigned side = 0; side < wide_widths.size(); ++side) {
        const auto bytes = wide_widths[side] * ordinary_element_bytes;
        const auto alignment = copy_elements ? bytes : wide_staging_bytes;
        const bool register_128 = kernel::register_128_copy(config.operand_copy);
        if (wide_widths[side] > 1 && (layout.padding_intervals[side] % alignment ||
            (!register_128 && (layout.padding_bytes[side] % alignment
                || (side && layout.tensor_stride_bytes % alignment) || layout.bank_bytes % alignment))))
            throw std::invalid_argument("LDS padding or bank boundaries split an operand staging group");
    }

    // Dispatch before issuing any loads so the two paths have separate prefetch queues.
    auto* wide = llvm::BasicBlock::Create(context, "staging.wide", function);
    auto* scalar = llvm::BasicBlock::Create(context, "staging.scalar", function);
    auto* join = llvm::BasicBlock::Create(context, "staging.done", function);
    auto* use_wide = wide_staging_eligible(ir, config, size, lane, a, b, wide_widths,
                                         guarded_tail || separate_tail);
    const auto bound_wide_offsets = [&](llvm::Value* major_extent, llvm::Value* minor_extent,
                                        llvm::Value* stride, llvm::StringRef name) {
        use_wide = ir.CreateAnd(use_wide, bounded_operand_offset(ir, major_extent, minor_extent, stride, ""), name);
    };
    if (config.bounded_global_b) {
        if (!wide_stream_k_panel || config.operands.b != kernel::contiguous_axis::free ||
            config.operands.b_order != kernel::storage_order::strided ||
            config.ab != kernel::ab_format::f16)
            throw std::invalid_argument("Narrow B offsets require aligned FP16 row-major B with a wide Stream-K panel");
        bound_wide_offsets(size.k, size.n, b.stride, "staging.global.b.eligible");
    }
    if (config.bounded_global_a) {
        if (!config.bounded_global_b || config.operands.a != kernel::contiguous_axis::reduction ||
            config.operands.a_order != kernel::storage_order::strided)
            throw std::invalid_argument("Narrow A offsets require aligned FP16 A with a contiguous K axis and narrow B offsets");
        bound_wide_offsets(size.m, size.k, a.stride, "staging.global.a.eligible");
    }
    ir.CreateCondBr(use_wide, wide, scalar);

    ir.SetInsertPoint(wide);
    const staging_global_bases global_bases{
        config.bounded_global_a ? uniform_operand_base(ir, a) : nullptr,
        config.bounded_global_b ? uniform_operand_base(ir, b) : nullptr,
    };
    auto full = split;
    // The main queue carries only full K blocks. The owner of the tail stages it after the queue drains.
    if (separate_tail)
        full.tail_elements = ir.getInt32(0);
    auto* wide_accumulator = emit_reduction_loop(
        ir, config, layout, size, lane, a, b, full, workitem, storage, mode, wide_widths,
        publication, guarded_tail, global_bases);
    if (separate_tail) {
        auto* full_end = ir.GetInsertBlock();
        auto* tail = llvm::BasicBlock::Create(context, "staging.wide.tail", function);
        auto* reduced = llvm::BasicBlock::Create(context, "staging.wide.reduced", function);
        const auto has_tail = ir.CreateICmpNE(split.tail_elements, ir.getInt32(0));
        ir.CreateCondBr(has_tail, tail, reduced);

        ir.SetInsertPoint(tail);
        auto* k = ir.CreateZExt(split.tail_start, ir.getInt64Ty());
        stage_tile(ir, config, layout, size, lane, a, b, workitem, k, storage, scalar_widths);
        emit_workgroup_barrier(ir);
        auto* accumulated = compute_lds_fragment(ir, config, layout, lane, storage, 0, wide_accumulator);
        auto* tail_end = ir.GetInsertBlock();
        llvm::BasicBlock* second = nullptr;
        llvm::Value* second_result = nullptr;
        if (split.matrix_k != split.depth_u) {
            second = llvm::BasicBlock::Create(context, "staging.wide.tail.second", function);
            auto* needs_second = ir.CreateICmpUGT(split.tail_elements, ir.getInt32(split.matrix_k));
            ir.CreateCondBr(needs_second, second, reduced);
            ir.SetInsertPoint(second);
            second_result = compute_lds_fragment(ir, config, layout, lane, storage, split.matrix_k, accumulated);
        }
        ir.CreateBr(reduced);

        ir.SetInsertPoint(reduced);
        auto* result = ir.CreatePHI(accumulated->getType(), second ? 3 : 2, "staging.wide.accumulated");
        result->addIncoming(wide_accumulator, full_end);
        result->addIncoming(accumulated, tail_end);
        if (second)
            result->addIncoming(second_result, second);
        wide_accumulator = result;
    }
    auto* wide_end = ir.GetInsertBlock();
    ir.CreateBr(join);

    ir.SetInsertPoint(scalar);
    auto* scalar_accumulator = emit_reduction_loop(
        ir, config, layout, size, lane, a, b, split, workitem, storage, mode, scalar_widths,
        wide_early ? publication : lds_publication::normal);
    auto* scalar_end = ir.GetInsertBlock();
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* result = ir.CreatePHI(wide_accumulator->getType(), 2);
    result->addIncoming(wide_accumulator, wide_end);
    result->addIncoming(scalar_accumulator, scalar_end);
    return result;
}

}
