// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"
#include "gsu-encoding.hpp"

#include <stdexcept>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

struct division {
    llvm::Value *quotient, *remainder;
};

division divide(ir_builder& ir, llvm::Value* numerator, llvm::Value* divisor)
{
    auto* quotient = ir.CreateUDiv(numerator, divisor);
    return {quotient, ir.CreateSub(numerator, ir.CreateMul(quotient, divisor))};
}

llvm::Value* enabled(ir_builder& ir, llvm::Value* packed, unsigned mask)
{
    return ir.CreateICmpNE(ir.CreateAnd(packed, ir.getInt32(mask)), ir.getInt32(0));
}

struct tile_coordinates {
    llvm::Value *x, *y;
};

tile_coordinates map_tile(ir_builder& ir, tile_coordinates tile, llvm::Value* groups_x,
                          llvm::Value* groups_y, llvm::Value* packed_wgm)
{
    if (!packed_wgm)
        return tile;

    auto* mapping = ir.CreateSExt(ir.CreateTrunc(packed_wgm, ir.getInt16Ty()), ir.getInt32Ty());
    auto* negative = ir.CreateICmpSLT(mapping, ir.getInt32(0));
    auto* width = ir.CreateSelect(negative, ir.CreateNeg(mapping), mapping);
    width = ir.CreateSelect(ir.CreateICmpEQ(width, ir.getInt32(0)), ir.getInt32(1), width);

    // Negative WGM blocks the M axis. Positive WGM uses the same operation on N.
    auto* blocked = ir.CreateSelect(negative, tile.x, tile.y);
    auto* other = ir.CreateSelect(negative, tile.y, tile.x);
    auto* blocked_extent = ir.CreateSelect(negative, groups_x, groups_y);
    auto* other_extent = ir.CreateSelect(negative, groups_y, groups_x);
    const auto [block, in_block] = divide(ir, blocked, width);
    const auto [full_blocks, partial_width] = divide(ir, blocked_extent, width);
    auto* is_partial = ir.CreateAnd(ir.CreateICmpEQ(block, full_blocks),
                                    ir.CreateICmpNE(partial_width, ir.getInt32(0)));
    auto* actual_width = ir.CreateSelect(is_partial, partial_width, width);
    auto* serial = ir.CreateAdd(ir.CreateMul(in_block, other_extent), other);
    const auto [mapped_other, mapped_in_block] = divide(ir, serial, actual_width);
    auto* mapped_blocked = ir.CreateAdd(ir.CreateMul(block, width), mapped_in_block);
    return {ir.CreateSelect(negative, mapped_blocked, mapped_other, "tile.x"),
            ir.CreateSelect(negative, mapped_other, mapped_blocked, "tile.y")};
}

llvm::Value* stagger_rotation(ir_builder& ir, const traversal& lane, llvm::Value* full_blocks,
                              llvm::Value* packed)
{
    if (!packed)
        return ir.getInt32(0);

    auto* shift = ir.CreateAnd(ir.CreateLShr(packed, 8), ir.getInt32(31));
    auto* selector = ir.CreateAnd(ir.CreateLShr(packed, 13), ir.getInt32(7));
    auto* requested = ir.CreateAnd(packed, ir.getInt32(255));
    auto* before = ir.GetInsertBlock();
    auto* fit = llvm::BasicBlock::Create(ir.getContext(), "stagger.fit", before->getParent());
    auto* ready = llvm::BasicBlock::Create(ir.getContext(), "stagger.ready", before->getParent());
    ir.CreateBr(fit);

    ir.SetInsertPoint(fit);
    auto* fitted = ir.CreatePHI(ir.getInt32Ty(), 2, "stagger.factor");
    fitted->addIncoming(requested, before);
    fitted->addIncoming(ir.CreateLShr(fitted, 1), fit);
    auto* fits = ir.CreateICmpULE(ir.CreateShl(fitted, shift), full_blocks);
    ir.CreateCondBr(fits, ready, fit);

    ir.SetInsertPoint(ready);
    auto* tile_serial = ir.CreateAdd(ir.CreateMul(lane.groups_x, lane.tile_y), lane.tile_x);
    auto* selected = ir.CreateSelect(ir.CreateICmpEQ(selector, ir.getInt32(3)),
                                     ir.CreateAdd(fitted, tile_serial), fitted);
    auto* use_mask = ir.CreateOr(ir.CreateICmpEQ(selector, ir.getInt32(2)),
                               ir.CreateICmpEQ(selector, ir.getInt32(4)));
    selected = ir.CreateSelect(use_mask, ir.getInt32(-1), selected);
    selected = ir.CreateSelect(ir.CreateICmpEQ(selector, ir.getInt32(1)), lane.tile_y, selected);
    selected = ir.CreateSelect(ir.CreateICmpEQ(selector, ir.getInt32(0)), lane.tile_x, selected);
    auto* mask = ir.CreateSelect(ir.CreateICmpEQ(fitted, ir.getInt32(0)), ir.getInt32(0),
                                 ir.CreateSub(fitted, ir.getInt32(1)));
    return ir.CreateShl(ir.CreateAnd(selected, mask), shift, "stagger.rotation");
}

}

