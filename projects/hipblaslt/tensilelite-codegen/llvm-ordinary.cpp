// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary.hpp"
#include "llvm-amdgpu.hpp"
#include "llvm-k0-routing.hpp"
#include "gsu-encoding.hpp"
#include "app/k0-symbol.hpp"
#include "app/k0-launch-fields.hpp"
#include "app/k1-configuration.hpp"
#include "app/k1-grouped.hpp"
#include "app/k1-symbol.hpp"
#include "stream-k-launch.hpp"
#ifdef TL_ENABLE_LLVM_LDS_PILOT
#include "llvm-lds-reduction.hpp"
#endif

#include <llvm/IR/IntrinsicsAMDGPU.h>
#include <llvm/IR/Verifier.h>
#ifndef TL_ENABLE_LLVM_LTO
#include <llvm/Passes/PassBuilder.h>
#endif

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr launch_routes k1_routes{k1::external_layout, false};

llvm::BasicBlock* region(ir_builder& ir, llvm::StringRef name) {
    return llvm::BasicBlock::Create(ir.getContext(), name, ir.GetInsertBlock()->getParent());
}

matrix_view batch_base(ir_builder& ir, const matrix& argument, llvm::Type* element,
                       llvm::Value* batch, llvm::Value* pointer_array = nullptr,
                       llvm::Value* base_offset = nullptr, llvm::Value* used = nullptr) {
    auto* index = ir.CreateZExt(batch, ir.getInt64Ty());
    auto* stride = ir.CreateZExt(argument.batch_stride, ir.getInt64Ty());
    auto* strided = ir.CreateGEP(element, argument.base, ir.CreateMul(index, stride), "batch.strided");
    if (!pointer_array)
        return {strided, argument.stride};

    auto* before = ir.GetInsertBlock();
    auto* load = region(ir, "batch.pointer.load");
    auto* join = region(ir, "batch.pointer.join");
    ir.CreateCondBr(used ? ir.CreateAnd(pointer_array, used) : pointer_array, load, join);

    ir.SetInsertPoint(load);
    auto* type = argument.base->getType();
    auto* slot = ir.CreateGEP(type, argument.base, index);
    auto* pointer = ir.CreateAlignedLoad(type, slot, llvm::Align(8));
    auto* adjusted = ir.CreateGEP(ir.getInt8Ty(), pointer, base_offset);
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* base = ir.CreatePHI(type, 2, "batch.base");
    base->addIncoming(strided, before);
    base->addIncoming(adjusted, load);
    return {base, argument.stride};
}

struct stream_k_loop {
    llvm::PHINode* tile = nullptr;
    llvm::Value* grid = nullptr;
    llvm::Value* count = nullptr;
    llvm::BasicBlock* header = nullptr;
};

constexpr unsigned stream_k_pair_splits = static_cast<unsigned>(kernel::stream_k_part_count::two);
constexpr unsigned stream_k_static_blocks = 4;

constexpr bool static_stream_k_needs_peers(const kernel::configuration& config) {
    const auto& extent = config.static_stream_k;
    const bool whole_tile_route = extent.strided_batches > 1 || extent.tile_columns > 1;
    return !whole_tile_route || extent.tiles % extent.workgroups != 0;
}
constexpr unsigned stream_k_pair_gsu = stream_k_pair_splits | k0_gsu_encoding.coalesced_k;

struct stream_k_peer {
    llvm::Value* workspace;
    llvm::Value* ready;
    unsigned parts = stream_k_pair_splits;
};

struct static_stream_k_loop {
    llvm::BasicBlock* header = nullptr;
    llvm::PHINode* cursor = nullptr;
    llvm::Value *assigned_end = nullptr, *next_cursor = nullptr;
    llvm::Value *begin_block = nullptr, *end_block = nullptr;
};

struct stream_k_queue {
    llvm::BasicBlock* next = nullptr;
    llvm::GlobalVariable* mailbox = nullptr;
    stream_k_peer peer{};
    llvm::Value* begin_block = nullptr;
    llvm::Value* end_block = nullptr;
    llvm::Value* split_tile = nullptr;
    unsigned parts = stream_k_pair_splits;
};

llvm::Value* emit_stream_k_ticket(ir_builder& ir, llvm::Value* counter, llvm::Value* limit,
                                 llvm::Value* workitem, llvm::GlobalVariable* mailbox,
                                 llvm::BasicBlock* pop, llvm::BasicBlock* broadcast,
                                 llvm::AtomicOrdering ordering, workgroup_memory memory) {
    ir.CreateCondBr(ir.CreateICmpEQ(workitem, ir.getInt32(0)), pop, broadcast);
    ir.SetInsertPoint(pop);
    const auto agent = ir.getContext().getOrInsertSyncScopeID("agent");
    auto* ticket = ir.CreateAtomicRMW(llvm::AtomicRMWInst::UIncWrap, counter, limit, llvm::Align(4), ordering, agent);
    ir.CreateAlignedStore(ticket, mailbox, llvm::Align(4));
    ir.CreateBr(broadcast);
    ir.SetInsertPoint(broadcast);
    emit_workgroup_barrier(ir, memory);
    auto* i32 = ir.getInt32Ty();
    auto* read = ir.CreateAlignedLoad(i32, mailbox, llvm::Align(4));
    auto* index = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_readfirstlane, {i32}, {read});
    emit_workgroup_barrier(ir, memory);
    return index;
}

llvm::Value* split_tile_index(ir_builder& ir, llvm::Value* tile, llvm::Value* tile_rows,
                              llvm::Value* splits, llvm::Value* part) {
    auto* tile_x = ir.CreateURem(tile, tile_rows);
    auto* tile_y = ir.CreateUDiv(tile, tile_rows);
    // Ordinary traversal places the K splits inside each tile column.
    auto* split_y = ir.CreateAdd(ir.CreateMul(tile_y, splits), part);
    return ir.CreateAdd(ir.CreateMul(split_y, tile_rows), tile_x);
}

gemm_launch emit_stream_k_dynamic(ir_builder& ir, const kernel::configuration& config,
                                 llvm::Value* kernarg, llvm::Function* entry, llvm::Value* workgroup,
                                 llvm::Value* workitem, llvm::BasicBlock* done,
                                 llvm::Function* tile_count, matrix_instruction instruction,
                                 stream_k_queue& loop) {
    constexpr unsigned num_queues = stream_k::gfx950_queue_count;
    constexpr unsigned queue_stride = stream_k::gfx950_queue_stride;
    constexpr auto max_tiles = stream_k::uniform_order - 1;
    const bool split_tiles = config.schedule == kernel::tile_schedule::stream_k_dynamic_split;
    const bool mixed = config.schedule == kernel::tile_schedule::stream_k_dynamic_mixed;
    const bool ranged = split_tiles || mixed;
    const bool partial = ranged || config.schedule == kernel::tile_schedule::stream_k_dynamic_pair;
    loop.parts = static_cast<unsigned>(config.stream_k_parts.value_or(kernel::stream_k_part_count::two));
    auto* one = ir.getInt32(1);
    auto* zero = ir.getInt32(0);
    auto* i32 = ir.getInt32Ty();
    auto* i64 = ir.getInt64Ty();
    const auto word = [&](std::size_t offset) {
        constexpr auto schedule = app::stream_k_launch_argument_layout.slots[app::stream_k_word_index];
        auto* address = ir.CreateGEP(ir.getInt8Ty(), kernarg, ir.getInt32(schedule.offset + offset));
        return ir.CreateAlignedLoad(i32, address, llvm::Align(4));
    };
    const auto match = [&](llvm::Value* value, llvm::Value* expected) {
        return ir.CreateICmpEQ(value, expected);
    };
    const auto round_up = [&](llvm::Value* extent, unsigned tile) {
        return ir.CreateUDiv(ir.CreateAdd(ir.CreateZExt(extent, i64), ir.getInt64(tile - 1)), ir.getInt64(tile));
    };
    auto args = load_arguments(ir, config.launch_layout, kernarg, entry->getArg(0), one);
    constexpr auto flags_slot = app::stream_k_launch_argument_layout.slots[app::stream_k_flags_index];
    auto* flags_address = ir.CreateGEP(ir.getInt8Ty(), kernarg, ir.getInt32(flags_slot.offset));
    auto* flags = ir.CreateAlignedLoad(ir.getPtrTy(1), flags_address, llvm::Align(8));
    auto* items = word(offsetof(stream_k::dynamic_words, total_items));
    auto* grid = word(offsetof(stream_k::dynamic_words, workgroups));
    auto* iterations = ir.CreateTrunc(round_up(args.size.k, config.depth_u), i32);
    auto* splits = ir.CreateSelect(ir.CreateICmpULT(iterations, ir.getInt32(loop.parts)), one, ir.getInt32(loop.parts));
    auto* tile_rows = round_up(args.size.m, config.macro_tile[0]);
    auto* planes = ir.CreateMul(tile_rows, round_up(args.size.n, config.macro_tile[1]));
    auto* tiles = ir.CreateMul(planes, ir.CreateZExt(args.size.batches, i64));
    llvm::Value* mode = ir.getInt32(stream_k::hybrid_dynamic | (partial && !mixed ? 1u : 0u));
    llvm::Value* min_grid = ir.getInt32(num_queues);
    if (split_tiles)
        mode = ir.CreateOr(ir.getInt32(stream_k::hybrid_dynamic), ir.CreateTrunc(tiles, i32));
    if (ranged)
        min_grid = ir.CreateIntrinsic(llvm::Intrinsic::umin, {i32}, {items, min_grid});
    llvm::Value* mixed_mode = nullptr;
    llvm::Value* mixed_splits = nullptr;
    if (mixed) {
        auto* word_value = word(offsetof(stream_k::dynamic_words, stream_tiles_and_mode));
        mixed_splits = ir.CreateAnd(word_value, ir.getInt32(max_tiles));
        mixed_mode = ir.CreateAnd(word_value, ir.getInt32(~max_tiles));
    }
    const auto mixed_items = [&] {
        llvm::Value* extra_items = ir.CreateZExt(mixed_splits, i64);
        if (loop.parts != stream_k_pair_splits)
            extra_items = ir.CreateMul(extra_items, ir.getInt64(loop.parts - 1));
        return ir.CreateAdd(tiles, extra_items);
    };
    auto* valid = launch_valid(ir, args);
    for (auto* condition : {
             match(entry->getArg(0), one), match(entry->getArg(1), zero),
             match(entry->getArg(2), ir.getInt32(stream_k::gfx950_xcc_mapping)),
             match(entry->getArg(3), grid),
             match(mixed ? mixed_mode : word(offsetof(stream_k::dynamic_words, stream_tiles_and_mode)), mode),
             match(word(offsetof(stream_k::dynamic_words, iterations_per_tile)), iterations),
             match(word(offsetof(stream_k::dynamic_words, splits)), splits),
             match(word(offsetof(stream_k::dynamic_words, iterations_per_item)), ir.CreateUDiv(iterations, splits)),
             ir.CreateICmpNE(iterations, zero),
             partial && !ranged ? match(grid, ir.getInt32(stream_k_pair_splits)) : ir.CreateICmpUGE(grid, min_grid),
             ir.CreateICmpULE(grid, items), ir.CreateICmpULT(workgroup, grid),
             ir.CreateICmpULE(planes, ir.getInt64(0xffffffffu)),
             ir.CreateICmpULE(ir.CreateAdd(ir.CreateZExt(grid, i64), ir.CreateZExt(items, i64)),
                              ir.getInt64(0xffffffffu)),
             split_tiles ? match(ir.CreateMul(tiles, ir.getInt64(loop.parts)), ir.CreateZExt(items, i64))
                 : mixed ? match(mixed_items(), ir.CreateZExt(items, i64))
                 : match(tiles, partial ? ir.getInt64(1) : ir.CreateZExt(items, i64)),
             ir.CreateIsNotNull(flags),
             match(ir.CreateAnd(ir.CreatePtrToInt(flags, i64), ir.getInt64(queue_stride - 1)), ir.getInt64(0)),
         })
        valid = ir.CreateAnd(valid, condition);
    if (ranged)
        for (auto* condition : {
                 ir.CreateICmpUGE(tiles, ir.getInt64(2)), ir.CreateICmpULE(tiles, ir.getInt64(max_tiles)),
                 ir.CreateICmpUGE(iterations, ir.getInt32(loop.parts)),
             })
            valid = ir.CreateAnd(valid, condition);
    if (mixed) {
        valid = ir.CreateAnd(valid, ir.CreateICmpNE(mixed_splits, zero));
        valid = ir.CreateAnd(valid, ir.CreateICmpULT(ir.CreateZExt(mixed_splits, i64), tiles));
    }
    if (partial) {
        constexpr auto slot = app::stream_k_launch_argument_layout.slots[app::stream_k_workspace_index];
        auto* address = ir.CreateGEP(ir.getInt8Ty(), kernarg, ir.getInt32(slot.offset));
        auto* workspace = ir.CreateAlignedLoad(ir.getPtrTy(1), address, llvm::Align(8));
        loop.peer = {workspace, ir.CreateGEP(ir.getInt8Ty(), flags, ir.getInt32(num_queues * queue_stride))};
        if (ranged) {
            valid = ir.CreateAnd(valid, ir.CreateIsNotNull(workspace));
            valid = ir.CreateAnd(valid,
                match(ir.CreateAnd(ir.CreatePtrToInt(workspace, i64), ir.getInt64(3)), ir.getInt64(0)));
        } else {
            for (auto* condition : {
                     match(items, ir.getInt32(stream_k_pair_splits)),
                     match(args.size.m, ir.getInt32(config.macro_tile[0])),
                     match(args.size.n, ir.getInt32(config.macro_tile[1])),
                     match(args.size.k, ir.getInt32(config.depth_u * stream_k_static_blocks)),
                     match(args.size.batches, one), ir.CreateIsNotNull(workspace),
                     match(ir.CreateAnd(ir.CreatePtrToInt(workspace, i64), ir.getInt64(3)), ir.getInt64(0)),
                 })
                valid = ir.CreateAnd(valid, condition);
        }
    }

    auto* setup = region(ir, "stream.k.queue.setup");
    loop.next = region(ir, "stream.k.queue.next");
    auto* pop = region(ir, "stream.k.queue.pop");
    auto* broadcast = region(ir, "stream.k.queue.broadcast");
    auto* tile_region = region(ir, "stream.k.queue.tile");
    ir.CreateCondBr(valid, setup, done);
    ir.SetInsertPoint(setup);
    auto* queue = ir.CreateURem(workgroup, ir.getInt32(num_queues));
    auto* counter = ir.CreateGEP(ir.getInt8Ty(), flags, ir.CreateMul(queue, ir.getInt32(queue_stride)));
    const auto count = [&](llvm::Value* total) {
        auto* base = ir.CreateUDiv(total, ir.getInt32(num_queues));
        auto* remainder = ir.CreateURem(total, ir.getInt32(num_queues));
        auto* extra = ir.CreateZExt(ir.CreateICmpULT(queue, remainder), i32);
        return ir.CreateAdd(base, extra);
    };
    auto* limit = ir.CreateSub(ir.CreateAdd(count(items), count(grid)), one);
    auto* mailbox = new llvm::GlobalVariable(*entry->getParent(), i32, false,
        llvm::GlobalValue::InternalLinkage, llvm::UndefValue::get(i32), "stream.k.queue.mailbox", nullptr,
        llvm::GlobalValue::NotThreadLocal, 3);
    mailbox->setAlignment(llvm::Align(4));
    loop.mailbox = mailbox;
    args.size.k = emit_effective_k(ir, args.size.k, args.output.alpha);
    ir.CreateBr(loop.next);

    ir.SetInsertPoint(loop.next);
    auto* index = emit_stream_k_ticket(ir, counter, limit, workitem, mailbox, pop, broadcast,
        llvm::AtomicOrdering::Monotonic, workgroup_memory::lds);
    auto* interleaved = ir.CreateAdd(ir.CreateMul(ir.CreateZExt(index, i64), ir.getInt64(num_queues)),
                                    ir.CreateZExt(queue, i64));
    ir.CreateCondBr(ir.CreateICmpULT(interleaved, ir.CreateZExt(items, i64)), tile_region, done);

    ir.SetInsertPoint(tile_region);
    llvm::Value* tile;
    llvm::Value* traversal_gsu = ir.getInt32(partial ? (loop.parts | k0_gsu_encoding.coalesced_k) : 1);
    if (ranged) {
        auto* item = ir.CreateTrunc(interleaved, i32);
        auto* parts = ir.getInt32(loop.parts);
        llvm::Value* split_count = parts;
        llvm::Value* partial_item = item;
        llvm::Value* full_tiles = zero;
        if (mixed) {
            full_tiles = ir.CreateSub(ir.CreateTrunc(tiles, i32), mixed_splits);
            loop.split_tile = ir.CreateICmpUGE(item, full_tiles);
            partial_item = ir.CreateSub(item, full_tiles);
            split_count = ir.CreateSelect(loop.split_tile, parts, one);
            traversal_gsu = ir.CreateSelect(loop.split_tile,
                ir.getInt32(loop.parts | k0_gsu_encoding.coalesced_k), one);
        }
        auto* partial_tile = ir.CreateUDiv(partial_item, parts);
        auto* output_tile = mixed ? ir.CreateSelect(loop.split_tile, ir.CreateAdd(full_tiles, partial_tile), item)
                                  : partial_tile;
        auto* part = ir.CreateURem(partial_item, parts);
        if (mixed)
            part = ir.CreateSelect(loop.split_tile, part, zero);
        if (loop.parts > stream_k_pair_splits) {
            auto* blocks = ir.CreateUDiv(iterations, parts);
            auto* extra = ir.CreateURem(iterations, parts);
            auto* prefix = ir.CreateIntrinsic(llvm::Intrinsic::umin, {i32}, {part, extra});
            auto* extra_for_part = ir.CreateZExt(ir.CreateICmpULT(part, extra), i32);
            loop.begin_block = ir.CreateAdd(ir.CreateMul(part, blocks), prefix);
            loop.end_block = ir.CreateAdd(loop.begin_block, ir.CreateAdd(blocks, extra_for_part));
        } else {
            auto* first_part_end = ir.CreateUDiv(ir.CreateAdd(iterations, one), parts);
            auto* first_part = match(part, zero);
            loop.begin_block = ir.CreateSelect(first_part, zero, first_part_end);
            loop.end_block = ir.CreateSelect(first_part, first_part_end, iterations);
        }
        if (mixed)
            loop.end_block = ir.CreateSelect(loop.split_tile, loop.end_block, iterations);
        auto* rows = ir.CreateTrunc(tile_rows, i32);
        tile = split_tile_index(ir, output_tile, rows, split_count, part);
        auto* workspace_size = ir.getInt64(loop.parts * config.macro_tile[0] * config.macro_tile[1]);
        auto* workspace_index = ir.CreateMul(ir.CreateZExt(partial_tile, i64), workspace_size);
        loop.peer.workspace = ir.CreateGEP(ir.getFloatTy(), loop.peer.workspace, workspace_index);
        loop.peer.ready = ir.CreateGEP(i32, loop.peer.ready, partial_tile);
    } else if (partial) {
        tile = ir.CreateTrunc(interleaved, i32);
    } else {
        // With one worker per tile, the writer matches the contiguous static XCD remap.
        auto* prefix = ir.CreateAdd(ir.CreateMul(queue, ir.CreateUDiv(items, ir.getInt32(num_queues))),
            ir.CreateIntrinsic(llvm::Intrinsic::umin, {i32}, {queue, ir.CreateURem(items, ir.getInt32(num_queues))}));
        auto* contiguous = ir.CreateAdd(prefix, index);
        tile = ir.CreateSelect(match(grid, items), contiguous, ir.CreateTrunc(interleaved, i32));
    }
    const auto lane = emit_traversal(ir, config, tile, workitem,
        args.size.m, args.size.n, traversal_gsu, zero, tile_count, instruction);
    return {{args, tile, {}, nullptr}, lane};
}

