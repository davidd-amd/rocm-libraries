// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"

#include <stdexcept>

namespace tensilelite::codegen::llvm_ordinary {

llvm::Value* ordinary_launch_valid(ir_builder& ir, const arguments& args)
{
    auto* zero = ir.getInt32(0);
    auto* route = ir.CreateLShr(args.header, ir.getInt32(30));
    auto* split_count = ir.CreateAnd(args.packed_gsu, ir.getInt32(4095));
    auto* ordinary = ir.CreateICmpEQ(route, zero);
    auto* single = ir.CreateICmpEQ(split_count, ir.getInt32(1));
    auto* has_rows = ir.CreateICmpNE(args.size.m, zero);
    auto* has_columns = ir.CreateICmpNE(args.size.n, zero);
    return ir.CreateAnd(ir.CreateAnd(ordinary, single), ir.CreateAnd(has_rows, has_columns));
}

llvm::Value* emit_effective_k(ir_builder& ir, llvm::Value* k, llvm::Value* alpha)
{
    auto* alpha_zero = ir.CreateFCmpOEQ(alpha, llvm::ConstantFP::get(ir.getFloatTy(), 0.0));
    return ir.CreateSelect(alpha_zero, ir.getInt32(0), k, "effective.k");
}

traversal emit_traversal(ir_builder& ir, const kernel::configuration& config,
                         llvm::Value* flat_workgroup, llvm::Value* workitem,
                         llvm::Value* m, llvm::Value* n)
{
    const auto [tile_m, tile_n] = config.macro_tile;
    constexpr unsigned wave_size = 64;
    constexpr unsigned matrix_tile = 16;
    constexpr unsigned elements_per_lane = 4;
    if (config.mfma != std::array{matrix_tile, matrix_tile, matrix_tile} ||
        tile_m == 0 || tile_n == 0 || tile_m % matrix_tile || tile_n % matrix_tile ||
        config.max_workgroup_size != wave_size * (tile_m / matrix_tile) * (tile_n / matrix_tile))
        throw std::invalid_argument("ordinary LLVM traversal requires 16x16x16 MFMA wave tiles");

    const auto groups = [&](llvm::Value* extent, unsigned tile) {
        auto* width = ir.getInt32(tile);
        auto* complete = ir.CreateUDiv(extent, width);
        auto* partial = ir.CreateICmpNE(ir.CreateURem(extent, width), ir.getInt32(0));
        return ir.CreateAdd(complete, ir.CreateZExt(partial, ir.getInt32Ty()));
    };
    auto* groups_m = groups(m, tile_m);
    auto* groups_n = groups(n, tile_n);
    auto* tile_x = ir.CreateURem(flat_workgroup, groups_m, "tile.x");
    auto* flat_y = ir.CreateUDiv(flat_workgroup, groups_m);
    auto* tile_y = ir.CreateURem(flat_y, groups_n, "tile.y");
    auto* batch = ir.CreateUDiv(flat_y, groups_n, "batch");

    auto* lane = ir.CreateURem(workitem, ir.getInt32(wave_size));
    auto* wave = ir.CreateUDiv(workitem, ir.getInt32(wave_size));
    auto* waves_m = ir.getInt32(tile_m / matrix_tile);
    auto* wave_m = ir.CreateURem(wave, waves_m);
    auto* wave_n = ir.CreateUDiv(wave, waves_m);
    auto* lane_coordinate = ir.CreateURem(lane, ir.getInt32(matrix_tile));
    auto* lane_group = ir.CreateUDiv(lane, ir.getInt32(matrix_tile));
    auto* lane_group_base = ir.CreateMul(lane_group, ir.getInt32(elements_per_lane), "lane.k");
    const auto wave_base = [&](llvm::Value* tile, unsigned tile_size, llvm::Value* wave_index) {
        return ir.CreateAdd(ir.CreateMul(tile, ir.getInt32(tile_size)),
                            ir.CreateMul(wave_index, ir.getInt32(matrix_tile)));
    };
    auto* row_base = wave_base(tile_x, tile_m, wave_m);
    auto* column_base = wave_base(tile_y, tile_n, wave_n);
    return {batch,
            ir.CreateAdd(row_base, lane_coordinate, "row"),
            ir.CreateAdd(column_base, lane_coordinate, "operand.column"),
            ir.CreateAdd(column_base, lane_group_base, "output.column"),
            lane_group_base};
}

matrix_view emit_batch_base(ir_builder& ir, const matrix& argument, llvm::Type* element,
                            llvm::Value* batch)
{
    auto* offset = ir.CreateMul(ir.CreateZExt(batch, ir.getInt64Ty()),
                                ir.CreateZExt(argument.batch_stride, ir.getInt64Ty()));
    return {ir.CreateGEP(element, argument.base, offset, "batch.base"), argument.stride};
}

}