llvm::Value* launch_valid(ir_builder& ir, const arguments& args)
{
    auto* zero = ir.getInt32(0);
    auto* has_rows = ir.CreateICmpNE(args.size.m, zero);
    auto* has_columns = ir.CreateICmpNE(args.size.n, zero);
    return ir.CreateAnd(enabled(ir, args.packed_gsu, k0_gsu_encoding.count_mask),
                        ir.CreateAnd(has_rows, has_columns));
}

llvm::Value* emit_effective_k(ir_builder& ir, llvm::Value* k, llvm::Value* alpha)
{
    auto* alpha_zero = ir.CreateFCmpOEQ(alpha, llvm::ConstantFP::get(ir.getFloatTy(), 0.0));
    return ir.CreateSelect(alpha_zero, ir.getInt32(0), k, "effective.k");
}

llvm::Value* emit_xcc_workgroup(ir_builder& ir, llvm::Value* flat_workgroup,
                                llvm::Value* packed_wgm, llvm::Value* num_workgroups)
{
    if (!packed_wgm || !num_workgroups)
        return flat_workgroup;

    auto* xcc = ir.CreateLShr(packed_wgm, 16);
    auto* first_bit = ir.CreateIntrinsic(llvm::Intrinsic::cttz, {ir.getInt32Ty()},
                                         {xcc, ir.getFalse()});
    auto* log = ir.CreateAnd(first_bit, ir.getInt32(31));
    auto* per_xcc = ir.CreateLShr(num_workgroups, log);
    auto* limit = ir.CreateShl(per_xcc, log);
    auto* redistributes = ir.CreateAnd(ir.CreateICmpNE(log, ir.getInt32(0)),
                                       ir.CreateICmpULT(flat_workgroup, limit));

    auto* before = ir.GetInsertBlock();
    auto* function = before->getParent();
    auto* striped = llvm::BasicBlock::Create(ir.getContext(), "xcc.striped", function);
    auto* whole = llvm::BasicBlock::Create(ir.getContext(), "xcc.whole", function);
    auto* chunks = llvm::BasicBlock::Create(ir.getContext(), "xcc.chunks", function);
    auto* done = llvm::BasicBlock::Create(ir.getContext(), "xcc.done", function);
    ir.CreateCondBr(redistributes, striped, done);

    ir.SetInsertPoint(striped);
    auto* mask = ir.CreateSub(ir.CreateShl(ir.getInt32(1), log), ir.getInt32(1));
    auto* stripe = ir.CreateAnd(flat_workgroup, mask);
    auto* chunk_size = ir.CreateLShr(packed_wgm, 22);
    ir.CreateCondBr(ir.CreateICmpEQ(chunk_size, ir.getInt32(0)), whole, chunks);

    ir.SetInsertPoint(whole);
    auto* mapped = ir.CreateAdd(ir.CreateLShr(flat_workgroup, log), ir.CreateMul(stripe, per_xcc));
    ir.CreateBr(done);

    ir.SetInsertPoint(chunks);
    const auto [batch, in_chunk] = divide(ir, flat_workgroup, chunk_size);
    auto* chunk_start = ir.CreateMul(batch, chunk_size);
    auto* partial_start = ir.CreateMul(ir.CreateUDiv(num_workgroups, chunk_size), chunk_size);
    auto* partial_size = ir.CreateSub(num_workgroups, partial_start);
    auto* last_chunk = ir.CreateICmpUGT(flat_workgroup, partial_start);
    auto* stripe_width = ir.CreateLShr(ir.CreateSelect(last_chunk, partial_size, chunk_size), log);
    auto* mapped_in_chunk = ir.CreateAdd(ir.CreateLShr(in_chunk, log), ir.CreateMul(stripe, stripe_width));
    auto* mapped_chunk = ir.CreateAdd(chunk_start, mapped_in_chunk);
    ir.CreateBr(done);

    ir.SetInsertPoint(done);
    auto* result = ir.CreatePHI(ir.getInt32Ty(), 3, "mapped.workgroup");
    result->addIncoming(flat_workgroup, before);
    result->addIncoming(mapped, whole);
    result->addIncoming(mapped_chunk, chunks);
    return result;
}