gemm_launch emit_stream_k_static_partials(ir_builder& ir, const kernel::configuration& config,
                                   llvm::Value* kernarg, llvm::Function* entry, llvm::Value* workgroup,
                                   llvm::Value* workitem, llvm::BasicBlock* done,
                                   llvm::Function* tile_count, matrix_instruction instruction,
                                   stream_k_peer& peer, static_stream_k_loop& loop) {
    auto* zero = ir.getInt32(0);
    auto* one = ir.getInt32(1);
    const auto parts = config.static_stream_k.workgroups;
    auto* workers = ir.getInt32(parts);
    const auto& extent = config.static_stream_k;
    const auto tiles = extent.tiles;
    const auto blocks = extent.blocks_per_tile;
    const bool batched = extent.strided_batches > 1;
    const bool parallel = config.schedule == kernel::tile_schedule::stream_k_static_parallel;
    const bool fixed_matrix = parallel || (!batched && extent.tile_columns > 1);
    const bool needs_peers = !parallel && static_stream_k_needs_peers(config);
    const auto logical_tiles = std::uint64_t{extent.strided_batches} * extent.tile_rows_per_batch;
    if (extent.tile_rows_per_batch != 1
        && (!batched || extent.tile_rows_per_batch == 0 || extent.tile_columns != 1 || parallel
            || extent.edge_rows || !extent.compact_batch_strides || !extent.tail_columns
            || blocks != 1 || logical_tiles != tiles || tiles != parts
            || instruction != matrix_instruction::wmma_32))
        throw std::invalid_argument("StaticGrid multiple M tiles per batch require compact whole tiles with one K block");
    if (batched && (tiles > logical_tiles || (logical_tiles - tiles) % parts))
        throw std::invalid_argument("StaticGrid requires a whole number of data-parallel tiles per workgroup");
    const auto dp_tiles = batched ? logical_tiles - tiles : 0;
    const auto steps = tiles * blocks;
    const auto base_chunk = steps / parts;
    const auto splits = parallel ? extent.splits_per_tile() : parts;
    const auto rows = fixed_matrix ? extent.tile_rows() : batched ? extent.tile_rows_per_batch : tiles;
    const auto total_rows = rows * config.macro_tile[0];
    const auto total_columns = (parallel ? extent.tile_columns : 1) * config.macro_tile[1];
    const auto matrix = fixed_matrix ? extent.parallel_matrix(config.macro_tile)
        : batched ? std::array{total_rows, config.macro_tile[1]} : config.macro_tile;
    const auto compact_batch_columns = extent.compact_batch_strides ? extent.tail_columns : std::nullopt;
    const auto full_k = config.depth_u * blocks;
    const auto load_slot = [&](const codegen::Slot& slot, llvm::Type* type) {
        auto* address = ir.CreateGEP(ir.getInt8Ty(), kernarg, ir.getInt32(slot.offset));
        return ir.CreateAlignedLoad(type, address, llvm::Align(type->isPointerTy() ? 8 : 4), slot.argument.name);
    };
    const auto word = [&](app::stream_k_word field) {
        return load_slot(app::stream_k_slot(field), ir.getInt32Ty());
    };
    const auto match = [&](llvm::Value* value, llvm::Value* expected) {
        return ir.CreateICmpEQ(value, expected);
    };
    const auto pointer = [&](std::size_t index) {
        return load_slot(config.launch_layout.slots[index], ir.getPtrTy(1));
    };
    auto args = load_arguments(ir, config.launch_layout, kernarg, entry->getArg(0), one);
    auto* ready = pointer(app::stream_k_flags_index);
    auto* workspace = needs_peers || parallel ? pointer(app::stream_k_workspace_index) : nullptr;
    auto* valid = launch_valid(ir, args);
    const bool wave32 = instruction == matrix_instruction::wmma_32;
    // gfx1250's static identity mapping packs WGM=1 and XCC=1 in the v3 header.
    auto* mapping = ir.getInt32(wave32 ? (1u << 10) | 1u : 0u);
    const auto matches_extent = [&](llvm::Value* extent, unsigned aligned, std::optional<unsigned> tail) -> llvm::Value* {
        auto* full = match(extent, ir.getInt32(aligned));
        if (tail)
            return ir.CreateOr(full, match(extent, ir.getInt32(*tail)));
        return full;
    };
    const auto divider = extent.packet_divider.value_or(blocks == 3
        ? kernel::static_stream_k_divider{0xaaaaaaabu, 1}
        : kernel::static_stream_k_divider{0x40000000u, 0});
    for (auto* condition : {
             match(entry->getArg(0), one), match(entry->getArg(1), zero),
             match(entry->getArg(2), mapping), match(entry->getArg(3), workers),
             fixed_matrix ? match(args.size.m, ir.getInt32(matrix[0]))
                 : matches_extent(args.size.m, total_rows, extent.edge_rows),
             fixed_matrix || compact_batch_columns
                 ? match(args.size.n, ir.getInt32(compact_batch_columns.value_or(matrix[1])))
                 : matches_extent(args.size.n, total_columns, extent.tail_columns),
             fixed_matrix ? match(args.size.k, ir.getInt32(extent.tail_k.value_or(full_k)))
                 : matches_extent(args.size.k, full_k, extent.tail_k),
             match(args.size.batches, ir.getInt32(extent.strided_batches)),
             match(word(app::stream_k_word::iterations), ir.getInt32(blocks)),
             match(word(app::stream_k_word::multiplier), ir.getInt32(divider.multiplier)),
             match(word(app::stream_k_word::shift), ir.getInt32(divider.shift)),
             match(word(app::stream_k_word::iterations_per_wg), ir.getInt32(base_chunk)),
             match(word(app::stream_k_word::grid), workers),
             // The parallel packet carries splits per output tile in the final schedule word.
             match(word(app::stream_k_word::tiles), ir.getInt32(parallel ? splits : tiles)),
             // A null synchronizer identifies parallel reduction for the native ABI.
             parallel ? ir.CreateIsNull(ready) : ir.CreateIsNotNull(ready),
             needs_peers || parallel ? ir.CreateIsNotNull(workspace) : ir.getTrue(),
             ir.CreateICmpULT(workgroup, workers),
         })
        valid = ir.CreateAnd(valid, condition);
    if (wave32) {
        const bool allow_dense_tail_strides = fixed_matrix && extent.tail_k
            && config.operands.a == kernel::contiguous_axis::reduction
            && config.operands.b == kernel::contiguous_axis::reduction;
        auto* k_stride = config.static_stream_k.tail_k ? ir.getInt32(full_k) : args.size.k;
        auto* a_stride = config.operands.a == kernel::contiguous_axis::reduction ? k_stride
            : tiles == 1 ? args.size.m : ir.getInt32(total_rows);
        const auto matches_stride = [&](llvm::Value* stride, llvm::Value* padded) -> llvm::Value* {
            auto* padded_match = match(stride, padded);
            return allow_dense_tail_strides ? ir.CreateOr(padded_match, match(stride, args.size.k)) : padded_match;
        };
        for (auto* condition : {
                 matches_stride(args.a.stride, a_stride), matches_stride(args.b.stride, k_stride),
                 match(args.c.stride, args.size.m), match(args.d.stride, args.size.m),
                 ir.CreateIsNull(args.output.scale), ir.CreateIsNull(args.output.bias),
                 match(args.output.activation, zero),
             })
            valid = ir.CreateAnd(valid, condition);
        if (batched || fixed_matrix) {
            const auto [m, tile_n] = matrix;
            const auto n = compact_batch_columns.value_or(tile_n);
            for (auto* condition : {
                     match(args.a.batch_stride, allow_dense_tail_strides
                         ? ir.CreateMul(args.a.stride, ir.getInt32(m)) : ir.getInt32(m * full_k)),
                     match(args.b.batch_stride, allow_dense_tail_strides
                         ? ir.CreateMul(args.b.stride, ir.getInt32(n)) : ir.getInt32(n * full_k)),
                     match(args.c.batch_stride, ir.getInt32(m * n)),
                     match(args.d.batch_stride, ir.getInt32(m * n)),
                 })
                valid = ir.CreateAnd(valid, condition);
        }
    }
    if (parallel) {
        valid = ir.CreateAnd(valid, match(args.c.base, workspace));
        valid = ir.CreateAnd(valid, match(args.d.base, workspace));
    }
    auto* checked = region(ir, parallel ? "stream.k.static.parallel" : "stream.k.tree.pair");
    ir.CreateCondBr(valid, checked, done);
    ir.SetInsertPoint(checked);
    if (needs_peers) {
        peer = {
            ir.CreateGEP(ir.getFloatTy(), workspace, ir.getInt32(config.macro_tile[0] * config.macro_tile[1])),
            ir.CreateGEP(ir.getInt32Ty(), ready, one),
            parts,
        };
    }
    llvm::Value* tile = workgroup;
    llvm::Value* traversal_gsu = ir.getInt32(splits | k0_gsu_encoding.coalesced_k);
    if (parallel && tiles > 1) {
        auto* per_tile = ir.getInt32(splits);
        auto* output_tile = ir.CreateUDiv(workgroup, per_tile);
        auto* part = ir.CreateURem(workgroup, per_tile);
        tile = split_tile_index(ir, output_tile, ir.getInt32(rows), per_tile, part);
    } else if (tiles > 1) {
        // Award each leftover K step to one of the earliest ranks, then cut the
        // resulting flat interval at each tile boundary before calling WMMA.
        auto* extra = ir.getInt32(steps % parts);
        const auto min = [&](llvm::Value* a, llvm::Value* b) {
            return ir.CreateIntrinsic(llvm::Intrinsic::umin, {ir.getInt32Ty()}, {a, b});
        };
        auto* base = ir.getInt32(base_chunk);
        auto* first = ir.CreateAdd(ir.CreateMul(workgroup, base), min(workgroup, extra));
        auto* assigned = ir.CreateAdd(base, ir.CreateZExt(ir.CreateICmpULT(workgroup, extra), ir.getInt32Ty()));
        auto* per_tile = ir.getInt32(blocks);
        auto* dp_end = ir.getInt32(dp_tiles * blocks);
        auto* sk_first = dp_tiles ? ir.CreateAdd(dp_end, first) : first;
        auto* initial = dp_tiles ? ir.CreateMul(workgroup, per_tile) : sk_first;
        loop.assigned_end = ir.CreateAdd(sk_first, assigned);
        loop.header = region(ir, "stream.k.static.tile");
        ir.CreateBr(loop.header);
        ir.SetInsertPoint(loop.header);
        loop.cursor = ir.CreatePHI(ir.getInt32Ty(), 2, "stream.k.static.cursor");
        loop.cursor->addIncoming(initial, checked);
        tile = ir.CreateUDiv(loop.cursor, per_tile);
        auto* tile_start = ir.CreateMul(tile, per_tile);
        auto* segment_end = min(ir.CreateAdd(tile_start, per_tile), loop.assigned_end);
        loop.begin_block = ir.CreateSub(loop.cursor, tile_start);
        loop.end_block = ir.CreateSub(segment_end, tile_start);
        loop.next_cursor = segment_end;
        if (dp_tiles) {
            // Walk whole data-parallel batches by grid stride, then enter this
            // rank's existing Stream-K interval at its batch-inclusive offset.
            auto* dp_next = ir.CreateAdd(loop.cursor, ir.getInt32(parts * blocks));
            auto* next_or_sk = ir.CreateSelect(ir.CreateICmpULT(dp_next, dp_end), dp_next, sk_first);
            loop.next_cursor = ir.CreateSelect(ir.CreateICmpULT(loop.cursor, dp_end), next_or_sk, segment_end);
        }
        traversal_gsu = one;
    }
    const auto lane = emit_traversal(ir, config, tile, workitem,
        args.size.m, args.size.n, traversal_gsu, zero, tile_count, instruction);
    args.size.k = emit_effective_k(ir, args.size.k, args.output.alpha);
    if (parallel) {
        // The original clears only the first workspace plane when alpha is zero.
        auto* has_reduction = ir.CreateICmpNE(args.size.k, zero);
        auto* first_plane = ir.CreateICmpEQ(lane.split_index, zero);
        auto* active = region(ir, "stream.k.static.parallel.active");
        ir.CreateCondBr(ir.CreateOr(has_reduction, first_plane), active, done);
        ir.SetInsertPoint(active);
        if (extent.tail_k) {
            // Partition scheduled blocks, including the partial last block, before masking to logical K.
            auto* base = ir.getInt32(base_chunk);
            auto* extra = ir.getInt32(blocks % splits);
            auto* rank = lane.split_index;
            auto* preceding_extras = ir.CreateIntrinsic(llvm::Intrinsic::umin, {ir.getInt32Ty()}, {rank, extra});
            auto* count = ir.CreateAdd(base, ir.CreateZExt(ir.CreateICmpULT(rank, extra), ir.getInt32Ty()));
            loop.begin_block = ir.CreateAdd(ir.CreateMul(rank, base), preceding_extras);
            loop.end_block = ir.CreateAdd(loop.begin_block, count);
        }
    }
    return {{args, tile, {}, nullptr}, lane};
}

enum class peer_workspace_operation { publish, read, add };

llvm::Value* emit_stream_k_peer_workspace(ir_builder& ir, llvm::Value* workspace, llvm::Value* workitem,
                                          llvm::Value* accumulator, const kernel::configuration& config,
                                          peer_workspace_operation operation,
                                          const traversal* wmma_output = nullptr) {
    const auto access_slot = [&](unsigned component, llvm::Value* offset) {
        auto* address = ir.CreateGEP(ir.getFloatTy(), workspace, offset);
        auto* index = ir.getInt32(component);
        auto* value = operation == peer_workspace_operation::read
            ? nullptr : ir.CreateExtractElement(accumulator, index);
        if (operation == peer_workspace_operation::publish) {
            ir.CreateAlignedStore(value, address, llvm::Align(4));
        } else {
            llvm::Value* partial = ir.CreateAlignedLoad(ir.getFloatTy(), address, llvm::Align(4));
            if (operation == peer_workspace_operation::add)
                partial = ir.CreateFAdd(value, partial);
            accumulator = ir.CreateInsertElement(accumulator, partial, index);
        }
    };
    if (wmma_output) {
        constexpr unsigned width = accumulator_width(matrix_instruction::wmma_32);
        static_assert(width == 8);
        if (config.static_stream_k.workspace == kernel::wmma_workspace_layout::component_planes) {
            if (config.wave_fragments.size() != 1)
                throw std::invalid_argument("Wave32 component planes require one fragment per wave");
            // Native scalar stores place all work-items for one register together.
            for (unsigned component = 0; component < width; ++component) {
                auto* base = ir.getInt32(component * config.max_workgroup_size);
                access_slot(component, ir.CreateAdd(base, workitem));
            }
            return accumulator;
        }
        for (unsigned fragment = 0; fragment < config.wave_fragments.size(); ++fragment) {
            const auto output = output_fragment(ir, *wmma_output, fragment);
            // The native 2x2-wave, 2x1-fragment plane stores two blocks of
            // eight scalars per native thread. Translate from (M,N) coordinates.
            auto* row = config.static_stream_k.tiles == 1 ? output.row
                : ir.CreateURem(output.row, ir.getInt32(config.macro_tile[0]));
            auto* row_half = ir.CreateAnd(ir.CreateLShr(row, ir.getInt32(3)), ir.getInt32(1));
            auto* component = ir.CreateAnd(row, ir.getInt32(7));
            auto* plane_block = ir.CreateShl(ir.CreateLShr(row, ir.getInt32(5)), ir.getInt32(10));
            auto* wave_m = ir.CreateAnd(ir.CreateLShr(row, ir.getInt32(4)), ir.getInt32(1));
            for (unsigned i = 0; i < width; ++i) {
                auto* column = ir.CreateAdd(output.output_column, ir.getInt32(i));
                auto* wave = ir.CreateAdd(wave_m, ir.CreateShl(ir.CreateLShr(column, ir.getInt32(4)), ir.getInt32(1)));
                auto* lane = ir.CreateAdd(ir.CreateShl(row_half, ir.getInt32(4)), ir.CreateAnd(column, ir.getInt32(15)));
                auto* serial = ir.CreateAdd(ir.CreateShl(wave, ir.getInt32(5)), lane);
                auto* slot = ir.CreateAdd(plane_block, ir.CreateAdd(ir.CreateShl(serial, ir.getInt32(3)), component));
                access_slot(fragment * width + i, slot);
            }
        }
        return accumulator;
    }
    constexpr unsigned wave_size = 64;
    constexpr unsigned waves_per_axis = 2;
    constexpr unsigned fragment_elements = mfma_accumulator_elements;
    const auto fragments = config.wave_fragments.size();
    const auto packing = static_cast<unsigned>(config.workspace_packing);
    const bool vector_access = config.workspace_memory != kernel::stream_k_workspace_memory::scalar;
    const bool quad_exchange = config.workspace_memory == kernel::stream_k_workspace_memory::packed_quad;
    if (packing == 4 && config.macro_tile == std::array{32u, 64u}) {
        constexpr unsigned mfma_extent = 16;
        constexpr unsigned threads = wave_size * waves_per_axis * waves_per_axis;
        const auto [fragment_rows, fragment_columns] = config.wave_fragments;
        if (threads != config.max_workgroup_size || vector_access ||
            (config.wave_fragments != kernel::fragment_grid{1, 2} &&
             config.wave_fragments != kernel::fragment_grid{2, 1}))
            throw std::invalid_argument("Packed 32x64 Stream-K requires the verified scalar-memory wave layouts");
        const unsigned wave_rows = config.macro_tile[0] / (mfma_extent * fragment_rows);
        const unsigned wave_columns = config.macro_tile[1] / (mfma_extent * fragment_columns);
        auto* lane = ir.CreateURem(workitem, ir.getInt32(wave_size));
        auto* wave = ir.CreateUDiv(workitem, ir.getInt32(wave_size));
        auto* lane_m = ir.CreateURem(lane, ir.getInt32(mfma_extent));
        auto* lane_group = ir.CreateUDiv(lane, ir.getInt32(mfma_extent));
        auto* native_lane_base = ir.CreateMul(ir.CreateUDiv(lane_m, ir.getInt32(packing)),
                                              ir.getInt32(mfma_extent));
        auto* packed_component = ir.CreateURem(lane_m, ir.getInt32(packing));
        for (unsigned fragment = 0; fragment < fragments; ++fragment) {
            auto* block_m = ir.CreateAdd(ir.CreateMul(ir.CreateURem(wave, ir.getInt32(wave_rows)),
                                                      ir.getInt32(fragment_rows)),
                                         ir.getInt32(fragment / fragment_columns));
            auto* block_n = ir.CreateAdd(ir.CreateMul(ir.CreateUDiv(wave, ir.getInt32(wave_rows)),
                                                      ir.getInt32(fragment_columns)),
                                         ir.getInt32(fragment % fragment_columns));
            auto* native_wave = ir.CreateAdd(ir.CreateURem(block_m, ir.getInt32(wave_rows)),
                ir.CreateMul(ir.CreateURem(block_n, ir.getInt32(wave_columns)), ir.getInt32(wave_rows)));
            auto* ordinal = ir.CreateAdd(ir.CreateUDiv(block_m, ir.getInt32(wave_rows)),
                ir.CreateMul(ir.CreateUDiv(block_n, ir.getInt32(wave_columns)), ir.getInt32(fragment_rows)));
            auto* serial_base = ir.CreateAdd(native_lane_base,
                ir.CreateAdd(ir.CreateMul(native_wave, ir.getInt32(wave_size)),
                             ir.CreateMul(ordinal, ir.getInt32(threads))));
            auto* column = ir.CreateMul(lane_group, ir.getInt32(fragment_elements));
            for (unsigned element = 0; element < fragment_elements; ++element) {
                auto* serial = ir.CreateAdd(serial_base, ir.CreateAdd(column, ir.getInt32(element)));
                auto* offset = ir.CreateAdd(ir.CreateMul(serial, ir.getInt32(packing)), packed_component);
                access_slot(fragment * fragment_elements + element, offset);
            }
        }
        return accumulator;
    }
    if (vector_access && packing != 4)
        throw std::invalid_argument("Vector Stream-K memory requires four packed workspace components");
    if (packing != 1 && (config.wave_fragments.columns != 1 || config.wave_fragments.rows != packing ||
                         config.max_workgroup_size != wave_size * waves_per_axis * waves_per_axis))
        throw std::invalid_argument("Packed Stream-K workspace requires one vector across the M fragments");
    // The writer interleaves row fragments across M waves. The shared traversal assigns each wave a contiguous strip.
    auto* lane = ir.CreateURem(workitem, ir.getInt32(wave_size));
    auto* wave = ir.CreateUDiv(workitem, ir.getInt32(wave_size));
    if (config.wave_fragments.columns > 1) {
        if (config.macro_tile != std::array{32u, 64u} ||
            config.wave_fragments != kernel::fragment_grid{1, 2} ||
            packing != 1 || config.max_workgroup_size != wave_size * waves_per_axis * waves_per_axis)
            throw std::invalid_argument("Scalar Stream-K N fragments require the verified 32x64 layout");
        constexpr unsigned matrix_rows = 16;
        auto* lane_row = ir.CreateURem(lane, ir.getInt32(matrix_rows));
        auto* column_quad = ir.CreateUDiv(lane, ir.getInt32(matrix_rows));
        auto* native_quad_base = ir.CreateUDiv(column_quad, ir.getInt32(2));
        auto* native_ordinal_base = ir.CreateMul(ir.CreateURem(column_quad, ir.getInt32(2)),
                                                ir.getInt32(fragment_elements));
        auto* wave_base = ir.CreateMul(wave, ir.getInt32(wave_size));
        auto* first_serial = ir.CreateAdd(wave_base, ir.CreateAdd(lane_row,
            ir.CreateMul(native_quad_base, ir.getInt32(matrix_rows))));
        for (unsigned column_fragment = 0; column_fragment < config.wave_fragments.columns; ++column_fragment) {
            auto* serial = column_fragment == 0 ? first_serial
                : ir.CreateAdd(first_serial, ir.getInt32(2 * matrix_rows));
            for (unsigned element = 0; element < fragment_elements; ++element) {
                auto* ordinal = ir.CreateAdd(native_ordinal_base, ir.getInt32(element));
                auto* offset = ir.CreateAdd(serial, ir.CreateMul(ordinal, ir.getInt32(config.max_workgroup_size)));
                access_slot(column_fragment * fragment_elements + element, offset);
            }
        }
        return accumulator;
    }
    auto* wave_m = ir.CreateURem(wave, ir.getInt32(waves_per_axis));
    auto* wave_n_base = ir.CreateSub(wave, wave_m);
    auto* wave_row = ir.CreateMul(wave_m, ir.getInt32(fragments));
    const auto access_vector = [&](unsigned component, llvm::Value* offset, llvm::Value* packed_component) {
        auto* address = ir.CreateGEP(ir.getFloatTy(), workspace, offset);
        auto* type = llvm::FixedVectorType::get(ir.getFloatTy(), packing);
        auto* index = ir.getInt32(component);
        auto* first_lane = ir.CreateAnd(lane, ir.getInt32(~(packing - 1)));
        auto* leader = ir.CreateICmpEQ(packed_component, ir.getInt32(0));
        const auto read_lane = [&](unsigned quad_lane, llvm::Value* value) {
            llvm::Value* shuffled;
            if (quad_exchange) {
                // Quad-permute packs one two-bit source selector for each destination lane.
                const auto broadcast = quad_lane * 0x55;
                auto* bits = ir.CreateBitCast(value, ir.getInt32Ty());
                shuffled = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_update_dpp, {ir.getInt32Ty()},
                    {llvm::UndefValue::get(ir.getInt32Ty()), bits, ir.getInt32(broadcast),
                     ir.getInt32(0xf), ir.getInt32(0xf), ir.getTrue()});
            } else {
                auto* src = quad_lane == 0 ? first_lane : ir.CreateAdd(first_lane, ir.getInt32(quad_lane));
                auto* byte = ir.CreateMul(src, ir.getInt32(sizeof(float)));
                auto* bits = ir.CreateBitCast(value, ir.getInt32Ty());
                shuffled = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_ds_bpermute, {}, {byte, bits});
            }
            return ir.CreateBitCast(shuffled, ir.getFloatTy());
        };
        if (operation != peer_workspace_operation::publish) {
            auto* begin = ir.GetInsertBlock();
            auto* read = region(ir, "stream.k.workspace.vector.read");
            auto* next = region(ir, "stream.k.workspace.vector.share");
            ir.CreateCondBr(leader, read, next);
            ir.SetInsertPoint(read);
            auto* loaded = ir.CreateAlignedLoad(type, address, llvm::Align(4), "stream.k.workspace.vector");
            ir.CreateBr(next);
            ir.SetInsertPoint(next);
            auto* values = ir.CreatePHI(type, 2);
            values->addIncoming(llvm::ConstantAggregateZero::get(type), begin);
            values->addIncoming(loaded, read);
            llvm::Value* shared = llvm::PoisonValue::get(type);
            for (unsigned i = 0; i < packing; ++i) {
                auto* word = ir.CreateExtractElement(values, ir.getInt32(i));
                shared = ir.CreateInsertElement(shared, read_lane(0, word), ir.getInt32(i));
            }
            llvm::Value* partial = ir.CreateExtractElement(shared, packed_component);
            if (operation == peer_workspace_operation::add)
                partial = ir.CreateFAdd(ir.CreateExtractElement(accumulator, index), partial);
            accumulator = ir.CreateInsertElement(accumulator, partial, index);
            return;
        }
        auto* value = ir.CreateExtractElement(accumulator, index);
        llvm::Value* values = ir.CreateInsertElement(llvm::PoisonValue::get(type), value, ir.getInt32(0));
        // Each group of four neighboring lanes holds one packed workspace slot.
        for (unsigned i = 1; i < packing; ++i)
            values = ir.CreateInsertElement(values, read_lane(i, value), ir.getInt32(i));
        auto* publish = region(ir, "stream.k.workspace.vector.publish");
        auto* next = region(ir, "stream.k.workspace.vector.next");
        ir.CreateCondBr(leader, publish, next);
        ir.SetInsertPoint(publish);
        ir.CreateAlignedStore(values, address, llvm::Align(4));
        ir.CreateBr(next);
        ir.SetInsertPoint(next);
    };
    for (unsigned fragment = 0; fragment < fragments; ++fragment) {
        auto* row = ir.CreateAdd(wave_row, ir.getInt32(fragment));
        llvm::Value* native_fragment = nullptr;
        llvm::Value* native_wave;
        auto* native_lane = lane;
        llvm::Value* packed_component = nullptr;
        if (packing == 1) {
            native_fragment = ir.CreateUDiv(row, ir.getInt32(waves_per_axis));
            native_wave = ir.CreateAdd(wave_n_base, ir.CreateURem(row, ir.getInt32(waves_per_axis)));
        } else {
            constexpr unsigned matrix_rows = 16;
            auto* lane_m = ir.CreateURem(lane, ir.getInt32(matrix_rows));
            auto* logical_row = ir.CreateAdd(ir.CreateMul(row, ir.getInt32(matrix_rows)), lane_m);
            auto* vector_row = ir.CreateUDiv(logical_row, ir.getInt32(packing));
            native_wave = ir.CreateAdd(wave_n_base, ir.CreateUDiv(vector_row, ir.getInt32(matrix_rows)));
            auto* lane_n_base = ir.CreateSub(lane, lane_m);
            native_lane = ir.CreateAdd(lane_n_base, ir.CreateURem(vector_row, ir.getInt32(matrix_rows)));
            packed_component = ir.CreateURem(logical_row, ir.getInt32(packing));
        }
        auto* native_serial = ir.CreateAdd(native_lane, ir.CreateMul(native_wave, ir.getInt32(wave_size)));
        for (unsigned element = 0; element < fragment_elements; ++element) {
            auto* ordinal = native_fragment
                ? ir.CreateAdd(native_fragment, ir.getInt32(element * fragments))
                : ir.getInt32(element);
            auto* offset = ir.CreateAdd(native_serial, ir.CreateMul(ordinal, ir.getInt32(config.max_workgroup_size)));
            const auto component = fragment * fragment_elements + element;
            if (vector_access) {
                access_vector(component, ir.CreateMul(offset, ir.getInt32(packing)), packed_component);
                continue;
            }
            if (packed_component)
                offset = ir.CreateAdd(ir.CreateMul(offset, ir.getInt32(packing)), packed_component);
            access_slot(component, offset);
        }
    }
    return accumulator;
}