traversal emit_traversal(ir_builder& ir, const kernel::configuration& config,
                         llvm::Value* flat_workgroup, llvm::Value* workitem,
                         llvm::Value* m, llvm::Value* n,
                         llvm::Value* packed_gsu, llvm::Value* packed_wgm, llvm::Function* tile_count,
                         matrix_instruction instruction)
{
    const auto [tile_m, tile_n] = config.macro_tile;
    const unsigned matrix_m = config.mfma[0];
    const unsigned matrix_n = config.mfma[1];
    constexpr unsigned elements_per_lane = 4;
    const bool wave32 = uses_wave32(instruction);
    const unsigned wave_size = wave32 ? 32 : 64;
    const auto [fragment_rows, fragment_columns] = config.wave_fragments;
    const bool wmma_256x128 = instruction == matrix_instruction::wmma_32 && tile_m == 256 && tile_n == 128;
    const bool grouped_256x128 = wmma_256x128 && config.launch == kernel::launch_restriction::grouped_single_split;
    const bool ordinary_host_alpha = config.epilogue == kernel::epilogue_fields::scale_bias_activation
        && !config.operands.preshuffled() && !config.operands.mixed_fp8()
        && (config.operands.a == kernel::contiguous_axis::free ||
            config.operands.b == kernel::contiguous_axis::free);
    constexpr auto contiguous_k = kernel::contiguous_axis::reduction;
    const bool ordinary_device_alpha = config.epilogue == kernel::epilogue_fields::device_alpha
        && config.operands == kernel::operand_layout{contiguous_k, contiguous_k};
    const bool ordinary_256x128 = wmma_256x128 && config.launch == kernel::launch_restriction::unrestricted
        && config.schedule == kernel::tile_schedule::ordinary && config.depth_u == 64
        && config.ab == kernel::ab_format::f16 && config.cd == kernel::cd_format::f32
        && (ordinary_host_alpha || ordinary_device_alpha);
    const unsigned axis_limit = instruction == matrix_instruction::mfma_32
        ? kernel::fragment_grid::mfma32_axis_limit : 4;
    const bool fragments_fit = (grouped_256x128 || ordinary_256x128) ? config.wave_fragments == kernel::fragment_grid{8, 4}
                                             : config.wave_fragments.fits(axis_limit);
    if (config.mfma != std::array{matrix_extent(instruction), matrix_extent(instruction), reduction_width(instruction)} ||
        !fragments_fit ||
        (wave32 && instruction != matrix_instruction::wmma_32 && config.wave_fragments.size() != 1) ||
        tile_m == 0 || tile_n == 0 || tile_m % (matrix_m * fragment_rows) ||
        tile_n % (matrix_n * fragment_columns) || config.max_workgroup_size % wave_size ||
        (tile_m / (matrix_m * fragment_rows)) * (tile_n / (matrix_n * fragment_columns)) !=
            config.max_workgroup_size / wave_size)
        throw std::invalid_argument("ordinary LLVM traversal requires wave tiles matching the matrix instruction");

    const auto groups = [&](llvm::Value* extent, unsigned tile, llvm::StringRef name) -> llvm::Value* {
        auto* width = ir.getInt32(tile);
        if (tile_count)
            return ir.CreateCall(tile_count, {extent, width}, name);
        const auto [complete, remainder] = divide(ir, extent, width);
        auto* partial = ir.CreateICmpNE(remainder, ir.getInt32(0));
        return ir.CreateAdd(complete, ir.CreateZExt(partial, ir.getInt32Ty()));
    };
    auto* groups_m = groups(m, tile_m, "grid.tiles.m");
    auto* groups_n = groups(n, tile_n, "grid.tiles.n");
    const auto [flat_y, raw_x] = divide(ir, flat_workgroup, groups_m);
    auto* count = packed_gsu ? ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask))
                             : ir.getInt32(1);
    auto* round_robin = packed_gsu ? enabled(ir, packed_gsu, k0_gsu_encoding.round_robin_workgroups)
                                   : ir.getFalse();
    // Factor the Y grid in two stages to avoid overflowing the tiles-N times split count product.
    const auto [stripe, minor] = divide(ir, flat_y, ir.CreateSelect(round_robin, groups_n, count));
    const auto [batch, major] = divide(ir, stripe, ir.CreateSelect(round_robin, count, groups_n));
    auto* raw_y = ir.CreateSelect(round_robin, minor, major);
    auto* split_index = ir.CreateSelect(round_robin, major, minor, "split.index");
    const auto [tile_x, tile_y] = map_tile(ir, {raw_x, raw_y}, groups_m, groups_n, packed_wgm);

    auto* lane = ir.CreateURem(workitem, ir.getInt32(wave_size));
    auto* wave = ir.CreateUDiv(workitem, ir.getInt32(wave_size));
    auto* waves_m = ir.getInt32(tile_m / (matrix_m * fragment_rows));
    auto* wave_m = ir.CreateURem(wave, waves_m);
    auto* wave_n = ir.CreateUDiv(wave, waves_m);
    if (fragment_rows > 1)
        wave_m = ir.CreateMul(wave_m, ir.getInt32(fragment_rows));
    if (fragment_columns > 1)
        wave_n = ir.CreateMul(wave_n, ir.getInt32(fragment_columns));
    auto* lane_coordinate = ir.CreateURem(lane, ir.getInt32(matrix_m));
    auto* lane_group = ir.CreateUDiv(lane, ir.getInt32(matrix_m));
    auto* lane_group_base = ir.CreateMul(lane_group, ir.getInt32(elements_per_lane), "lane.k");
    auto* output_column_offset = wave32 ? lane_group : lane_group_base;
    auto* operand_k_offset = wave32 ? ir.getInt32(0) : lane_group_base;
    if (instruction == matrix_instruction::mfma_32)
        operand_k_offset = ir.CreateMul(lane_group, ir.getInt32(8));
    if (instruction == matrix_instruction::wmma_16_gfx12 || instruction == matrix_instruction::wmma_32) {
        // Each half-wave starts eight K elements apart and owns eight consecutive output columns.
        auto* half_wave_base = ir.CreateMul(lane_group, ir.getInt32(8));
        output_column_offset = half_wave_base;
        operand_k_offset = half_wave_base;
    }
    const auto wave_base = [&](llvm::Value* tile, unsigned tile_size, llvm::Value* wave_index,
                               unsigned matrix_dimension) {
        return ir.CreateAdd(ir.CreateMul(tile, ir.getInt32(tile_size)),
                            ir.CreateMul(wave_index, ir.getInt32(matrix_dimension)));
    };
    auto* row_base = wave_base(tile_x, tile_m, wave_m, matrix_m);
    auto* column_base = wave_base(tile_y, tile_n, wave_n, matrix_n);
    auto output_axis = instruction == matrix_instruction::wmma_16
        ? output_element_axis::interleaved_n : output_element_axis::contiguous_n;