llvm::Value* emit_stream_k_dynamic_fold(ir_builder& ir, const stream_k_queue& queue,
                                        const kernel::configuration& config, llvm::Value* workitem,
                                        llvm::Value* split_index, llvm::Value* accumulator) {
    auto* one = ir.getInt32(1);
    const auto partial_address = [&](llvm::Value* part) {
        auto* size = ir.getInt32(config.macro_tile[0] * config.macro_tile[1]);
        return ir.CreateGEP(ir.getFloatTy(), queue.peer.workspace, ir.CreateMul(part, size));
    };
    emit_stream_k_peer_workspace(ir, partial_address(split_index), workitem, accumulator, config,
                                  peer_workspace_operation::publish);
    const auto agent = ir.getContext().getOrInsertSyncScopeID("agent");
    ir.CreateFence(llvm::AtomicOrdering::Release, agent);
    emit_workgroup_barrier(ir);
    auto* arrive = region(ir, "stream.k.arrive.atomic");
    auto* share = region(ir, "stream.k.arrive.broadcast");
    auto* finalize = region(ir, "stream.k.arrive.finalize");
    auto* last = ir.getInt32(queue.parts - 1);
    auto* ticket = emit_stream_k_ticket(ir, queue.peer.ready, last, workitem, queue.mailbox, arrive, share,
                                      llvm::AtomicOrdering::AcquireRelease, workgroup_memory::all);
    ir.CreateCondBr(ir.CreateICmpEQ(ticket, last), finalize, queue.next);
    ir.SetInsertPoint(finalize);
    ir.CreateFence(llvm::AtomicOrdering::Acquire, agent);
    if (queue.parts == stream_k_pair_splits)
        return emit_stream_k_peer_workspace(ir, partial_address(ir.CreateSub(one, split_index)),
            workitem, accumulator, config, peer_workspace_operation::add);

    llvm::Value* sum = nullptr;
    for (unsigned part = 0; part < queue.parts; ++part) {
        auto* local = ir.GetInsertBlock();
        auto* reload = region(ir, "stream.k.partial.reload");
        auto* combine = region(ir, "stream.k.partial.combine");
        auto* index = ir.getInt32(part);
        ir.CreateCondBr(ir.CreateICmpEQ(split_index, index), combine, reload);

        ir.SetInsertPoint(reload);
        auto* saved = emit_stream_k_peer_workspace(ir, partial_address(index), workitem,
            llvm::PoisonValue::get(accumulator->getType()), config, peer_workspace_operation::read);
        auto* loaded = ir.GetInsertBlock();
        ir.CreateBr(combine);

        ir.SetInsertPoint(combine);
        auto* value = ir.CreatePHI(accumulator->getType(), 2, "stream.k.ordered.partial");
        value->addIncoming(accumulator, local);
        value->addIncoming(saved, loaded);
        sum = sum ? ir.CreateFAdd(sum, value) : value;
    }
    return sum;
}

llvm::Value* emit_stream_k_peer_fold(ir_builder& ir, const stream_k_peer& peer,
                                     const kernel::configuration& config, llvm::Value* workitem,
                                     const traversal& lane, llvm::Value* accumulator, llvm::BasicBlock* done,
                                     const static_stream_k_loop& loop, llvm::Value* workgroup) {
    const bool cross_tile = loop.cursor != nullptr;
    const bool wave32 = lane.instruction == matrix_instruction::wmma_32;
    const auto* wmma_output = wave32 ? &lane : nullptr;
    auto* producer = region(ir, "stream.k.publish.partial");
    auto* wait = region(ir, "stream.k.wait.ready");
    auto* reduce = region(ir, "stream.k.reduce.partial");
    const auto agent = ir.getContext().getOrInsertSyncScopeID("agent");
    auto* leader = ir.CreateICmpEQ(workitem, ir.getInt32(0));
    auto* one = ir.getInt32(1);
    // With two tiles in this fixed partition the middle rank changes roles at the boundary.
    auto* is_producer = cross_tile ? ir.CreateICmpNE(loop.begin_block, ir.getInt32(0))
        : peer.parts == 2 ? ir.CreateICmpEQ(lane.split_index, one)
                          : ir.CreateICmpNE(lane.split_index, ir.getInt32(0));
    ir.CreateCondBr(is_producer, producer, wait);
    const auto plane_values = config.macro_tile[0] * config.macro_tile[1];
    // The first two protocol pointers already identify producer rank one.
    const auto workspace_slot = [&](llvm::Value* index) {
        auto* offset = ir.CreateMul(index, ir.getInt32(plane_values));
        return ir.CreateGEP(ir.getFloatTy(), peer.workspace, offset);
    };
    const auto flag_slot = [&](llvm::Value* index) {
        return ir.CreateGEP(ir.getInt32Ty(), peer.ready, index);
    };
    const auto update_ready = [&](llvm::Value* flag, std::uint32_t value, llvm::BasicBlock* next) {
        auto* update = region(ir, value ? "stream.k.publish.ready" : "stream.k.clear.ready");
        ir.CreateCondBr(leader, update, next);
        ir.SetInsertPoint(update);
        auto* store = ir.CreateAlignedStore(ir.getInt32(value), flag, llvm::Align(4));
        store->setAtomic(llvm::AtomicOrdering::Release, agent);
        ir.CreateBr(next);
        ir.SetInsertPoint(next);
    };
    ir.SetInsertPoint(producer);
    auto* destination = peer.workspace;
    auto* flag = peer.ready;
    if (peer.parts > 2) {
        auto* index = ir.CreateSub(cross_tile ? workgroup : lane.split_index, one);
        destination = workspace_slot(index);
        flag = flag_slot(index);
    }
    emit_stream_k_peer_workspace(ir, destination, workitem, accumulator, config,
                                  peer_workspace_operation::publish, wmma_output);
    ir.CreateFence(llvm::AtomicOrdering::Release, agent);
    emit_workgroup_barrier(ir);
    update_ready(flag, 1, done);

    // The owner consumes producer ranks in schedule order, regardless of arrival order.
    const auto peers = cross_tile ? 1u : peer.parts - 1;
    for (unsigned index = 0; index < peers; ++index) {
        ir.SetInsertPoint(wait);
        // In the two-tile case each owner consumes the immediately following rank.
        auto* offset = cross_tile ? workgroup : ir.getInt32(index);
        flag = index == 0 && !cross_tile ? peer.ready : flag_slot(offset);
        auto* ready = ir.CreateAlignedLoad(ir.getInt32Ty(), flag, llvm::Align(4));
        ready->setAtomic(llvm::AtomicOrdering::Acquire, agent);
        auto* seen = ir.CreateICmpEQ(ready, one);
        auto* mask = wave32 ? ir.getInt32Ty() : ir.getInt64Ty();
        auto* wave_ready = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_ballot, {mask}, {seen});
        ir.CreateCondBr(ir.CreateICmpEQ(wave_ready, llvm::ConstantInt::getAllOnesValue(mask)), reduce, wait);

        ir.SetInsertPoint(reduce);
        auto* source = index == 0 && !cross_tile ? peer.workspace : workspace_slot(offset);
        accumulator = emit_stream_k_peer_workspace(ir, source, workitem, accumulator, config,
                                                     peer_workspace_operation::add, wmma_output);
        emit_workgroup_barrier(ir);
        if (index + 1 == peers) {
            update_ready(flag, 0, region(ir, "stream.k.final.output"));
        } else {
            wait = region(ir, "stream.k.wait.ready");
            reduce = region(ir, "stream.k.reduce.partial");
            update_ready(flag, 0, wait);
        }
    }
    return accumulator;
}

gemm_launch emit_stream_k_whole_tile(ir_builder& ir, const kernel::configuration& config,
                                    llvm::Value* kernarg, llvm::Function* entry, llvm::Value* workgroup,
                                    llvm::Value* workitem, llvm::BasicBlock* done,
                                    llvm::Function* tile_count, matrix_instruction instruction,
                                    stream_k_loop& loop) {
    const bool persistent = config.schedule == kernel::tile_schedule::stream_k_persistent;
    auto* one = ir.getInt32(1);
    const auto match = [&](llvm::Value* value, llvm::Value* expected) {
        return ir.CreateICmpEQ(value, expected);
    };
    const auto word = [&](app::stream_k_word field) {
        const auto slot = app::stream_k_slot(field);
        auto* address = ir.CreateGEP(ir.getInt8Ty(), kernarg, ir.getInt32(slot.offset));
        return ir.CreateAlignedLoad(ir.getInt32Ty(), address, llvm::Align(4), slot.argument.name);
    };
    const auto round_up = [&](llvm::Value* extent, unsigned tile) {
        auto* wide = ir.CreateZExt(extent, ir.getInt64Ty());
        return ir.CreateUDiv(ir.CreateAdd(wide, ir.getInt64(tile - 1)), ir.getInt64(tile));
    };
    auto args = load_arguments(ir, config.launch_layout, kernarg, entry->getArg(0), one);
    constexpr auto flags_slot = app::stream_k_launch_argument_layout.slots[app::stream_k_flags_index];
    auto* flags_ptr = ir.CreateGEP(ir.getInt8Ty(), kernarg, ir.getInt32(flags_slot.offset));
    auto* synchronizer = ir.CreateAlignedLoad(ir.getPtrTy(1), flags_ptr, llvm::Align(8));
    auto* grid = word(app::stream_k_word::grid);
    auto* flags = word(app::stream_k_word::shift);
    auto* iterations = ir.CreateSelect(match(args.size.k, ir.getInt32(0)), one,
        ir.CreateTrunc(round_up(args.size.k, config.depth_u), ir.getInt32Ty()));
    auto* planes = ir.CreateMul(round_up(args.size.m, config.macro_tile[0]),
                                round_up(args.size.n, config.macro_tile[1]));
    auto* tiles = ir.CreateMul(planes, ir.CreateZExt(args.size.batches, ir.getInt64Ty()));
    auto* grid64 = ir.CreateZExt(grid, ir.getInt64Ty());
    auto* in_range = ir.CreateICmpULE(planes, ir.getInt64(0xffffffffu));
    auto* flat_range = ir.CreateMul(persistent ? tiles : grid64,
                                   ir.CreateZExt(iterations, ir.getInt64Ty()));
    auto* valid = ir.CreateAnd(in_range, ir.CreateICmpULE(flat_range, ir.getInt64(0xffffffffu)));
    const auto mode = persistent ? stream_k::uniform_order : 0u;
    llvm::Value* stream_tiles = grid;
    llvm::Value* per_workgroup = iterations;
    if (persistent)
        stream_tiles = per_workgroup = ir.getInt32(0);
    for (auto* condition : {
             match(entry->getArg(0), one), match(entry->getArg(1), ir.getInt32(0)),
             match(entry->getArg(2), ir.getInt32(0)), match(entry->getArg(3), grid),
             ir.CreateIsNotNull(synchronizer),
             match(ir.CreateAnd(flags, ir.getInt32(~(stream_k::magic_add | stream_k::shift_mask))), ir.getInt32(mode)),
             match(word(app::stream_k_word::tiles), stream_tiles),
             persistent ? ir.CreateICmpULT(grid64, tiles) : match(tiles, grid64),
             match(word(app::stream_k_word::iterations), iterations),
             match(word(app::stream_k_word::iterations_per_wg), per_workgroup),
             ir.CreateICmpULT(workgroup, grid), launch_valid(ir, args),
         })
        valid = ir.CreateAnd(valid, condition);
    if (persistent)
        valid = ir.CreateAnd(valid, ir.CreateICmpULE(tiles, ir.getInt64(0xffffffffu)));
    auto* dispatch = ir.GetInsertBlock();
    auto* initial_tile = persistent ? ir.CreateZExt(workgroup, ir.getInt64Ty()) : nullptr;
    auto* checked = region(ir, "stream.k.whole.tile");
    ir.CreateCondBr(valid, checked, done);
    ir.SetInsertPoint(checked);
    auto* tile = workgroup;
    if (persistent) {
        auto* cursor = ir.CreatePHI(ir.getInt64Ty(), 2, "stream.k.tile");
        cursor->addIncoming(initial_tile, dispatch);
        loop = {cursor, grid64, tiles, checked};
        tile = ir.CreateTrunc(cursor, ir.getInt32Ty());
    }
    const auto lane = emit_traversal(ir, config, tile, workitem,
        args.size.m, args.size.n, one, ir.getInt32(0), tile_count, instruction);
    args.size.k = emit_effective_k(ir, args.size.k, args.output.alpha);
    return {{args, tile, {}, nullptr}, lane};
}

}

void use_device_alpha(ir_builder& ir, output_parameters& params, llvm::Value* device_alpha, llvm::BasicBlock* done) {
    auto* begin = ir.GetInsertBlock();
    auto* check = region(ir, "alpha.device.check");
    auto* load = region(ir, "alpha.device.load");
    auto* join = region(ir, "alpha.join");
    ir.CreateCondBr(device_alpha, check, join);
    ir.SetInsertPoint(check);
    ir.CreateCondBr(ir.CreateIsNotNull(params.scale), load, done);
    ir.SetInsertPoint(load);
    auto* scalar = ir.CreateAlignedLoad(ir.getFloatTy(), params.scale, llvm::Align(4), "alpha.device");
    ir.CreateBr(join);
    ir.SetInsertPoint(join);
    auto* alpha = ir.CreatePHI(ir.getFloatTy(), 2);
    alpha->addIncoming(params.alpha, begin);
    alpha->addIncoming(scalar, load);
    auto* vector_scale = ir.CreatePHI(params.scale->getType(), 2);
    vector_scale->addIncoming(params.scale, begin);
    vector_scale->addIncoming(llvm::Constant::getNullValue(params.scale->getType()), load);
    params.alpha = alpha;
    params.scale = vector_scale;
}

gemm_launch emit_launch(ir_builder& ir, const kernel::configuration& config,
                        llvm::Value* kernarg, llvm::Value* header, llvm::Value* packed_gsu,
                        llvm::Value* packed_wgm, llvm::Value* num_workgroups,
                        llvm::Value* workgroup, llvm::Value* workitem, llvm::BasicBlock* done,
                        llvm::Function* tile_count, const launch_routes& routes, matrix_instruction instruction,
                        llvm::Value* device_alpha) {
    if (config.launch == kernel::launch_restriction::grouped_single_split) {
        auto* supported = region(ir, "launch.grouped.single.split");
        auto* launch_type = ir.CreateLShr(header, ir.getInt32(launch_route_shift));
        auto* packed = ir.CreateICmpEQ(launch_type, ir.getInt32(static_cast<unsigned>(launch_route::packed)));
        auto* external = ir.CreateICmpEQ(launch_type, ir.getInt32(static_cast<unsigned>(launch_route::external)));
        auto* count = ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask));
        auto* supported_split = ir.CreateICmpEQ(count, ir.getInt32(1));
        ir.CreateCondBr(ir.CreateAnd(ir.CreateOr(packed, external), supported_split), supported, done);
        ir.SetInsertPoint(supported);
    }
    if (device_alpha && config.launch != kernel::launch_restriction::grouped_single_split) {
        auto* supported = region(ir, "launch.device.alpha.supported");
        auto* launch_type = ir.CreateLShr(header, ir.getInt32(launch_route_shift));
        auto* ordinary = ir.CreateICmpEQ(launch_type, ir.getInt32(static_cast<unsigned>(launch_route::ordinary)));
        auto* count = ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask));
        auto* ordinary_single = ir.CreateAnd(ordinary, ir.CreateICmpEQ(count, ir.getInt32(1)));
        ir.CreateCondBr(ir.CreateOr(ir.CreateNot(device_alpha), ordinary_single), supported, done);
        ir.SetInsertPoint(supported);
    }
    if (config.cd != kernel::cd_format::f32) {
        auto* single_split = region(ir, "launch.cd.direct");
        auto* split_count = ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask));
        auto* supported_split = ir.CreateICmpEQ(split_count, ir.getInt32(1));
        if (config.narrow_split_workspace) {
            auto* ordinary_route = ir.CreateICmpEQ(ir.CreateLShr(header, ir.getInt32(launch_route_shift)),
                ir.getInt32(static_cast<unsigned>(launch_route::ordinary)));
            auto* workspace_split = ir.CreateICmpEQ(split_count,
                ir.getInt32(static_cast<unsigned>(config.narrow_split_workspace->planes)));
            auto* workspace_route = ir.CreateAnd(ordinary_route, workspace_split);
            if (config.narrow_split_workspace->planes == kernel::split_workspace_planes::four) {
                const auto round_robin = k0_gsu_encoding.round_robin_workgroups;
                const auto schedule_bits = round_robin | k0_gsu_encoding.coalesced_k;
                const auto expected_order = config.narrow_split_workspace->order == kernel::split_workgroup_order::round_robin
                    ? round_robin : 0u;
                auto* schedule = ir.CreateAnd(packed_gsu, ir.getInt32(schedule_bits));
                supported_split = ir.CreateAnd(workspace_route, ir.CreateICmpEQ(schedule, ir.getInt32(expected_order)));
            } else {
                supported_split = ir.CreateOr(supported_split, workspace_route);
            }
        }
        ir.CreateCondBr(supported_split, single_split, done);
        ir.SetInsertPoint(single_split);
    }
    auto* logical = emit_xcc_workgroup(ir, workgroup, packed_wgm, num_workgroups);
    auto route = route_arguments(ir, config, kernarg, header, packed_gsu, logical, done, routes);
    auto& args = route.values;
    auto* mapping = region(ir, "mapping");
    ir.CreateCondBr(launch_valid(ir, args), mapping, done);

    ir.SetInsertPoint(mapping);
    const auto lane = emit_traversal(ir, config, route.local_workgroup, workitem,
                                    args.size.m, args.size.n, packed_gsu, packed_wgm, tile_count, instruction);
    auto* gemm = region(ir, "gemm");
    ir.CreateCondBr(ir.CreateICmpULT(lane.batch, args.size.batches), gemm, done);
    ir.SetInsertPoint(gemm);
    if (device_alpha)
        use_device_alpha(ir, args.output, device_alpha, done);
    args.size.k = emit_effective_k(ir, args.size.k, args.output.alpha);
    return {route, lane};
}