#ifdef TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT
    const bool host_alpha_layout = (config.operands.a == kernel::contiguous_axis::free ||
                                    config.operands.b == kernel::contiguous_axis::free) &&
        config.epilogue == kernel::epilogue_fields::scale_bias_activation;
    constexpr auto reduction = kernel::contiguous_axis::reduction;
    const bool device_alpha_layout = config.operands == kernel::operand_layout{reduction, reduction} &&
        config.epilogue == kernel::epilogue_fields::device_alpha;
    if (grouped_256x128 && config.depth_u == 128 && config.ab == kernel::ab_format::f16 &&
        config.cd == kernel::cd_format::f32 && (host_alpha_layout || device_alpha_layout))
        output_axis = output_element_axis::contiguous_m;
#endif
    return {batch,
            ir.CreateAdd(row_base, lane_coordinate, "row"),
            ir.CreateAdd(column_base, lane_coordinate, "operand.column"),
            ir.CreateAdd(column_base, output_column_offset, "output.column"),
            operand_k_offset,
            split_index, count, tile_x, tile_y, groups_m, output_axis,
            instruction, config.wave_fragments};
}

traversal output_fragment(ir_builder& ir, traversal lane, unsigned fragment) {
    const auto row = fragment / lane.wave_fragments.columns;
    const auto column = fragment % lane.wave_fragments.columns;
    if (row)
        lane.row = ir.CreateAdd(lane.row, ir.getInt32(row * matrix_extent(lane.instruction)));
    if (column) {
        auto* offset = ir.getInt32(column * matrix_extent(lane.instruction));
        lane.operand_column = ir.CreateAdd(lane.operand_column, offset);
        lane.output_column = ir.CreateAdd(lane.output_column, offset);
    }
    return lane;
}

llvm::Value* output_element_offset(ir_builder& ir, const traversal& lane, llvm::Value* element) {
    if (lane.instruction == matrix_instruction::mfma_32x32x8) {
        // Each half-wave owns four columns in every consecutive group of eight.
        const auto element_type = llvm::cast<llvm::IntegerType>(element->getType());
        auto* block = ir.CreateAnd(element, llvm::ConstantInt::get(element_type, ~3ull));
        return ir.CreateAdd(element, block);
    }
    if (lane.output_axis == output_element_axis::interleaved_n)
        return ir.CreateMul(element, llvm::ConstantInt::get(element->getType(), 2));
    return element;
}

llvm::Value* accumulator_fragment(ir_builder& ir, llvm::Value* accumulator, unsigned fragment,
                                  unsigned width) {
    const auto count = llvm::cast<llvm::FixedVectorType>(accumulator->getType())->getNumElements();
    if (width == count)
        return accumulator;
    std::array<int, 16> indices;
    for (unsigned i = 0; i < width; ++i)
        indices[i] = static_cast<int>(fragment * width + i);
    return ir.CreateShuffleVector(accumulator, llvm::ArrayRef(indices.data(), width));
}

split_plan emit_contiguous_k_range(ir_builder& ir, const kernel::configuration& config,
                                   llvm::Value* effective_k, llvm::Value* begin_block,
                                   llvm::Value* end_block)
{
    auto* depth = ir.getInt32(config.depth_u);
    auto* type = ir.getInt32Ty();
    const auto [full, remainder] = divide(ir, effective_k, depth);
    auto* first = ir.CreateIntrinsic(llvm::Intrinsic::umin, {type}, {begin_block, full});
    auto* end = ir.CreateIntrinsic(llvm::Intrinsic::umin, {type}, {end_block, full});
    auto* includes_tail = ir.CreateAnd(ir.CreateICmpULE(begin_block, full), ir.CreateICmpULT(full, end_block));
    auto* tail = ir.CreateSelect(includes_tail, remainder, ir.getInt32(0));
    return {first, ir.getInt32(1), ir.CreateSub(end, first), ir.CreateMul(full, depth), tail,
            ir.getInt32(0), config.depth_u, config.mfma[2]};
}

split_plan emit_split_plan(ir_builder& ir, const kernel::configuration& config,
                           const traversal& lane, llvm::Value* effective_k, llvm::Value* packed_gsu,
                           llvm::Value* packed_stagger)
{
    const unsigned matrix_k = config.mfma[2];
    if (matrix_k != reduction_width(lane.instruction) || !config.depth_u || config.depth_u % matrix_k)
        throw std::invalid_argument("DepthU must contain complete matrix instruction steps");

    auto* zero = ir.getInt32(0);
    auto* one = ir.getInt32(1);
    auto* depth = ir.getInt32(config.depth_u);
    const auto [blocks, remainder_k] = divide(ir, effective_k, depth);
    const auto [quotient, remainder] = divide(ir, blocks, lane.split_count);
    auto* lower_split = ir.CreateICmpULT(lane.split_index, remainder);
    auto* local_blocks = ir.CreateAdd(quotient, ir.CreateZExt(lower_split, ir.getInt32Ty()),
                                      "split.blocks");
    auto* coalesced = enabled(ir, packed_gsu, k0_gsu_encoding.coalesced_k);
    auto* extras = ir.CreateSelect(lower_split, lane.split_index, remainder);
    auto* coalesced_block = ir.CreateAdd(ir.CreateMul(quotient, lane.split_index), extras);
    auto* first_block = ir.CreateSelect(coalesced, coalesced_block, lane.split_index, "split.first");
    auto* stride = ir.CreateSelect(coalesced, one, lane.split_count, "split.stride");

    // A coalesced split with full blocks reaches the tail on its last slice.
    auto* coalesced_tail = ir.CreateSelect(ir.CreateICmpEQ(quotient, zero), remainder,
                                          ir.CreateSub(lane.split_count, one));
    auto* tail_owner = ir.CreateSelect(coalesced, coalesced_tail, remainder);
    auto* owns_tail = ir.CreateICmpEQ(lane.split_index, tail_owner);
    auto* tail_elements = ir.CreateSelect(owns_tail, remainder_k, zero, "split.tail");
    auto* tail_start = ir.CreateMul(blocks, depth);
    return {first_block, stride, local_blocks, tail_start, tail_elements,
            stagger_rotation(ir, lane, local_blocks, packed_stagger), config.depth_u, matrix_k};
}

}