std::array<matrix_view, 2> emit_launch_operands(ir_builder& ir, const gemm_launch& launch,
                                               kernel::operand_layout storage) {
    const auto& [route, lane] = launch;
    const auto& args = route.values;
    auto* used = ir.CreateICmpNE(args.size.k, ir.getInt32(0));
    return {batch_base(ir, args.a, operand_memory_type(ir, storage.encodings[0]), lane.batch,
                       route.pointer_array, route.batch_offsets[0], used),
            batch_base(ir, args.b, operand_memory_type(ir, storage.encodings[1]), lane.batch,
                       route.pointer_array, route.batch_offsets[1], used)};
}

void emit_launch_output(ir_builder& ir, const gemm_launch& launch, llvm::Value* accumulator,
                        const kernel::configuration& config) {
    const auto& [route, lane] = launch;
    const auto& args = route.values;
    llvm::Type* cd_type = ir.getFloatTy();
    switch (config.cd) {
    case kernel::cd_format::f32: break;
    case kernel::cd_format::f16: cd_type = ir.getHalfTy(); break;
    case kernel::cd_format::bf16: cd_type = ir.getBFloatTy(); break;
    }
    const bool static_parallel = config.schedule == kernel::tile_schedule::stream_k_static_parallel;
    auto* workspace = config.cd == kernel::cd_format::f32 || config.narrow_split_workspace || static_parallel
        ? region(ir, "output.workspace") : nullptr;
    auto* direct = region(ir, "output.direct");
    auto* done = region(ir, "output.finish");
    const auto fragment_value = [&](unsigned i) {
        const unsigned width = accumulator_width(lane.instruction);
        return accumulator_fragment(ir, accumulator, i, width);
    };
    if (workspace) {
        ir.CreateCondBr(ir.CreateICmpUGT(lane.split_count, ir.getInt32(1)), workspace, direct);
        ir.SetInsertPoint(workspace);
        const auto workspace_d = batch_base(ir, args.d, ir.getFloatTy(), lane.batch);
        for (unsigned i = 0; i < lane.wave_fragments.size(); ++i) {
            const auto output_lane = output_fragment(ir, lane, i);
            emit_workspace_output(ir, args.size, output_lane, args.c, workspace_d, lane.split_index, fragment_value(i));
        }
        ir.CreateBr(done);
    } else {
        ir.CreateBr(direct);
    }

    ir.SetInsertPoint(direct);
    const auto c = batch_base(ir, args.c, cd_type, lane.batch,
                              route.pointer_array, route.batch_offsets[2],
                              output_reads_c(ir, args.output.beta));
    const auto d = batch_base(ir, args.d, cd_type, lane.batch,
                              route.pointer_array, route.batch_offsets[3]);
    auto output_origin = lane;
    if (lane.output_rows_contiguous()) {
        // Use the physical WMMA row axis for the contiguous GEMM index.
        output_origin.row = ir.CreateAdd(ir.CreateAnd(lane.row, ir.getInt32(~(matrix_fragment_columns - 1u))), lane.k_lane);
        output_origin.output_column = lane.operand_column;
        auto* complete_m = ir.CreateUDiv(args.size.m, ir.getInt32(config.macro_tile[0]));
        auto* complete_n = ir.CreateUDiv(args.size.n, ir.getInt32(config.macro_tile[1]));
        auto* full_tile = ir.CreateAnd(ir.CreateICmpULT(lane.tile_x, complete_m),
                                      ir.CreateICmpULT(lane.tile_y, complete_n));
        auto* use_wide = ir.CreateAnd(full_tile, aligned_simple_fp32_output(ir, c, d, args.output));
        auto* wide = region(ir, "output.full.vector");
        auto* fallback = region(ir, "output.partial.scalar");
        ir.CreateCondBr(use_wide, wide, fallback);
        ir.SetInsertPoint(wide);
        for (unsigned i = 0; i < lane.wave_fragments.size(); ++i)
            emit_aligned_fp32_rows(ir, output_fragment(ir, output_origin, i), c, d, args.output, fragment_value(i));
        ir.CreateBr(done);
        ir.SetInsertPoint(fallback);
    }
    for (unsigned i = 0; i < lane.wave_fragments.size(); ++i) {
        const auto output_lane = output_fragment(ir, output_origin, i);
        emit_output(ir, args.size, output_lane, c, d, args.output, fragment_value(i),
                    cd_type, config.enable_bf16_bias, config.output_loop);
    }
    ir.CreateBr(done);
    ir.SetInsertPoint(done);
}

static void build_kernel(llvm::Module& module, std::string_view symbol,
                         const kernel::configuration& config, llvm::Function* tile_count,
                         kernel::configuration_id id, kernel::target processor, grouped_tensor_dma tensor_dma,
                         kernarg_abi abi = kernarg_abi::standalone_v3) {
    auto* entry = create_entry(module, symbol, config, processor);
    auto& context = module.getContext();
    auto* done = llvm::BasicBlock::Create(context, "done", entry);
    ir_builder ir(llvm::BasicBlock::Create(context, "entry", entry, done));
    constexpr llvm::ArrayRef<llvm::Type*> types;
    auto* kernarg = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_kernarg_segment_ptr, types, {});
    auto* workgroup = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workgroup_id_x, types, {});
    auto* workitem = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workitem_id_x, types, {});
    auto* group_y = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workgroup_id_y, types, {});
    auto* group_z = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workgroup_id_z, types, {});
    auto* flattened = region(ir, "launch.flattened");
    ir.CreateCondBr(ir.CreateICmpEQ(ir.CreateOr(group_y, group_z), ir.getInt32(0)), flattened, done);
    ir.SetInsertPoint(flattened);
    llvm::Value* packed_gsu = entry->getArg(1);
    llvm::Value* device_alpha = nullptr;
    if (config.epilogue == kernel::epilogue_fields::device_alpha) {
        constexpr unsigned device_alpha_bit = 1u << 11;
        device_alpha = ir.CreateICmpNE(ir.CreateAnd(packed_gsu, ir.getInt32(device_alpha_bit)), ir.getInt32(0));
        packed_gsu = ir.CreateAnd(packed_gsu, ir.getInt32(~device_alpha_bit));
    }
    const bool stream_k_launch = config.schedule != kernel::tile_schedule::ordinary;
    const bool static_parallel = config.schedule == kernel::tile_schedule::stream_k_static_parallel;
    const bool static_partials = config.schedule == kernel::tile_schedule::stream_k_tree_pair ||
                                 config.schedule == kernel::tile_schedule::stream_k_static_partials;
    const bool dynamic_pair = config.schedule == kernel::tile_schedule::stream_k_dynamic_pair
        || config.schedule == kernel::tile_schedule::stream_k_dynamic_split;
    const bool dynamic_mixed = config.schedule == kernel::tile_schedule::stream_k_dynamic_mixed;
    const bool dynamic_queue = dynamic_pair || dynamic_mixed || config.schedule == kernel::tile_schedule::stream_k_dynamic;
    if (static_partials || static_parallel) {
        const auto splits = static_parallel ? config.static_stream_k.splits_per_tile()
                                            : config.static_stream_k.workgroups;
        packed_gsu = ir.getInt32(splits | k0_gsu_encoding.coalesced_k);
    }
    else if (stream_k_launch)
        packed_gsu = ir.getInt32(dynamic_pair ? stream_k_pair_gsu : 1);
    const auto instruction = matrix_instruction_for(processor, config.mfma[2]);
    const bool wave32 = uses_wave32(instruction);
    const bool is_k1 = id == kernel::configuration_id::k1;
    const bool ordinary_tensor_dma = id == kernel::configuration_id::k0 && tensor_dma != grouped_tensor_dma::off;
    if (ordinary_tensor_dma) {
        auto* strided = region(ir, "launch.tensor.dma.strided.single.split");
        auto* route = ir.CreateLShr(entry->getArg(0), ir.getInt32(launch_route_shift));
        auto* ordinary = ir.CreateICmpEQ(route, ir.getInt32(static_cast<unsigned>(launch_route::ordinary)));
        auto* split = ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask));
        auto* one_split = ir.CreateICmpEQ(split, ir.getInt32(1));
        ir.CreateCondBr(ir.CreateAnd(ordinary, one_split), strided, done);
        ir.SetInsertPoint(strided);
    }
    auto routes = is_k1 ? k1_routes : k0_routes;
    routes.compact_grouped = is_k1 && config.epilogue == kernel::epilogue_fields::alpha_beta;
    routes.abi = abi;
#ifdef TL_LLVM_K1_64BIT_TILE_ROUNDING
    routes.round_extents_in_64_bits = is_k1;
#endif
    stream_k_loop persistent_tiles;
    stream_k_peer peer{};
    static_stream_k_loop static_tiles;
    stream_k_queue queue;
    auto launch = dynamic_queue
        ? emit_stream_k_dynamic(ir, config, kernarg, entry, workgroup, workitem, done, tile_count, instruction, queue)
        : static_partials || static_parallel
        ? emit_stream_k_static_partials(ir, config, kernarg, entry, workgroup, workitem, done,
                                        tile_count, instruction, peer, static_tiles)
        : stream_k_launch
        ? emit_stream_k_whole_tile(ir, config, kernarg, entry, workgroup, workitem, done, tile_count, instruction, persistent_tiles)
        : emit_launch(ir, config, kernarg, entry->getArg(0), packed_gsu,
                                    entry->getArg(2), entry->getArg(3), workgroup, workitem, done,
                                    tile_count, routes, instruction, device_alpha);
    const auto& size = launch.route.values.size;
    const auto [a, b] = emit_launch_operands(ir, launch, config.operands);
    auto* stagger = ir.CreateLShr(packed_gsu, ir.getInt32(16), "launch.stagger");
    auto staging_config = config;
    if (config.lds_staging)
        staging_config.depth_u = config.lds_staging->block_depth;
    // Queue indices use the launch packet's DepthU. The reduction can stage smaller contiguous blocks.
    const auto staging_block = [&](llvm::Value* block) {
        if (!config.lds_staging)
            return block;
        return ir.CreateMul(block, ir.getInt32(config.depth_u / staging_config.depth_u));
    };
    auto* begin_block = queue.begin_block ? queue.begin_block : static_tiles.begin_block;
    auto* end_block = queue.begin_block ? queue.end_block : static_tiles.end_block;
    const auto split = begin_block
        ? emit_contiguous_k_range(ir, staging_config, size.k, staging_block(begin_block), staging_block(end_block))
        : emit_split_plan(ir, config, launch.lane, size.k, packed_gsu, stagger);
#ifdef TL_ENABLE_LLVM_LDS_PILOT
    const auto intervals = is_k1 ? app::k1_lds_padding_intervals : ordinary_lds_padding_intervals;
    auto padding = ordinary_lds_padding_bytes;
#ifdef TL_LLVM_K0_COMPACT_LDS
    if (id == kernel::configuration_id::k0)
        padding = {0, 0};
#endif
    if (config.lds_a_padding_bytes)
        padding[0] = *config.lds_a_padding_bytes;
    if (config.lds_b_padding_bytes)
        padding[1] = *config.lds_b_padding_bytes;
    const bool stream_k_split4 = config.schedule == kernel::tile_schedule::stream_k_dynamic_split
        && config.stream_k_parts == kernel::stream_k_part_count::four;
    const bool stream_k_wide128 = stream_k_split4 && config.operand_copy == kernel::lds_operand_copy::register_128;
    const bool stream_k_prefetch2 = stream_k_split4 && config.lds_staging && config.lds_staging->banks == 2;
    const bool k1_register128 = is_k1 && kernel::register_128_copy(config.operand_copy);
    const bool k1_register128_a_only = k1_register128 &&
        (config.operand_copy == kernel::lds_operand_copy::register_128_a ||
         (processor == kernel::target::gfx90a && config.operand_copy == kernel::lds_operand_copy::register_128));
    if (config.operand_copy != kernel::lds_operand_copy::ordinary
        && !kernel::lds_store_64(config.operand_copy)
        && !stream_k_wide128 && !k1_register128)
        padding = {0, 0};
    const auto prefetch = config.prefetch_global_read.value_or(
        is_k1 ? app::k1_prefetch : kernel::global_read_prefetch::next_block);
    const auto banks = config.lds_staging ? config.lds_staging->banks :
        kernel::direct_lds_copy(config.operand_copy) ? static_cast<unsigned>(prefetch) + 1 : 2;
    auto layout = make_ordinary_lds_layout(staging_config, intervals, padding, banks);
    constexpr unsigned gfx942_lds_capacity = 65536;
    if (processor == kernel::target::gfx942 && !is_k1 && config.depth_u > 32 &&
        layout.allocated_bytes > gfx942_lds_capacity)
        layout = make_ordinary_lds_layout(staging_config, intervals, {0, 0}, banks);
    if (processor == kernel::target::gfx942 && layout.allocated_bytes > gfx942_lds_capacity)
        throw std::invalid_argument("gfx942 LDS staging exceeds 64 KiB");
    const bool bf16_mfma32 = config.mfma[2] == 32 && config.ab == kernel::ab_format::bf16;
    const auto staging = k1_register128_a_only
        ? staging_mode::wide_a
        : k1_register128 && config.operand_copy == kernel::lds_operand_copy::register_128_b
        ? staging_mode::wide_b
        : stream_k_wide128 || k1_register128 ? staging_mode::wide
        : id == kernel::configuration_id::k0 && config.depth_u == 32
        && !bf16_mfma32 && config.wave_fragments.fits(4) && config.operands == kernel::operand_layout{}
        ? staging_mode::TL_LLVM_K0_STAGING_MODE : staging_mode::scalar;
#ifdef TL_LLVM_K0_EARLY_LDS_PUBLISH
    const bool early_publish = processor == kernel::target::gfx90a
        && id == kernel::configuration_id::k0 && staging == staging_mode::wide
        && prefetch == kernel::global_read_prefetch::two_blocks_ahead;
#ifdef TL_LLVM_K0_ALTERNATE_LOAD_REGISTERS
    constexpr auto experimental_publication = lds_publication::alternating;
#else
    constexpr auto experimental_publication = lds_publication::early;
#endif
    const auto publication = stream_k_prefetch2 ? lds_publication::early
        : early_publish ? experimental_publication : lds_publication::normal;
#else
    const auto publication = stream_k_prefetch2 ? lds_publication::early : lds_publication::normal;
#endif
    auto tail_staging = config.tail_staging;
    if (processor == kernel::target::gfx90a && id == kernel::configuration_id::k0
        && tail_staging == kernel::lds_tail_staging::separate
        && staging != staging_mode::wide)
        throw std::invalid_argument("The separate gfx90a K0 tail requires both-wide staging");
#ifdef TL_LLVM_K0_WIDE_K_TAIL
    if (processor == kernel::target::gfx90a && id == kernel::configuration_id::k0
        && staging == staging_mode::wide && prefetch == kernel::global_read_prefetch::next_block
        && tail_staging == kernel::lds_tail_staging::scalar)
        tail_staging = kernel::lds_tail_staging::guarded;
#endif
    wmma_staging wave32_staging;
    wave32_staging.operands = config.operands;
    const bool wave32_prefetch = instruction == matrix_instruction::wmma_32
        && config.prefetch_global_read && prefetch != kernel::global_read_prefetch::none;
    if (instruction == matrix_instruction::wmma_32 && config.operands == kernel::operand_layout{}) {
        const auto operands = is_k1 && wave32_prefetch ? staging_mode::TL_LLVM_GFX1250_K1_STAGING_MODE : staging;
#ifdef TL_LLVM_GFX1250_K0_TRANSPOSE_B
        const bool direct_k0_b = id == kernel::configuration_id::k0 && config.depth_u == 32;
#else
        constexpr bool direct_k0_b = false;
#endif
#ifdef TL_LLVM_GFX1250_K0_LDS_TRANSPOSE_B
        const bool lds_k0_b = id == kernel::configuration_id::k0 && config.depth_u == 32;
#else
        constexpr bool lds_k0_b = false;
#endif
        const bool global_b = operands == staging_mode::wide_transpose || direct_k0_b;
        const bool lds_b = operands == staging_mode::wide_lds_transpose || lds_k0_b;
        const auto b_read = global_b ? b_tile_read::global_transpose :
            lds_b ? b_tile_read::lds_transpose : b_tile_read::scalar;
        wave32_staging.wide_a = operands == staging_mode::wide || operands == staging_mode::wide_a || global_b || lds_b;
        wave32_staging.a_rows = config.macro_tile[0];
        if (operands == staging_mode::wide_b || operands == staging_mode::wide || global_b || lds_b) {
            wave32_staging.b = create_wmma_b_tile(ir, config.macro_tile[1], config.max_workgroup_size, b_read);
            wave32_staging.workitem = workitem;
        }
    }
    if (tensor_dma != grouped_tensor_dma::off) {
        constexpr auto reduction = kernel::contiguous_axis::reduction;
        const bool b_contiguous_k = config.operands == kernel::operand_layout{reduction, reduction};
        const bool overlap = tensor_dma == grouped_tensor_dma::ab_depth_overlap;
        const bool clip_spatial = tensor_dma == grouped_tensor_dma::ab_depth_loop_clipped_spatial;
        const bool clip_k = tensor_dma == grouped_tensor_dma::ab_depth_loop_clipped_k || clip_spatial;
        const bool single_bank_depth_loop = tensor_dma == grouped_tensor_dma::ab_depth_loop || clip_k;
        const bool depth_loop = overlap || single_bank_depth_loop;
        const bool host_alpha = config.epilogue == kernel::epilogue_fields::scale_bias_activation;
        const bool fp32_output = config.cd == kernel::cd_format::f32;
        const bool kn_hss = fp32_output && config.operands == kernel::operand_layout{} && host_alpha;
        const bool kk_hss = fp32_output && depth_loop && b_contiguous_k
            && config.epilogue == kernel::epilogue_fields::device_alpha;
        const bool fp16_output = config.cd == kernel::cd_format::f16;
        const bool host_alpha_depth_loop = single_bank_depth_loop && host_alpha;
        const bool kn_hhs = fp16_output && host_alpha_depth_loop && config.operands == kernel::operand_layout{};
        const bool k_contiguous_hhs = kn_hhs || (fp16_output && host_alpha_depth_loop && b_contiguous_k);
        const bool m_contiguous_a = (fp32_output || fp16_output) && host_alpha_depth_loop
            && config.operands.a == kernel::contiguous_axis::free;
        const bool full_depth_row0 = (kn_hss || kk_hss || k_contiguous_hhs || m_contiguous_a) && single_bank_depth_loop
            && config.depth_u == 128 && config.macro_tile == std::array{256u, 128u};
        const bool gridbased_row1 = config.depth_u == 256 && config.macro_tile == std::array{32u, 32u}
            && (kn_hss || kk_hss || k_contiguous_hhs || m_contiguous_a);
        const bool clipped_request = (gridbased_row1 || full_depth_row0) && single_bank_depth_loop;
        const bool grouped_request = is_k1 && config.launch == kernel::launch_restriction::grouped_single_split
            && (gridbased_row1 || full_depth_row0) && (!clip_k || clipped_request);
        constexpr auto free_axis = kernel::contiguous_axis::free;
        const bool mn_hss = fp32_output && host_alpha
            && config.operands == kernel::operand_layout{free_axis, free_axis};
        const bool ordinary_request = ordinary_tensor_dma && (kn_hss || mn_hss)
            && tensor_dma == grouped_tensor_dma::ab_depth_loop && !stream_k_launch
            && config.launch == kernel::launch_restriction::unrestricted
            && config.depth_u == 64 && config.macro_tile == std::array{256u, 128u}
            && config.wave_fragments == kernel::fragment_grid{8, 4};
        if (processor != kernel::target::gfx1250 || !wave32_prefetch
            || prefetch != kernel::global_read_prefetch::two_blocks_ahead
            || config.max_workgroup_size != 128 || config.ab != kernel::ab_format::f16
            || (!grouped_request && !ordinary_request) || wave32_staging.wide_a || wave32_staging.b.active())
            throw std::invalid_argument("Tensor DMA requires a supported scalar-staging gfx1250 request");

        const auto panel_k = tensor_dma == grouped_tensor_dma::b_step ? reduction_width(instruction) : config.depth_u;
        const bool pair = depth_loop || tensor_dma == grouped_tensor_dma::ab_depth;
        const unsigned bank_count = overlap ? 2 : 1;
        const bool row0_direct_b = full_depth_row0 && config.operands.b == kernel::contiguous_axis::reduction;
        const auto b_read = (b_contiguous_k || row0_direct_b) ? b_tile_read::scalar : b_tile_read::lds_transpose;
        wave32_staging.b = create_wmma_b_tile(ir, config.macro_tile[1], config.max_workgroup_size,
                                             b_read, panel_k, bank_count, pair ? config.macro_tile[0] : 0);
        wave32_staging.workitem = workitem;
        wave32_staging.a_rows = config.macro_tile[0];
        wave32_staging.tensor_b_depth = config.depth_u;
        wave32_staging.tensor_b_panel_k = panel_k;
        wave32_staging.tensor_clip_k = clip_k;
        wave32_staging.tensor_clip_spatial = clip_spatial;
        if (depth_loop)
            wave32_staging.tensor_schedule = overlap ? tensor_depth_schedule::two_banks : tensor_depth_schedule::one_bank;
        if (pair)
            wave32_staging.tensor_a_storage = ir.CreateGEP(ir.getHalfTy(), wave32_staging.b.panel.storage,
                ir.getInt64(std::uint64_t{config.macro_tile[1]} * panel_k));
    }
    llvm::Value* acc;
    if (wave32_prefetch) {
#ifdef TL_LLVM_GFX1250_FULL_BLOCK_ADDRESSING
        const bool full_block_addressing = processor == kernel::target::gfx1250
            && id == kernel::configuration_id::k0 && config.schedule == kernel::tile_schedule::ordinary
            && config.macro_tile == std::array{32u, 32u}
            && prefetch == kernel::global_read_prefetch::two_blocks_ahead;
#else
        constexpr bool full_block_addressing = false;
#endif
        const bool full_depth_only = config.launch == kernel::launch_restriction::grouped_single_split
            && config.depth_u > split.matrix_k;
        wmma_tile a_panel;
#ifdef TL_LLVM_GFX1250_K1_COOPERATIVE_A
        if (is_k1 && full_depth_only && wave32_staging.b.read == b_tile_read::lds_transpose)
            a_panel = create_wmma_a_tile(ir, config.macro_tile[0], config.max_workgroup_size);
#endif
        acc = emit_wmma_prefetched_reduction(ir, size, launch.lane, a, b, split, wave32_staging,
                                             prefetch, full_block_addressing, full_depth_only, a_panel);
    } else if (wave32) {
        acc = emit_reduction(ir, size, launch.lane, a, b, &split, wave32_staging);
    } else {
        acc = emit_lds_reduction(ir, staging_config, processor, layout, size, launch.lane, a, b, split, workitem,
                                 prefetch, staging, publication, tail_staging);
    }
#else
    auto* acc = emit_reduction(ir, size, launch.lane, a, b, &split, {}, config.ab);
#endif
    auto* advance = static_tiles.cursor ? region(ir, "stream.k.static.advance") : done;
    if (static_partials && static_stream_k_needs_peers(config)) {
        llvm::BasicBlock *before = nullptr, *output = nullptr;
        const auto workers = config.static_stream_k.workgroups;
        const auto blocks = config.static_stream_k.blocks_per_tile;
        const auto steps = config.static_stream_k.tiles * blocks;
        const auto max_chunk = (steps + workers - 1) / workers;
        if (static_tiles.cursor && (max_chunk >= blocks || config.static_stream_k.strided_batches > 1)) {
            // An interval can include an entire tile. That tile's owner already
            // has the result and can reach the regular epilogue directly.
            before = ir.GetInsertBlock();
            auto* partial = region(ir, "stream.k.static.partial.tile");
            output = region(ir, "stream.k.static.output");
            auto* whole = ir.CreateAnd(ir.CreateICmpEQ(static_tiles.begin_block, ir.getInt32(0)),
                ir.CreateICmpEQ(static_tiles.end_block, ir.getInt32(blocks)));
            ir.CreateCondBr(whole, output, partial);
            ir.SetInsertPoint(partial);
        }
        auto* folded = emit_stream_k_peer_fold(ir, peer, config, workitem, launch.lane, acc, advance,
                                               static_tiles, workgroup);
        if (output) {
            auto* owner = ir.GetInsertBlock();
            ir.CreateBr(output);
            ir.SetInsertPoint(output);
            auto* completed = ir.CreatePHI(acc->getType(), 2, "stream.k.static.completed.tile");
            completed->addIncoming(acc, before);
            completed->addIncoming(folded, owner);
            acc = completed;
        } else {
            acc = folded;
        }
        launch.lane.split_count = ir.getInt32(1);
    } else if (dynamic_pair) {
        acc = emit_stream_k_dynamic_fold(ir, queue, config, workitem, launch.lane.split_index, acc);
        launch.lane.split_count = ir.getInt32(1);
    } else if (dynamic_mixed) {
        auto* whole = ir.GetInsertBlock();
        auto* partial = region(ir, "stream.k.mixed.partial");
        auto* output = region(ir, "stream.k.mixed.output");
        ir.CreateCondBr(queue.split_tile, partial, output);
        ir.SetInsertPoint(partial);
        auto* folded = emit_stream_k_dynamic_fold(ir, queue, config, workitem, launch.lane.split_index, acc);
        auto* last_arrival = ir.GetInsertBlock();
        ir.CreateBr(output);
        ir.SetInsertPoint(output);
        auto* sum = ir.CreatePHI(acc->getType(), 2, "stream.k.completed.tile");
        sum->addIncoming(acc, whole);
        sum->addIncoming(folded, last_arrival);
        acc = sum;
        launch.lane.split_count = ir.getInt32(1);
    }
    emit_launch_output(ir, launch, acc, config);
    if (static_tiles.cursor) {
        ir.CreateBr(advance);
        ir.SetInsertPoint(advance);
        emit_workgroup_barrier(ir, workgroup_memory::lds);
        ir.CreateCondBr(ir.CreateICmpULT(static_tiles.next_cursor, static_tiles.assigned_end), static_tiles.header, done);
        static_tiles.cursor->addIncoming(static_tiles.next_cursor, advance);
    } else if (queue.next) {
        emit_workgroup_barrier(ir, workgroup_memory::lds);
        ir.CreateBr(queue.next);
    } else if (persistent_tiles.tile) {
        auto* next = ir.CreateAdd(persistent_tiles.tile, persistent_tiles.grid, "stream.k.next.tile");
        auto* synchronize = region(ir, "stream.k.next.tile.synchronize");
        ir.CreateCondBr(ir.CreateICmpULT(next, persistent_tiles.count), synchronize, done);
        ir.SetInsertPoint(synchronize);
        emit_workgroup_barrier(ir, workgroup_memory::lds);
        ir.CreateBr(persistent_tiles.header);
        persistent_tiles.tile->addIncoming(next, synchronize);
    } else {
        ir.CreateBr(done);
    }

    ir.SetInsertPoint(done);
    ir.CreateRetVoid();
}

void build_kernel(llvm::Module& module, std::string_view symbol, const kernel::configuration& config,
                  llvm::Function* tile_count, kernel::configuration_id id, kernel::target processor) {
    build_kernel(module, symbol, config, tile_count, id, processor, grouped_tensor_dma::off);
}

namespace {

#ifndef TL_ENABLE_LLVM_LTO
void optimize(llvm::Module& module, llvm::TargetMachine& machine) {
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager scc;
    llvm::ModuleAnalysisManager modules;
    llvm::PassBuilder passes(&machine);
    passes.registerModuleAnalyses(modules);
    passes.registerCGSCCAnalyses(scc);
    passes.registerFunctionAnalyses(functions);
    passes.registerLoopAnalyses(loops);
    passes.crossRegisterProxies(loops, functions, scc, modules);
    passes.buildPerModuleDefaultPipeline(llvm::OptimizationLevel::O2).run(module, modules);
}
#endif

void configure_scheduler(llvm::Module&, llvm::Function& entry, kernel::llvm_scheduler scheduler) {
    switch (scheduler) {
    case kernel::llvm_scheduler::default_strategy:
        return;
    case kernel::llvm_scheduler::max_ilp:
        entry.addFnAttr("amdgpu-sched-strategy", "max-ilp");
        return;
    case kernel::llvm_scheduler::iterative_minreg:
        entry.addFnAttr("amdgpu-sched-strategy", "iterative-minreg");
        return;
    }
    throw std::invalid_argument("Unknown LLVM scheduler");
}

std::string emit_llvm_assembly(llvm::Module& module, llvm::TargetMachine& machine,
                               [[maybe_unused]] llvm::StringRef symbol, llvm::raw_ostream* optimized_ir) {
#ifdef TL_ENABLE_LLVM_LTO
    return compile_amdgpu_lto(module, machine, symbol, optimized_ir);
#else
    optimize(module, machine);
    if (optimized_ir)
        module.print(*optimized_ir, nullptr);
    return compile_amdgpu_assembly(module, machine);
#endif
}

}

const compilation_pipeline& default_pipeline() {
    static constexpr compilation_pipeline pipeline{make_amdgpu_machine, configure_scheduler, emit_llvm_assembly};
    return pipeline;
}

static kernel::generated generate_for_abi(kernel::target processor, kernel::configuration_id id,
                                          const kernel::configuration& request_config,
                                          llvm::raw_ostream* optimized_ir, kernel::llvm_scheduler scheduler,
                                          const compilation_pipeline& pipeline, grouped_tensor_dma tensor_dma,
                                          kernarg_abi abi) {
    const char* cpu;
    switch (processor) {
    case kernel::target::gfx90a: cpu = "gfx90a"; break;
    case kernel::target::gfx942: cpu = "gfx942"; break;
    case kernel::target::gfx1100: cpu = "gfx1100"; break;
    case kernel::target::gfx1200: cpu = "gfx1200"; break;
    case kernel::target::gfx1201: cpu = "gfx1201"; break;
    case kernel::target::gfx1250: cpu = "gfx1250"; break;
    case kernel::target::gfx950: cpu = "gfx950"; break;
    default: throw std::invalid_argument("unsupported LLVM processor");
    }
    auto config = request_config;
    const auto instruction = matrix_instruction_for(processor);
    if (uses_wave32(instruction))
        config.max_workgroup_size /= 2;
    if (instruction == matrix_instruction::wmma_32)
        config.mfma[2] = reduction_width(instruction);
    auto machine = pipeline.make_machine(cpu, llvm::CodeGenOptLevel::TL_LLVM_BACKEND_OPT);
    llvm::LLVMContext context;
    llvm::Module module("tensilelite.ordinary", context);
    module.setDataLayout(machine->createDataLayout());
    set_module_target(module, amdgpu_triple);
    const auto split_four_symbol = [&config](std::string name) {
        if (config.macro_tile != std::array{160u, 32u})
            name += "_" + std::to_string(config.macro_tile[0]) + "x" + std::to_string(config.macro_tile[1]);
        if (config.cd == kernel::cd_format::bf16)
            name += "_bbs";
        else if (config.ab == kernel::ab_format::bf16)
            name += "_bf16";
        if (config.cd == kernel::cd_format::f16)
            name += "_hhs";
        if (config.operands.a == kernel::contiguous_axis::free)
            name += "_a_free";
        if (config.operands.b == kernel::contiguous_axis::reduction)
            name += "_b_k";
        return name;
    };
    std::string symbol;
    switch (id) {
    case kernel::configuration_id::k0:
        switch (config.schedule) {
        case kernel::tile_schedule::ordinary: symbol = k0::kernel_symbol; break;
        case kernel::tile_schedule::stream_k_static: symbol = "tensilelite_stream_k5_static"; break;
        case kernel::tile_schedule::stream_k_persistent: symbol = "tensilelite_stream_k5_persistent"; break;
        case kernel::tile_schedule::stream_k_tree_pair:
            if (processor != kernel::target::gfx1250)
                symbol = "tensilelite_stream_k5_tree_pair";
            else if (config.static_stream_k.workspace == kernel::wmma_workspace_layout::component_planes)
                symbol = "tensilelite_stream_k_static_wmma_pair_kk";
            else
                symbol = "tensilelite_stream_k_static_wmma_pair";
            break;
        case kernel::tile_schedule::stream_k_static_partials: {
            const bool has_tail = config.static_stream_k.tail_columns || config.static_stream_k.tail_k;
            const bool component_planes = config.static_stream_k.workspace == kernel::wmma_workspace_layout::component_planes;
            if (config.static_stream_k.tile_columns > 1) {
                const auto [m, n] = config.static_stream_k.parallel_matrix(config.macro_tile);
                symbol = "tensilelite_stream_k_static_wmma_tree_" + std::to_string(m) + "x" + std::to_string(n);
                if (config.static_stream_k.tail_k)
                    symbol += "_k" + std::to_string(*config.static_stream_k.tail_k);
                symbol += "_kk";
            } else if (config.static_stream_k.tile_rows_per_batch > 1) {
                const auto& extent = config.static_stream_k;
                const auto m = extent.tile_rows_per_batch * config.macro_tile[0];
                const auto n = extent.tail_columns.value_or(config.macro_tile[1]);
                const auto k = config.depth_u * extent.blocks_per_tile;
                symbol = "tensilelite_stream_k_static_wmma_whole_batched_" + std::to_string(m)
                    + "x" + std::to_string(n) + "_k" + std::to_string(k);
            } else if (config.static_stream_k.workgroups == 96)
                symbol = "tensilelite_stream_k_static_wmma_grid96_batched_kk";
            else if (config.static_stream_k.workgroups == 4096)
                symbol = "tensilelite_stream_k_static_wmma_grid4096_batched_kk";
            else if (config.static_stream_k.strided_batches > 1)
                symbol = static_stream_k_needs_peers(config) ? "tensilelite_stream_k_static_wmma_mixed_batched_kk"
                                                            : "tensilelite_stream_k_static_wmma_whole_batched_kk";
            else if (config.static_stream_k.tiles == 3)
                symbol = component_planes ? "tensilelite_stream_k_static_wmma_mixed_whole_kk"
                                          : "tensilelite_stream_k_static_wmma_mixed_whole";
            else if (component_planes)
                symbol = has_tail ? "tensilelite_stream_k_static_wmma_cross_tile_tails_kk"
                                  : "tensilelite_stream_k_static_wmma_cross_tile_kk";
            else if (has_tail)
                symbol = "tensilelite_stream_k_static_wmma_cross_tile_tails";
            else
                symbol = config.static_stream_k.tiles == 1 ? "tensilelite_stream_k_static_wmma_three"
                    : "tensilelite_stream_k_static_wmma_cross_tile";
            break;
        }
        case kernel::tile_schedule::stream_k_static_parallel:
            symbol = "tensilelite_stream_k_static_wmma_parallel";
            if (config.static_stream_k.tiles > 1) {
                const auto [m, n] = config.static_stream_k.parallel_matrix(config.macro_tile);
                symbol += "_" + std::to_string(m) + "x" + std::to_string(n);
            } else if (config.static_stream_k.splits_per_tile() != 8)
                symbol += std::to_string(config.static_stream_k.splits_per_tile());
            if (config.static_stream_k.tail_k)
                symbol += "_k" + std::to_string(*config.static_stream_k.tail_k);
            symbol += "_kk";
            break;
        case kernel::tile_schedule::stream_k_dynamic: symbol = "tensilelite_stream_k5_dynamic"; break;
        case kernel::tile_schedule::stream_k_dynamic_pair: symbol = "tensilelite_stream_k5_dynamic_pair"; break;
        case kernel::tile_schedule::stream_k_dynamic_mixed:
            if (config.stream_k_parts == kernel::stream_k_part_count::four)
                symbol = split_four_symbol("tensilelite_stream_k5_mixed_split4_depth128");
            else
                symbol = "tensilelite_stream_k5_mixed_split2";
            break;
        case kernel::tile_schedule::stream_k_dynamic_split:
            switch (config.stream_k_parts.value()) {
            case kernel::stream_k_part_count::two:
                symbol = config.depth_u == 128 ? "tensilelite_stream_k5_split2_depth128" : "tensilelite_stream_k5_split2";
                break;
            case kernel::stream_k_part_count::three:
                symbol = config.depth_u == 128 ? "tensilelite_stream_k5_split3_depth128" :
                    config.depth_u == 64 ? "tensilelite_stream_k5_split3_depth64" : "tensilelite_stream_k5_split3";
                break;
            case kernel::stream_k_part_count::four:
                symbol = split_four_symbol("tensilelite_stream_k5_split4_depth128");
                break;
            }
            break;
        }
        break;
    case kernel::configuration_id::k1:
        symbol = k1::kernel_symbol;
        if (abi == kernarg_abi::release_v2) {
            symbol = "tensilelite_grouped_release_v2";
            if (config.cd == kernel::cd_format::f16)
                symbol += "_hhs";
            if (config.operands.a == kernel::contiguous_axis::free)
                symbol += config.operands.b == kernel::contiguous_axis::reduction ? "_mk" : "_mn";
            else if (config.operands.b == kernel::contiguous_axis::reduction)
                symbol += "_kk";
        }
        break;
    case kernel::configuration_id::k0_16x16:
        symbol = "tensilelite_ordinary_16x16";
        break;
    default:
        throw std::invalid_argument("unsupported LLVM kernel configuration");
    }
#ifdef TL_ENABLE_LLVM_LTO
    build_kernel(module, symbol, config, declare_tile_count(module), id, processor, tensor_dma, abi);
#else
    build_kernel(module, symbol, config, nullptr, id, processor, tensor_dma, abi);
#endif
    const llvm::StringRef entry(symbol);
    pipeline.prepare_module(module, *module.getFunction(entry), scheduler);
    std::string errors;
    llvm::raw_string_ostream diagnostics(errors);
    if (llvm::verifyModule(module, &diagnostics))
        throw std::runtime_error("invalid ordinary LLVM kernel: " + errors);
    return attach_abi(pipeline.emit_assembly(module, *machine, entry, optimized_ir), symbol, config, processor, abi);
}

kernel::generated generate(kernel::target processor, kernel::configuration_id id,
                           const kernel::configuration& config,
                           llvm::raw_ostream* optimized_ir, kernel::llvm_scheduler scheduler,
                           const compilation_pipeline& pipeline, grouped_tensor_dma tensor_dma) {
    return generate_for_abi(processor, id, config, optimized_ir, scheduler, pipeline, tensor_dma,
                            kernarg_abi::standalone_v3);
}

kernel::generated generate_gfx950_grouped_release_v2(kernel::cd_format cd, kernel::operand_layout operands) {
    if (cd != kernel::cd_format::f32 && cd != kernel::cd_format::f16)
        throw std::invalid_argument("gfx950 grouped release v2 requires FP32 or FP16 C/D");
    constexpr kernel::operand_layout k_n{};
    constexpr kernel::operand_layout k_k{kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction};
    constexpr kernel::operand_layout m_n{kernel::contiguous_axis::free, kernel::contiguous_axis::free};
    constexpr kernel::operand_layout m_k{kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
    if (operands != k_n && operands != k_k && operands != m_n && operands != m_k)
        throw std::invalid_argument("gfx950 grouped release v2 requires one of the strided operand layouts");
    auto config = app::k1_configuration;
    config.cd = cd;
    config.operands = operands;
    config.launch = kernel::launch_restriction::grouped_single_split;
    config.launch_layout = cd == kernel::cd_format::f16 ? k1::release_v2_hhs_layout : k1::release_v2_layout;
    return generate_for_abi(kernel::target::gfx950, kernel::configuration_id::k1, config, nullptr,
                            kernel::llvm_scheduler::default_strategy, default_pipeline(), grouped_tensor_dma::off,
                            kernarg_abi::release_v2);
}

}
