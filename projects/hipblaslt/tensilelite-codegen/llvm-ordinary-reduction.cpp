// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"

#include <llvm/Config/llvm-config.h>
#include <llvm/IR/IntrinsicsAMDGPU.h>
#include <llvm/IR/MemoryModelRelaxationAnnotations.h>

#include <array>
#include <bit>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned elements_per_lane = 4;
constexpr unsigned wmma_fragment_width = 8;
constexpr unsigned wmma_tile_rows = 16;
constexpr unsigned wmma_k = reduction_width(matrix_instruction::wmma_32);

}

void emit_workgroup_barrier(ir_builder& ir, workgroup_memory memory)
{
    auto& context = ir.getContext();
    const auto workgroup = context.getOrInsertSyncScopeID("workgroup");
    auto* release = ir.CreateFence(llvm::AtomicOrdering::Release, workgroup);
    ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_s_barrier, llvm::ArrayRef<llvm::Type*>{}, {});
    auto* acquire = ir.CreateFence(llvm::AtomicOrdering::Acquire, workgroup);
    if (memory == workgroup_memory::lds) {
        // Only the LDS tile is shared across waves. Global reads belong to each lane.
        auto* local = llvm::MMRAMetadata::getTagMD(context, "amdgpu-synchronize-as", "local");
        release->setMetadata(llvm::LLVMContext::MD_mmra, local);
        acquire->setMetadata(llvm::LLVMContext::MD_mmra, local);
    }
}

namespace {

wmma_tile create_wmma_tile(ir_builder& ir, unsigned rows, unsigned columns, unsigned threads,
                           bool in_lds, llvm::StringRef suffix, std::uint64_t allocated_elements = 0)
{
    const auto elements = std::uint64_t{rows} * columns;
    const auto slice = threads ? elements / threads : 0;
    if (!std::has_single_bit(columns) || (!std::has_single_bit(slice) || slice < wmma_fragment_width || slice > 4 * wmma_fragment_width)
        || slice > columns || elements != slice * threads)
        throw std::invalid_argument("Wave32 staging requires contiguous 16-, 32- or 64-byte slices per work-item");
    if (!in_lds)
        return {nullptr, columns, static_cast<unsigned>(slice)};
    auto* function = ir.GetInsertBlock()->getParent();
    auto* tile_type = llvm::ArrayType::get(ir.getHalfTy(), allocated_elements ? allocated_elements : elements);
    auto* tile = new llvm::GlobalVariable(*function->getParent(), tile_type, false,
        llvm::GlobalValue::InternalLinkage, llvm::UndefValue::get(tile_type),
        function->getName() + suffix, nullptr, llvm::GlobalVariable::NotThreadLocal, 3);
    tile->setAlignment(llvm::Align(16));
    return {tile, columns, static_cast<unsigned>(slice)};
}

}

wmma_b_tile create_wmma_b_tile(ir_builder& ir, unsigned columns, unsigned threads, b_tile_read read,
                               unsigned buffered_k, unsigned bank_count, unsigned paired_a_rows)
{
    const bool in_lds = read != b_tile_read::global_transpose;
    if (!in_lds && (columns % 16 || threads % 32))
        throw std::invalid_argument("Direct transposing B loads require complete wave32 column tiles");
    const auto reserved = (std::uint64_t{columns} + paired_a_rows) * (buffered_k ? buffered_k : wmma_k) * bank_count;
    return {create_wmma_tile(ir, wmma_k, columns, threads, in_lds, ".b.tile", reserved), read};
}

wmma_tile create_wmma_a_tile(ir_builder& ir, unsigned rows, unsigned threads)
{
    return create_wmma_tile(ir, rows, wmma_k, threads, true, ".a.tile");
}

llvm::Type* operand_memory_type(ir_builder& ir, kernel::operand_encoding encoding) {
    if (encoding == kernel::operand_encoding::fp8_fnuz)
        return ir.getInt8Ty();
    return ir.getHalfTy();
}

llvm::Value* load_operand(ir_builder& ir, llvm::Value* matrix_base, llvm::Value* index,
                          llvm::Value* valid, kernel::operand_encoding encoding)
{
    auto* before = ir.GetInsertBlock();
    auto* function = before->getParent();
    auto* read = llvm::BasicBlock::Create(ir.getContext(), "operand.read", function);
    auto* join = llvm::BasicBlock::Create(ir.getContext(), "operand.join", function);
    auto* element = operand_memory_type(ir, encoding);
    ir.CreateCondBr(valid, read, join);

    ir.SetInsertPoint(read);
    auto* address = ir.CreateGEP(element, matrix_base, index);
    auto* loaded = ir.CreateAlignedLoad(element, address, llvm::Align(element->getScalarSizeInBits() / 8));
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* result = ir.CreatePHI(element, 2);
    result->addIncoming(llvm::Constant::getNullValue(element), before);
    result->addIncoming(loaded, read);
    if (encoding == kernel::operand_encoding::fp8_fnuz) {
        auto* bits = ir.CreateZExt(result, ir.getInt32Ty());
        auto* wide = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_cvt_f32_fp8, {}, {bits, ir.getInt32(0)});
        return ir.CreateFPTrunc(wide, ir.getHalfTy());
    }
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

llvm::Value* load_a_fragment(ir_builder& ir, llvm::Value* base, llvm::Value* first_k,
                             llvm::Value* limit_k, llvm::Value* row_offset, llvm::Value* valid_row,
                             unsigned width = 16, unsigned second_eight_gap = 8,
                             [[maybe_unused]] bool allow_masked = true) {
#ifdef TL_LLVM_GFX1250_MASKED_A
    if (allow_masked && width == 16 && second_eight_gap == 8) {
        auto* half = ir.getHalfTy();
        auto* type = llvm::FixedVectorType::get(half, wmma_fragment_width);
        auto* lanes = llvm::ConstantDataVector::get(ir.getContext(),
            std::array<std::uint64_t, wmma_fragment_width>{0, 1, 2, 3, 4, 5, 6, 7});
        const auto splat = [&](llvm::Value* value) { return ir.CreateVectorSplat(wmma_fragment_width, value); };
        const auto read = [&](llvm::Value* k) {
            auto* indices = ir.CreateAdd(splat(k), lanes);
            auto* valid = ir.CreateAnd(splat(valid_row), ir.CreateICmpULT(indices, splat(limit_k)));
            auto* address = ir.CreateGEP(half, base, ir.CreateAdd(row_offset, k));
            return ir.CreateMaskedLoad(type, address, llvm::Align(2), valid, llvm::Constant::getNullValue(type));
        };
        auto* lower = read(first_k);
        auto* upper = read(ir.CreateAdd(first_k, ir.getInt64(2 * wmma_fragment_width)));
        return ir.CreateShuffleVector(lower, upper, std::array{0, 1, 2, 3, 4, 5, 6, 7,
                                                              8, 9, 10, 11, 12, 13, 14, 15});
    }
#endif
    return load_vector(ir, base, first_k, limit_k, row_offset, ir.getInt64(1), valid_row,
                       width, second_eight_gap);
}

struct a_fragment_address {
    llvm::Value* offset;
    llvm::Value* reduction_stride;
};

a_fragment_address locate_a_fragment(ir_builder& ir, llvm::Value* row, llvm::Value* stride,
                                     kernel::contiguous_axis contiguous)
{
    row = ir.CreateZExt(row, ir.getInt64Ty());
    stride = ir.CreateZExt(stride, ir.getInt64Ty());
    if (contiguous == kernel::contiguous_axis::free)
        return {row, stride};
    return {ir.CreateMul(row, stride), nullptr};
}

llvm::Value* load_scalar_a_fragment(ir_builder& ir, llvm::Value* base, llvm::Value* first_k,
                                    llvm::Value* limit_k, a_fragment_address address,
                                    llvm::Value* valid, unsigned width, unsigned second_eight_gap,
                                    bool allow_masked)
{
    if (address.reduction_stride)
        return load_vector(ir, base, first_k, limit_k, address.offset, address.reduction_stride,
                           valid, width, second_eight_gap);
    return load_a_fragment(ir, base, first_k, limit_k, address.offset, valid, width, second_eight_gap,
                           allow_masked);
}

llvm::Value* load_scalar_b_fragment(ir_builder& ir, llvm::Value* base, llvm::Value* first_k,
                                    llvm::Value* limit_k, llvm::Value* column, llvm::Value* stride,
                                    llvm::Value* valid, unsigned width, unsigned second_eight_gap,
                                    kernel::contiguous_axis contiguous)
{
    if (contiguous == kernel::contiguous_axis::reduction)
        return load_vector(ir, base, first_k, limit_k, ir.CreateMul(column, stride), ir.getInt64(1),
                           valid, width, second_eight_gap);
    return load_vector(ir, base, first_k, limit_k, column, stride, valid, width, second_eight_gap);
}

llvm::Value* load_aligned_k_fragment(ir_builder& ir, llvm::Value* address)
{
    auto* fragment = llvm::FixedVectorType::get(ir.getHalfTy(), wmma_fragment_width);
    auto* first = ir.CreateAlignedLoad(fragment, address, llvm::Align(16));
    auto* second_address = ir.CreateGEP(ir.getHalfTy(), address, ir.getInt64(2 * wmma_fragment_width));
    auto* second = ir.CreateAlignedLoad(fragment, second_address, llvm::Align(16));
    constexpr std::array mask{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    return ir.CreateShuffleVector(first, second, mask);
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
    auto* block_end = ir.CreateAdd(k_tile, ir.getInt64(wmma_k));
    auto* full_block = ir.CreateICmpULE(block_end, limit_k);
    ir.CreateCondBr(ir.CreateAnd(valid_row, ir.CreateAnd(aligned, full_block)), wide, scalar);

    ir.SetInsertPoint(wide);
    auto* wide_values = load_aligned_k_fragment(ir, address);
    ir.CreateBr(join);

    ir.SetInsertPoint(scalar);
    auto* scalar_values = load_a_fragment(ir, base, first_k, limit_k, row_offset, valid_row);
    auto* scalar_done = ir.GetInsertBlock();
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* values = ir.CreatePHI(wide_values->getType(), 2);
    values->addIncoming(wide_values, wide);
    values->addIncoming(scalar_values, scalar_done);
    return values;
}

llvm::Value* load_transposed_fragment([[maybe_unused]] ir_builder& ir, [[maybe_unused]] llvm::Value* base,
                               [[maybe_unused]] const traversal& lane, [[maybe_unused]] llvm::Value* k_tile,
                               [[maybe_unused]] llvm::Value* lane_free, [[maybe_unused]] llvm::Value* stride,
                               [[maybe_unused]] b_tile_read source)
{
#if LLVM_VERSION_MAJOR >= 22
    // An eight-lane group reads eight successive K rows and transposes
    // them into the eight free-axis positions used by its WMMA lanes.
    auto* word = ir.getInt64Ty();
    constexpr auto free_mask = std::uint64_t{wmma_fragment_width} - 1;
    auto* column_group = ir.CreateAnd(lane_free, ir.getInt64(~free_mask));
    auto* row_in_group = ir.CreateAnd(lane_free, ir.getInt64(free_mask));
    auto* row = ir.CreateAdd(k_tile, ir.CreateAdd(ir.CreateZExt(lane.k_lane, word), row_in_group));
    auto* type = llvm::FixedVectorType::get(ir.getHalfTy(), wmma_fragment_width);
    const auto read = [&](llvm::Value* k) {
        auto* offset = ir.CreateAdd(ir.CreateMul(k, stride), column_group);
        auto* address = ir.CreateGEP(ir.getHalfTy(), base, offset);
        const auto intrinsic = source == b_tile_read::lds_transpose ? llvm::Intrinsic::amdgcn_ds_load_tr16_b128
                                                                  : llvm::Intrinsic::amdgcn_global_load_tr_b128;
        return ir.CreateIntrinsic(intrinsic, {type}, {address});
    };
    auto* first = read(row);
    auto* second = read(ir.CreateAdd(row, ir.getInt64(2 * wmma_fragment_width)));
    return ir.CreateShuffleVector(first, second, std::array{0, 1, 2, 3, 4, 5, 6, 7,
                                                           8, 9, 10, 11, 12, 13, 14, 15});
#else
    throw std::invalid_argument("gfx1250 requires the ROCm LLVM 22 SDK");
#endif
}

llvm::Value* load_wmma_tile_slice(ir_builder& ir, const matrix_view& operand, llvm::Value* stride,
                                    llvm::Value* row_origin, llvm::Value* column_origin,
                                    llvm::Value* thread, wmma_tile tile)
{
    const auto row_segments = tile.columns / tile.elements_per_thread;
    auto* row = ir.CreateLShr(thread, std::countr_zero(row_segments));
    auto* column = ir.CreateMul(ir.CreateAnd(thread, row_segments - 1),
                               ir.getInt64(tile.elements_per_thread));
    auto* offset = ir.CreateAdd(ir.CreateMul(ir.CreateAdd(row_origin, row), stride),
                                ir.CreateAdd(column_origin, column));
    auto* address = ir.CreateGEP(ir.getHalfTy(), operand.base, offset);
    auto* fragment = llvm::FixedVectorType::get(ir.getHalfTy(), tile.elements_per_thread);
    return ir.CreateAlignedLoad(fragment, address, llvm::Align(16));
}

llvm::Value* load_aligned_b(ir_builder& ir, const matrix_view& b, const traversal& lane, llvm::Value* k_tile,
                            llvm::Value* tile_column, llvm::Value* stride,
                            llvm::Value* thread, wmma_b_tile tile)
{
    if (tile.read == b_tile_read::global_transpose)
        return load_transposed_fragment(ir, b.base, lane, k_tile, ir.CreateZExt(lane.operand_column, ir.getInt64Ty()),
                                 stride, tile.read);
    return load_wmma_tile_slice(ir, b, stride, k_tile, tile_column, thread, tile.panel);
}

void publish_wmma_tile(ir_builder& ir, llvm::Value* loaded, llvm::Value* thread, wmma_tile tile) {
    auto* lds_index = ir.CreateMul(thread, ir.getInt64(tile.elements_per_thread));
    auto* lds_write = ir.CreateGEP(ir.getHalfTy(), tile.storage, lds_index);
    ir.CreateAlignedStore(loaded, lds_write, llvm::Align(16));
}

llvm::Value* read_wmma_b(ir_builder& ir, const traversal& lane, llvm::Value* tile_column,
                        llvm::Value* wave_column, wmma_staging staging, llvm::Value* local_k) {
    auto* word = ir.getInt64Ty();
    auto* type = llvm::FixedVectorType::get(ir.getHalfTy(), 16);
    auto* output_column = ir.CreateSub(wave_column, tile_column);
    llvm::Value* values;
    if (staging.b.read == b_tile_read::lds_transpose) {
        values = load_transposed_fragment(ir, staging.b.panel.storage, lane, local_k ? local_k : ir.getInt64(0), output_column,
                                   ir.getInt64(staging.b.panel.columns), staging.b.read);
    } else {
        values = llvm::PoisonValue::get(type);
        for (unsigned i = 0; i < 16; ++i) {
            const unsigned offset = i < 8 ? i : i + 8;
            auto* b_row = ir.CreateAdd(ir.CreateZExt(lane.k_lane, word), ir.getInt64(offset));
            auto* b_index = ir.CreateAdd(ir.CreateMul(b_row, ir.getInt64(staging.b.panel.columns)), output_column);
            auto* cell = ir.CreateGEP(ir.getHalfTy(), staging.b.panel.storage, b_index);
            auto* value = ir.CreateAlignedLoad(ir.getHalfTy(), cell, llvm::Align(2));
            values = ir.CreateInsertElement(values, value, ir.getInt32(i));
        }
    }
    return values;
}

using wmma_fragments = std::array<llvm::Value*, wmma32_grouped_fragment_axis_limit>;

struct wmma_operand_fragments {
    wmma_fragments a{}, b{};
};

wmma_fragments load_wmma_b_fragments(ir_builder& ir, const traversal& lane, const matrix_view& b,
                                     llvm::Value* k_tile, llvm::Value* tile_column, llvm::Value* stride,
                                     llvm::Value* thread, wmma_b_tile tile) {
    wmma_fragments values{};
    values[0] = load_aligned_b(ir, b, lane, k_tile, tile_column, stride, thread, tile);
    if (tile.read == b_tile_read::global_transpose) {
        for (unsigned j = 1; j < lane.wave_fragments.columns; ++j) {
            const auto next = output_fragment(ir, lane, j);
            values[j] = load_aligned_b(ir, b, next, k_tile, tile_column, stride, thread, tile);
        }
    }
    return values;
}

llvm::Value* read_published_k_fragment(ir_builder& ir, wmma_tile panel, llvm::Value* free, llvm::Value* k) {
    auto* offset = ir.CreateAdd(ir.CreateMul(free, ir.getInt64(panel.columns)), k);
    auto* address = ir.CreateGEP(ir.getHalfTy(), panel.storage, offset);
    return load_aligned_k_fragment(ir, address);
}

wmma_fragments read_published_wmma_a(ir_builder& ir, const traversal& lane, wmma_tile panel,
                                     llvm::Value* tile_row, llvm::Value* local_k = nullptr,
                                     kernel::contiguous_axis contiguous = kernel::contiguous_axis::reduction) {
    wmma_fragments values{};
    auto* word = ir.getInt64Ty();
    llvm::Value* k_lane = ir.CreateZExt(lane.k_lane, word);
    if (local_k)
        k_lane = ir.CreateAdd(local_k, k_lane);
    for (unsigned i = 0; i < lane.wave_fragments.rows; ++i) {
        const auto fragment = output_fragment(ir, lane, i * lane.wave_fragments.columns);
        auto* row = ir.CreateSub(ir.CreateZExt(fragment.row, word), tile_row);
        values[i] = contiguous == kernel::contiguous_axis::reduction
            ? read_published_k_fragment(ir, panel, row, k_lane)
            : load_transposed_fragment(ir, panel.storage, lane, local_k, row, ir.getInt64(panel.columns),
                                       b_tile_read::lds_transpose);
    }
    return values;
}

wmma_fragments read_tensor_wmma_a(ir_builder& ir, const traversal& lane, wmma_staging staging,
                                  llvm::Value* tile_row, llvm::Value* local_k) {
    const auto contiguous = staging.operands.a;
    const auto width = contiguous == kernel::contiguous_axis::reduction ? staging.tensor_b_panel_k : staging.a_rows;
    return read_published_wmma_a(ir, lane, {staging.tensor_a_storage, width, 0}, tile_row, local_k, contiguous);
}

wmma_fragments read_published_wmma_b(ir_builder& ir, const traversal& lane,
                                     llvm::Value* tile_column, llvm::Value* wave_column,
                                     wmma_staging staging, llvm::Value* local_k = nullptr) {
    wmma_fragments values{};
    const bool contiguous_k = staging.tensor_a_storage && staging.operands.b == kernel::contiguous_axis::reduction;
    llvm::Value* k = nullptr;
    if (contiguous_k) {
        k = ir.CreateZExt(lane.k_lane, ir.getInt64Ty());
        if (local_k)
            k = ir.CreateAdd(local_k, k);
    }
    for (unsigned j = 0; j < lane.wave_fragments.columns; ++j) {
        auto* column = wave_column;
        if (j)
            column = ir.CreateAdd(column, ir.getInt64(j * wmma_tile_rows));
        if (contiguous_k) {
            const wmma_tile panel{staging.b.panel.storage, staging.tensor_b_panel_k, 0};
            values[j] = read_published_k_fragment(ir, panel, ir.CreateSub(column, tile_column), k);
        } else {
            values[j] = read_wmma_b(ir, lane, tile_column, column, staging, local_k);
        }
    }
    return values;
}

wmma_operand_fragments gather_wmma_tiles(ir_builder& ir, const traversal& lane,
                                          wmma_operand_fragments values, llvm::Value* thread,
                                          llvm::Value* tile_column, llvm::Value* wave_column,
                                          wmma_staging staging, workgroup_memory memory,
                                          wmma_tile a_panel = {}, llvm::Value* tile_row = nullptr) {
    if (staging.b.read == b_tile_read::global_transpose)
        return values;
    // A loads are queued before B, so publishing B first lets LLVM wait for both together.
    publish_wmma_tile(ir, values.b[0], thread, staging.b.panel);
    if (a_panel.storage)
        publish_wmma_tile(ir, values.a[0], thread, a_panel);
    emit_workgroup_barrier(ir, memory);

    if (a_panel.storage)
        values.a = read_published_wmma_a(ir, lane, a_panel, tile_row);
    values.b = read_published_wmma_b(ir, lane, tile_column, wave_column, staging);
    // Finish all panel reads before any wave can publish the next K step.
    emit_workgroup_barrier(ir, memory);
    return values;
}

struct tensor_panel_copy {
    llvm::Value* source;
    llvm::Value* stride;
    llvm::Value* lds;
    unsigned width;
    unsigned height;
    llvm::Value* clipped_width = nullptr;
    llvm::Value* clipped_height = nullptr;
};

enum class tensor_publication { synchronous, begin, finish };

void publish_tensor_wmma([[maybe_unused]] ir_builder& ir, [[maybe_unused]] llvm::ArrayRef<tensor_panel_copy> panels,
                         [[maybe_unused]] wmma_staging staging,
                         [[maybe_unused]] tensor_publication action = tensor_publication::synchronous)
{
#if (defined(TL_LLVM_GFX1250_K1_TENSOR_DMA_MODE) || defined(TL_LLVM_GFX1250_K1_KK_TENSOR_DMA_MODE) \
     || defined(TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA) || defined(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA) \
     || defined(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA) || defined(TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA)) \
    && LLVM_VERSION_MAJOR >= 22
    auto* function = ir.GetInsertBlock()->getParent();
    auto& context = ir.getContext();
    auto* producer = llvm::BasicBlock::Create(context, "operand.b.tensor.producer", function);
    auto* published = llvm::BasicBlock::Create(context, "operand.b.tensor.published", function);
    // A whole wave issues the asynchronous copy. Other waves bypass the instruction.
    auto* workitem = staging.workitem;
    if (action == tensor_publication::finish) {
        // The deferred wait has no vector writes to anchor its EXEC mask.
        // Make the producer decision wave-uniform at this use only.
        workitem = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_readfirstlane, {ir.getInt32Ty()}, {workitem});
    }
    ir.CreateCondBr(ir.CreateICmpULT(workitem, ir.getInt32(32)), producer, published);
    ir.SetInsertPoint(producer);

    // Dimension zero is contiguous in both the source and compact LDS panel.
    const auto constant_words = [&](llvm::ArrayRef<unsigned> words) {
        return llvm::ConstantDataVector::get(context, words);
    };
    const auto low = [&](llvm::Value* value) { return ir.CreateTrunc(value, ir.getInt32Ty()); };
    for (const auto& panel : panels) {
        auto* high = low(ir.CreateLShr(panel.source, 32));
        high = ir.CreateOr(ir.CreateAnd(high, 0x01ffffffu), ir.getInt32(0x80000000u));
        llvm::Value* control = constant_words({1, 0, 0, 0});
        control = ir.CreateInsertElement(control, ir.CreatePtrToInt(panel.lds, ir.getInt32Ty()), ir.getInt32(1));
        control = ir.CreateInsertElement(control, low(panel.source), ir.getInt32(2));
        control = ir.CreateInsertElement(control, high, ir.getInt32(3));
        const auto [width, height] = std::pair{panel.width, panel.height};
        llvm::Value* geometry = constant_words({1u << 16, width << 16, height << 16, width << 16, height, 0, 0, 0});
        // The clipped extents are capped at DepthU256, so their upper 16 bits stay zero.
        if (panel.clipped_width)
            geometry = ir.CreateInsertElement(geometry, ir.CreateShl(panel.clipped_width, 16), ir.getInt32(1));
        if (panel.clipped_height)
            geometry = ir.CreateInsertElement(geometry, ir.CreateShl(panel.clipped_height, 16), ir.getInt32(2));
        geometry = ir.CreateInsertElement(geometry, low(panel.stride), ir.getInt32(5));
        ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_tensor_load_to_lds_d2, {}, {control, geometry, ir.getInt32(0)});
    }
    // LLVM does not infer the async copy dependency from the integer descriptor.
    if (action != tensor_publication::begin)
        ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_s_wait_tensorcnt, {}, {ir.getInt16(0)});
    ir.CreateBr(published);

    ir.SetInsertPoint(published);
    if (action != tensor_publication::begin)
        emit_workgroup_barrier(ir, workgroup_memory::lds);
#else
    throw std::invalid_argument("gfx1250 Tensor DMA requires the ROCm LLVM 22 SDK");
#endif
}

struct tensor_panel_source {
    llvm::Value* base;
    llvm::Value* stride;
    llvm::Value* row;
    llvm::Value* column;
    unsigned width;
    unsigned height;
};

tensor_panel_source describe_tensor_panel(ir_builder& ir, const matrix_view& operand,
                                          llvm::Value* free_start, llvm::Value* k_start,
                                          unsigned free_size, unsigned depth, kernel::contiguous_axis contiguous) {
    auto* word = ir.getInt64Ty();
    auto* base = ir.CreatePtrToInt(operand.base, word);
    auto* stride = ir.CreateZExt(operand.stride, word);
    if (contiguous == kernel::contiguous_axis::reduction)
        return {base, stride, free_start, k_start, depth, free_size};
    return {base, stride, k_start, free_start, free_size, depth};
}

llvm::Value* tensor_panel_last_byte_fits(ir_builder& ir, const tensor_panel_source& panel) {
    constexpr auto last_descriptor_byte = (std::uint64_t{1} << 57) - 1;
    auto* last_row = ir.CreateAdd(panel.row, ir.getInt64(panel.height - 1));
    auto* last_column = ir.CreateAdd(panel.column, ir.getInt64(panel.width - 1));
    auto* last_element = ir.CreateAdd(ir.CreateMul(last_row, panel.stride), last_column);
    auto* base_fits = ir.CreateICmpULT(panel.base, ir.getInt64(last_descriptor_byte));
    auto* max_element = ir.CreateLShr(ir.CreateSub(ir.getInt64(last_descriptor_byte - 1), panel.base), 1);
    return ir.CreateAnd(base_fits, ir.CreateICmpULE(last_element, max_element));
}

tensor_panel_copy tensor_copy_to(ir_builder& ir, const tensor_panel_source& panel, llvm::Value* lds) {
    auto* first_element = ir.CreateAdd(ir.CreateMul(panel.row, panel.stride), panel.column);
    auto* source = ir.CreateAdd(panel.base, ir.CreateShl(first_element, 1));
    return {source, panel.stride, lds, panel.width, panel.height};
}

wmma_fragments load_gfx1250_b(ir_builder& ir, const extents& size, const traversal& lane,
                           const matrix_view& b, llvm::Value* k_tile, llvm::Value* first_k,
                           llvm::Value* limit_k, llvm::Value* valid_column, wmma_staging staging)
{
    auto* function = ir.GetInsertBlock()->getParent();
    auto& context = ir.getContext();
    auto* wide = llvm::BasicBlock::Create(context, "operand.b.wide", function);
    auto* scalar = llvm::BasicBlock::Create(context, "operand.b.scalar", function);
    auto* join = llvm::BasicBlock::Create(context, "operand.b.ready", function);
    auto* word = ir.getInt64Ty();
    auto* stride = ir.CreateZExt(b.stride, word);
    auto* tile_column = ir.CreateMul(ir.CreateZExt(lane.tile_y, word), ir.getInt64(staging.b.panel.columns));
    auto* wave_column = ir.CreateZExt(lane.operand_column, word);

    // These conditions are uniform across the workgroup, including edge waves.
    auto* full_width = ir.CreateICmpULE(ir.CreateAdd(tile_column, ir.getInt64(staging.b.panel.columns)),
                                       ir.CreateZExt(size.n, word));
    auto* full_k = ir.CreateICmpULE(ir.CreateAdd(k_tile, ir.getInt64(wmma_k)), limit_k);
    auto* base = ir.CreatePtrToInt(b.base, word);
    auto* aligned_base = ir.CreateICmpEQ(ir.CreateAnd(base, 15), ir.getInt64(0));
    auto* aligned_stride = ir.CreateICmpEQ(ir.CreateAnd(stride, wmma_fragment_width - 1), ir.getInt64(0));
    auto* eligible = ir.CreateAnd(ir.CreateAnd(full_width, full_k), ir.CreateAnd(aligned_base, aligned_stride));
    const bool full_panel = staging.tensor_b_panel_k > wmma_k;
    llvm::Value* panel_k = k_tile;
    llvm::Value* local_k = nullptr;
    if (full_panel) {
        const auto panel_mask = std::uint64_t{staging.tensor_b_panel_k} - 1;
        local_k = ir.CreateAnd(k_tile, ir.getInt64(panel_mask), "tensor.b.local.k");
        panel_k = ir.CreateAnd(k_tile, ir.getInt64(~panel_mask), "tensor.b.panel.k");
    }
    if (staging.tensor_b_depth) {
        auto* row_end = ir.CreateMul(ir.CreateAdd(ir.CreateZExt(lane.tile_x, word), ir.getInt64(1)),
                                     ir.getInt64(staging.a_rows));
        auto* full_height = ir.CreateICmpULE(row_end, ir.CreateZExt(size.m, word));
        auto* complete_depth = ir.CreateICmpEQ(ir.CreateURem(size.k, ir.getInt32(staging.tensor_b_depth)), ir.getInt32(0));
        auto* valid_stride = ir.CreateICmpUGE(stride, ir.CreateZExt(size.n, word));
        eligible = ir.CreateAnd(eligible, ir.CreateAnd(full_height, complete_depth));
        const tensor_panel_source panel{base, stride, panel_k, tile_column, staging.b.panel.columns, staging.tensor_b_panel_k};
        eligible = ir.CreateAnd(eligible, ir.CreateAnd(valid_stride, tensor_panel_last_byte_fits(ir, panel)));
    }
    ir.CreateCondBr(eligible, wide, scalar);

    ir.SetInsertPoint(wide);
    wmma_fragments values;
    if (staging.tensor_b_depth) {
        llvm::BasicBlock* consume = nullptr;
        if (full_panel) {
            auto* refill = llvm::BasicBlock::Create(context, "operand.b.tensor.refill", function);
            consume = llvm::BasicBlock::Create(context, "operand.b.tensor.consume", function);
            ir.CreateCondBr(ir.CreateICmpEQ(local_k, ir.getInt64(0)), refill, consume);
            ir.SetInsertPoint(refill);
            // All eight snapshots of the prior panel are already fetched into
            // registers. Wait for every wave's LDS reads before overwriting it.
            emit_workgroup_barrier(ir, workgroup_memory::lds);
        }
        const tensor_panel_source panel{base, stride, panel_k, tile_column, staging.b.panel.columns, staging.tensor_b_panel_k};
        publish_tensor_wmma(ir, {tensor_copy_to(ir, panel, staging.b.panel.storage)}, staging);
        if (full_panel) {
            ir.CreateBr(consume);
            ir.SetInsertPoint(consume);
        }
        values = read_published_wmma_b(ir, lane, tile_column, wave_column, staging, local_k);
        if (!full_panel)
            emit_workgroup_barrier(ir, workgroup_memory::lds);
    } else {
        auto* thread = ir.CreateZExt(staging.workitem, word);
        const auto loaded = load_wmma_b_fragments(ir, lane, b, k_tile, tile_column, stride, thread, staging.b);
        values = gather_wmma_tiles(ir, lane, {{}, loaded}, thread, tile_column, wave_column,
                                   staging, workgroup_memory::all).b;
    }
    auto* wide_done = ir.GetInsertBlock();
    ir.CreateBr(join);

    ir.SetInsertPoint(scalar);
    wmma_fragments scalar_values{};
    scalar_values[0] = load_vector(ir, b.base, first_k, limit_k, wave_column, stride, valid_column, 16, 8);
    for (unsigned j = 1; j < lane.wave_fragments.columns; ++j) {
        const auto next = output_fragment(ir, lane, j);
        scalar_values[j] = load_vector(ir, b.base, first_k, limit_k, ir.CreateZExt(next.operand_column, word), stride,
                                        ir.CreateICmpULT(next.operand_column, size.n), 16, 8);
    }
    auto* scalar_done = ir.GetInsertBlock();
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    for (unsigned j = 0; j < lane.wave_fragments.columns; ++j) {
        auto* merged = ir.CreatePHI(values[j]->getType(), 2);
        merged->addIncoming(values[j], wide_done);
        merged->addIncoming(scalar_values[j], scalar_done);
        values[j] = merged;
    }
    return values;
}

}

operands emit_operands(ir_builder& ir, const extents& size, const traversal& lane,
                        const matrix_view& a, const matrix_view& b, llvm::Value* k_tile, wmma_staging staging)
{
    auto* word = ir.getInt64Ty();
    auto* first_k = ir.CreateAdd(k_tile, ir.CreateZExt(lane.k_lane, word), "first.k");
    auto* limit_k = ir.CreateZExt(size.k, word);
    auto* valid_row = ir.CreateICmpULT(lane.row, size.m);
    auto* valid_column = ir.CreateICmpULT(lane.operand_column, size.n);
    const auto a_address = locate_a_fragment(ir, lane.row, a.stride, staging.operands.a);
    auto* b_column = ir.CreateZExt(lane.operand_column, word);
    const unsigned width = lane.instruction == matrix_instruction::wmma_16_gfx12 ? 8 :
        uses_wave32(lane.instruction) ? 16 : elements_per_lane;
    const unsigned second_eight_gap = lane.instruction == matrix_instruction::wmma_32 ? 8 : 0;
    const bool allow_masked = staging.operands == kernel::operand_layout{};
    auto* a_values = staging.wide_a
        ? load_gfx1250_a(ir, a.base, first_k, k_tile, limit_k, a_address.offset, valid_row)
        : load_scalar_a_fragment(ir, a.base, first_k, limit_k, a_address, valid_row,
                                 width, second_eight_gap, allow_masked);

    if (staging.b.active())
        return {a_values, load_gfx1250_b(ir, size, lane, b, k_tile, first_k, limit_k, valid_column, staging)[0]};
    auto* b_values = load_scalar_b_fragment(ir, b.base, first_k, limit_k, b_column,
        ir.CreateZExt(b.stride, word), valid_column, width, second_eight_gap, staging.operands.b);
    return {a_values, b_values};
}

namespace {

llvm::Value* emit_wave32_wmma([[maybe_unused]] ir_builder& ir,
                             [[maybe_unused]] const operands& values,
                             [[maybe_unused]] llvm::Value* accumulator,
                             [[maybe_unused]] bool output_rows_contiguous)
{
#if LLVM_VERSION_MAJOR >= 22
    auto* first = output_rows_contiguous ? values.a : values.b;
    auto* second = output_rows_contiguous ? values.b : values.a;
    return ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_wmma_f32_16x16x32_f16,
        {accumulator->getType(), values.a->getType()},
        {ir.getFalse(), first, ir.getFalse(), second, ir.getInt16(0), accumulator,
         ir.getFalse(), ir.getFalse()});
#else
    throw std::invalid_argument("gfx1250 requires the ROCm LLVM 22 SDK");
#endif
}

}

namespace {

llvm::Value* emit_full_reduction_k_tile(ir_builder& ir, const split_plan& split, llvm::Value* step,
                                       llvm::Value* steps_per_block, llvm::Value* full_blocks)
{
    auto* word = ir.getInt64Ty();
    auto* block = ir.CreateUDiv(step, steps_per_block);
    auto* inner_step = ir.CreateSub(step, ir.CreateMul(block, steps_per_block));

    // Rotate the full blocks within this split. The partial tail remains at the global end of K.
    auto* shifted = ir.CreateAdd(block, ir.CreateZExt(split.rotation, word));
    auto* wrapped = ir.CreateSub(shifted, full_blocks);
    auto* local_block = ir.CreateSelect(ir.CreateICmpUGE(shifted, full_blocks), wrapped, shifted);
    auto* global_block = ir.CreateAdd(ir.CreateZExt(split.first_block, word),
        ir.CreateMul(local_block, ir.CreateZExt(split.block_stride, word)));
    return ir.CreateAdd(ir.CreateMul(global_block, ir.getInt64(split.depth_u)),
                        ir.CreateMul(inner_step, ir.getInt64(split.matrix_k)));
}

}

reduction_step emit_reduction_step(ir_builder& ir, const split_plan& split, llvm::Value* step)
{
    auto* word = ir.getInt64Ty();
    auto* steps_per_block = ir.getInt64(split.depth_u / split.matrix_k);
    auto* full_blocks = ir.CreateZExt(split.full_blocks, word);
    auto* full_steps = ir.CreateMul(full_blocks, steps_per_block);
    auto* is_full = ir.CreateICmpULT(step, full_steps);
    auto* full_k = emit_full_reduction_k_tile(ir, split, step, steps_per_block, full_blocks);
    auto* tail_offset = ir.CreateMul(ir.CreateSub(step, full_steps), ir.getInt64(split.matrix_k));
    auto* tail_k = ir.CreateAdd(ir.CreateZExt(split.tail_start, word), tail_offset);
    auto* tail_count = ir.CreateAdd(ir.CreateZExt(split.tail_elements, word), ir.getInt64(split.matrix_k - 1));
    auto* tail_steps = ir.CreateUDiv(tail_count, ir.getInt64(split.matrix_k));
    auto* active = ir.CreateICmpULT(step, ir.CreateAdd(full_steps, tail_steps));
    return {ir.CreateSelect(is_full, full_k, tail_k, "k.tile"), active};
}

llvm::Value* emit_mfma(ir_builder& ir, matrix_instruction instruction, kernel::ab_format format,
                       const operands& input, llvm::Value* accumulator) {
    auto* zero = ir.getInt32(0);
    auto* a = input.a;
    auto* b = input.b;
    llvm::Intrinsic::ID intrinsic;
    if (format == kernel::ab_format::bf16) {
        const bool wide = instruction == matrix_instruction::mfma_32;
        auto* element = wide ? ir.getBFloatTy() : ir.getInt16Ty();
        auto* fragment = llvm::FixedVectorType::get(element, wide ? 8 : 4);
        a = ir.CreateBitCast(a, fragment);
        b = ir.CreateBitCast(b, fragment);
        if (instruction == matrix_instruction::mfma_32x32x8)
            intrinsic = llvm::Intrinsic::amdgcn_mfma_f32_32x32x8bf16_1k;
        else
            intrinsic = wide ? llvm::Intrinsic::amdgcn_mfma_f32_16x16x32_bf16
                             : llvm::Intrinsic::amdgcn_mfma_f32_16x16x16bf16_1k;
    } else if (instruction == matrix_instruction::mfma_32x32x8) {
        intrinsic = llvm::Intrinsic::amdgcn_mfma_f32_32x32x8f16;
    } else {
        intrinsic = instruction == matrix_instruction::mfma_32
            ? llvm::Intrinsic::amdgcn_mfma_f32_16x16x32_f16
            : llvm::Intrinsic::amdgcn_mfma_f32_16x16x16f16;
    }
    // SourceSwap maps the intrinsic's accumulator columns to the GEMM rows.
    return ir.CreateIntrinsic(intrinsic, {}, {b, a, accumulator, zero, zero, zero});
}

llvm::Value* emit_reduction(ir_builder& ir, const extents& size, const traversal& lane,
                            const matrix_view& a, const matrix_view& b, const split_plan* split,
                            wmma_staging staging, kernel::ab_format format)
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
    const auto [a_values, b_values] = emit_operands(ir, size, lane, a, b, k_tile, staging);
    llvm::Value* next;
    switch (lane.instruction) {
    case matrix_instruction::wmma_32:
        next = emit_wave32_wmma(ir, {a_values, b_values}, accumulator, lane.output_rows_contiguous());
        break;
    case matrix_instruction::wmma_16:
    case matrix_instruction::wmma_16_gfx12:
        next = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_wmma_f32_16x16x16_f16,
            {accumulator_type, a_values->getType()}, {b_values, a_values, accumulator});
        break;
    case matrix_instruction::mfma_32:
    case matrix_instruction::mfma_32x32x8:
        throw std::invalid_argument("This MFMA instruction requires the LDS reduction");
    case matrix_instruction::mfma:
        next = emit_mfma(ir, lane.instruction, format, {a_values, b_values}, accumulator);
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

namespace {

constexpr unsigned wmma_accumulator_elements = 8;

wmma_operand_fragments fetch_wmma_fragments(ir_builder& ir, const extents& size, const traversal& lane,
                                            const matrix_view& a, const matrix_view& b,
                                            llvm::Value* k_tile, wmma_staging staging = {}) {
    wmma_operand_fragments fragments{};
    unsigned first_row = 0;
    if (lane.wave_fragments.columns == 1) {
        const auto initial = emit_operands(ir, size, lane, a, b, k_tile, staging);
        fragments = {{initial.a}, {initial.b}};
        first_row = 1;
    }
    auto* word = ir.getInt64Ty();
    for (unsigned i = first_row; i < lane.wave_fragments.rows; ++i) {
        const auto next = output_fragment(ir, lane, i * lane.wave_fragments.columns);
        auto* first_k = ir.CreateAdd(k_tile, ir.CreateZExt(lane.k_lane, word));
        auto* limit = ir.CreateZExt(size.k, word);
        const auto address = locate_a_fragment(ir, next.row, a.stride, staging.operands.a);
        auto* valid = ir.CreateICmpULT(next.row, size.m);
        fragments.a[i] = staging.wide_a
            ? load_gfx1250_a(ir, a.base, first_k, k_tile, limit, address.offset, valid)
            : load_scalar_a_fragment(ir, a.base, first_k, limit, address, valid, 16, 8,
                                     staging.operands == kernel::operand_layout{});
    }
    if (lane.wave_fragments.columns == 1)
        return fragments;
    auto* first_k = ir.CreateAdd(k_tile, ir.CreateZExt(lane.k_lane, word));
    auto* limit = ir.CreateZExt(size.k, word);
    if (staging.b.active()) {
        auto* valid = ir.CreateICmpULT(lane.operand_column, size.n);
        fragments.b = load_gfx1250_b(ir, size, lane, b, k_tile, first_k, limit, valid, staging);
    } else {
        auto* stride = ir.CreateZExt(b.stride, word);
        for (unsigned j = 0; j < lane.wave_fragments.columns; ++j) {
            const auto next = output_fragment(ir, lane, j);
            auto* column = ir.CreateZExt(next.operand_column, word);
            auto* valid = ir.CreateICmpULT(next.operand_column, size.n);
            fragments.b[j] = load_scalar_b_fragment(ir, b.base, first_k, limit, column, stride,
                                                    valid, 16, 8, staging.operands.b);
        }
    }
    return fragments;
}

wmma_operand_fragments fetch_wmma_tensor_pair(ir_builder& ir, const extents& size, const traversal& lane,
                                               const matrix_view& a, const matrix_view& b,
                                               llvm::Value* k_tile, wmma_staging staging) {
    auto* function = ir.GetInsertBlock()->getParent();
    const auto block = [&](llvm::StringRef name) {
        return llvm::BasicBlock::Create(ir.getContext(), name, function);
    };
    auto* dma = block("operands.tensor");
    auto* scalar = block("operands.scalar");
    auto* refill = block("operands.tensor.refill");
    auto* consume = block("operands.tensor.consume");
    auto* join = block("operands.ready");

    auto* word = ir.getInt64Ty();
    const auto depth = staging.tensor_b_panel_k;
    const auto mask = std::uint64_t{depth} - 1;
    auto* local_k = ir.CreateAnd(k_tile, ir.getInt64(mask));
    auto* panel_k = ir.CreateAnd(k_tile, ir.getInt64(~mask));
    auto* tile_row = ir.CreateMul(ir.CreateZExt(lane.tile_x, word), ir.getInt64(staging.a_rows));
    auto* tile_column = ir.CreateMul(ir.CreateZExt(lane.tile_y, word), ir.getInt64(staging.b.panel.columns));
    const auto a_panel = describe_tensor_panel(ir, a, tile_row, panel_k, staging.a_rows, depth, staging.operands.a);
    const auto b_panel = describe_tensor_panel(ir, b, tile_column, panel_k, staging.b.panel.columns, depth,
                                               staging.operands.b);
    auto* a_min_stride = staging.operands.a == kernel::contiguous_axis::reduction ? size.k : size.m;
    auto* b_min_stride = staging.operands.b == kernel::contiguous_axis::reduction ? size.k : size.n;

    const auto full = [&](llvm::Value* start, unsigned count, llvm::Value* limit) {
        return ir.CreateICmpULE(ir.CreateAdd(start, ir.getInt64(count)), ir.CreateZExt(limit, word));
    };
    const auto eligible = [&](const tensor_panel_source& panel, llvm::Value* min_stride) {
        auto* basemod = ir.CreateAnd(panel.base, 15);
        auto* stridemod = ir.CreateAnd(panel.stride, wmma_fragment_width - 1);
        auto* aligned = ir.CreateICmpEQ(ir.CreateOr(basemod, stridemod), ir.getInt64(0));
        auto* enough_stride = ir.CreateICmpUGE(panel.stride, ir.CreateZExt(min_stride, word));
        return ir.CreateAnd(aligned, ir.CreateAnd(enough_stride, tensor_panel_last_byte_fits(ir, panel)));
    };
    auto* full_depth = ir.CreateICmpEQ(ir.CreateURem(size.k, ir.getInt32(depth)), ir.getInt32(0));
    auto* full_tile = ir.CreateAnd(full(tile_row, staging.a_rows, size.m),
                                   full(tile_column, staging.b.panel.columns, size.n));
    const bool clipped_k = staging.tensor_clip_k;
    auto* complete_k = clipped_k ? ir.CreateICmpULT(panel_k, ir.CreateZExt(size.k, word))
                                 : ir.CreateAnd(full_depth, full(panel_k, depth, size.k));
    const bool clip_spatial = staging.tensor_clip_spatial;
    auto* nonempty_tile = clip_spatial
        ? ir.CreateAnd(ir.CreateICmpULT(tile_row, ir.CreateZExt(size.m, word)),
                       ir.CreateICmpULT(tile_column, ir.CreateZExt(size.n, word))) : full_tile;
    auto* complete = ir.CreateAnd(nonempty_tile, complete_k);
    ir.CreateCondBr(ir.CreateAnd(complete, ir.CreateAnd(eligible(a_panel, a_min_stride), eligible(b_panel, b_min_stride))),
                    dma, scalar);

    ir.SetInsertPoint(dma);
    ir.CreateCondBr(ir.CreateICmpEQ(local_k, ir.getInt64(0)), refill, consume);
    ir.SetInsertPoint(refill);
    emit_workgroup_barrier(ir, workgroup_memory::lds);
    std::array panels{tensor_copy_to(ir, a_panel, staging.tensor_a_storage),
                      tensor_copy_to(ir, b_panel, staging.b.panel.storage)};
    const auto valid_extent = [&](llvm::Value* extent, llvm::Value* origin, unsigned tile) {
        auto* remaining = ir.CreateSub(extent, ir.CreateTrunc(origin, ir.getInt32Ty()));
        return ir.CreateIntrinsic(llvm::Intrinsic::umin, {ir.getInt32Ty()}, {remaining, ir.getInt32(tile)});
    };
    using kernel::contiguous_axis;
    const auto set_clip = [](tensor_panel_copy& panel, contiguous_axis contiguous,
                             contiguous_axis clipped_axis, llvm::Value* extent) {
        (contiguous == clipped_axis ? panel.clipped_width : panel.clipped_height) = extent;
    };
    if (clipped_k) {
        auto* valid_depth = valid_extent(size.k, panel_k, depth);
        set_clip(panels[0], staging.operands.a, contiguous_axis::reduction, valid_depth);
        set_clip(panels[1], staging.operands.b, contiguous_axis::reduction, valid_depth);
    }
    if (clip_spatial) {
        set_clip(panels[0], staging.operands.a, contiguous_axis::free,
                 valid_extent(size.m, tile_row, staging.a_rows));
        set_clip(panels[1], staging.operands.b, contiguous_axis::free,
                 valid_extent(size.n, tile_column, staging.b.panel.columns));
    }
    publish_tensor_wmma(ir, panels, staging);
    ir.CreateBr(consume);

    ir.SetInsertPoint(consume);
    wmma_operand_fragments fragments{};
    fragments.a = read_tensor_wmma_a(ir, lane, staging, tile_row, local_k);
    fragments.b = read_published_wmma_b(ir, lane, tile_column, ir.CreateZExt(lane.operand_column, word), staging,
                                        local_k);
    ir.CreateBr(join);

    ir.SetInsertPoint(scalar);
    wmma_staging fallback;
    fallback.operands = staging.operands;
    const auto scalar_fragments = fetch_wmma_fragments(ir, size, lane, a, b, k_tile, fallback);
    auto* scalar_done = ir.GetInsertBlock();
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    const auto select = [&](llvm::Value* staged, llvm::Value* old) {
        auto* phi = ir.CreatePHI(staged->getType(), 2);
        phi->addIncoming(staged, consume);
        phi->addIncoming(old, scalar_done);
        return phi;
    };
    for (unsigned i = 0; i < lane.wave_fragments.rows; ++i)
        fragments.a[i] = select(fragments.a[i], scalar_fragments.a[i]);
    for (unsigned i = 0; i < lane.wave_fragments.columns; ++i)
        fragments.b[i] = select(fragments.b[i], scalar_fragments.b[i]);
    return fragments;
}

llvm::Value* update_wmma_fragments(ir_builder& ir, const traversal& lane,
                                     const wmma_operand_fragments& values, llvm::Value* accumulator) {
    if (lane.wave_fragments.size() == 1)
        return emit_wave32_wmma(ir, {values.a[0], values.b[0]}, accumulator, lane.output_rows_contiguous());
    auto* vector = accumulator->getType();
    llvm::Value* result = llvm::PoisonValue::get(vector);
    for (unsigned i = 0; i < lane.wave_fragments.rows; ++i) {
        for (unsigned j = 0; j < lane.wave_fragments.columns; ++j) {
            const auto fragment = i * lane.wave_fragments.columns + j;
            auto* prior = accumulator_fragment(ir, accumulator, fragment, wmma_accumulator_elements);
            auto* next = emit_wave32_wmma(ir, {values.a[i], values.b[j]}, prior, lane.output_rows_contiguous());
            result = ir.CreateInsertVector(vector, result, next, ir.getInt64(fragment * wmma_accumulator_elements));
        }
    }
    return result;
}

struct aligned_wmma_operands {
    llvm::Value* a_row;
    llvm::Value* b_stride;
    llvm::Value* b_tile_column;
    llvm::Value* b_wave_column;
    llvm::Value* thread;
};

llvm::Value* emit_wmma_pipeline(ir_builder& ir, const extents& size, const traversal& lane,
                               const matrix_view& a, const matrix_view& b, const split_plan& split,
                               wmma_staging staging, kernel::global_read_prefetch prefetch)
{
    auto* entry = ir.GetInsertBlock();
    auto* function = entry->getParent();
    const auto block = [&](llvm::StringRef name) {
        return llvm::BasicBlock::Create(ir.getContext(), name, function);
    };
    const bool two_ahead = prefetch == kernel::global_read_prefetch::two_blocks_ahead;
    auto* initial = block("wmma.initial");
    auto* loop = block("wmma.pipeline");
    auto* done = block("wmma.done");
    auto* accumulator_type = llvm::FixedVectorType::get(
        ir.getFloatTy(), wmma_accumulator_elements * lane.wave_fragments.size());
    auto* zero = llvm::Constant::getNullValue(accumulator_type);

    const auto fetch_fragments = [&](llvm::Value* k_tile) {
        if (staging.tensor_a_storage)
            return fetch_wmma_tensor_pair(ir, size, lane, a, b, k_tile, staging);
        return fetch_wmma_fragments(ir, size, lane, a, b, k_tile, staging);
    };

    const auto fetch_if_active = [&](const reduction_step& step, llvm::StringRef name) {
        auto* skipped = ir.GetInsertBlock();
        auto* fetch = block(name);
        auto* ready = block("wmma.operands.ready");
        ir.CreateCondBr(step.active, fetch, ready);

        ir.SetInsertPoint(fetch);
        auto values = fetch_fragments(step.k_tile);
        auto* fetched = ir.GetInsertBlock();
        ir.CreateBr(ready);

        ir.SetInsertPoint(ready);
        const auto merge = [&](llvm::Value* value) {
            auto* phi = ir.CreatePHI(value->getType(), 2);
            phi->addIncoming(value, fetched);
            // Once a step is inactive, subsequent steps stay inactive.
            phi->addIncoming(llvm::PoisonValue::get(value->getType()), skipped);
            return phi;
        };
        for (unsigned i = 0; i < lane.wave_fragments.rows; ++i)
            values.a[i] = merge(values.a[i]);
        for (unsigned j = 0; j < lane.wave_fragments.columns; ++j)
            values.b[j] = merge(values.b[j]);
        return values;
    };

    const auto first = emit_reduction_step(ir, split, ir.getInt64(0));
    ir.CreateCondBr(first.active, initial, done);
    ir.SetInsertPoint(initial);
    const auto first_values = fetch_fragments(first.k_tile);
    wmma_operand_fragments second_values{};
    if (two_ahead) {
        const auto second = emit_reduction_step(ir, split, ir.getInt64(1));
        second_values = fetch_if_active(second, "wmma.prefetch.initial");
    }
    auto* primed = ir.GetInsertBlock();
    ir.CreateBr(loop);

    ir.SetInsertPoint(loop);
    auto* index = ir.CreatePHI(ir.getInt64Ty(), 2, "wmma.index");
    index->addIncoming(ir.getInt64(0), primed);
    auto* accumulator = ir.CreatePHI(accumulator_type, 2, "wmma.accumulator");
    accumulator->addIncoming(zero, primed);
    const auto carry = [&](llvm::Value* value) {
        auto* phi = ir.CreatePHI(value->getType(), 2, "wmma.carried");
        phi->addIncoming(value, primed);
        return phi;
    };
    auto carry_tile = [&](const wmma_operand_fragments& tile) {
        wmma_operand_fragments values{};
        for (unsigned i = 0; i < lane.wave_fragments.rows; ++i)
            values.a[i] = carry(tile.a[i]);
        for (unsigned j = 0; j < lane.wave_fragments.columns; ++j)
            values.b[j] = carry(tile.b[j]);
        return values;
    };
    auto current = carry_tile(first_values);
    auto next = two_ahead ? carry_tile(second_values) : wmma_operand_fragments{};
    auto* next_index = ir.CreateAdd(index, ir.getInt64(1));
    const auto upcoming = emit_reduction_step(ir, split, next_index);
    const auto lookahead = two_ahead
        ? emit_reduction_step(ir, split, ir.CreateAdd(index, ir.getInt64(2))) : upcoming;
    const auto queued = fetch_if_active(lookahead, "wmma.prefetch");
    auto* updated = update_wmma_fragments(ir, lane, current, accumulator);
    auto* computed = ir.GetInsertBlock();
    ir.CreateCondBr(upcoming.active, loop, done);

    index->addIncoming(next_index, computed);
    accumulator->addIncoming(updated, computed);
    auto move_to = [&](const wmma_operand_fragments& from, const wmma_operand_fragments& to) {
        for (unsigned i = 0; i < lane.wave_fragments.rows; ++i)
            llvm::cast<llvm::PHINode>(to.a[i])->addIncoming(from.a[i], computed);
        for (unsigned j = 0; j < lane.wave_fragments.columns; ++j)
            llvm::cast<llvm::PHINode>(to.b[j])->addIncoming(from.b[j], computed);
    };
    move_to(two_ahead ? next : queued, current);
    if (two_ahead)
        move_to(queued, next);

    ir.SetInsertPoint(done);
    auto* result = ir.CreatePHI(accumulator_type, 2);
    result->addIncoming(zero, entry);
    result->addIncoming(updated, computed);
    return result;
}

llvm::Value* emit_aligned_wmma_pipeline(ir_builder& ir, const extents& size, const traversal& lane,
                                       const matrix_view& a, const matrix_view& b,
                                       const split_plan& split, wmma_staging staging,
                                       kernel::global_read_prefetch prefetch,
                                       const aligned_wmma_operands& aligned,
                                       bool full_block_addressing, wmma_tile a_panel)
{
    const unsigned group_size = 1 + static_cast<unsigned>(prefetch);
    auto* entry = ir.GetInsertBlock();
    auto* function = entry->getParent();
    const auto block = [&](llvm::StringRef name) {
        return llvm::BasicBlock::Create(ir.getContext(), name, function);
    };
    auto* loop = block("wmma.aligned.loop");
    auto* batch = block("wmma.aligned.prefetch");
    auto* drain = block("wmma.aligned.drain");
    auto* remaining = block("wmma.aligned.remaining");
    auto* tail = block("wmma.aligned.tail");
    auto* masked = split.depth_u == split.matrix_k ? block("wmma.aligned.masked") : nullptr;
    auto* done = block("wmma.aligned.done");
    auto* word = ir.getInt64Ty();
    auto* full_blocks = ir.CreateZExt(split.full_blocks, word);
    auto* steps_per_block = ir.getInt64(split.depth_u / split.matrix_k);
    auto* steps = ir.CreateMul(full_blocks, steps_per_block);
    const auto full_k_tile = [&](llvm::Value* step) {
        // The full-group and drain branches already cover only full K steps.
        if (full_block_addressing)
            return emit_full_reduction_k_tile(ir, split, step, steps_per_block, full_blocks);
        return emit_reduction_step(ir, split, step).k_tile;
    };
    auto* k_lane = ir.CreateZExt(lane.k_lane, word);
    auto* acc_type = llvm::FixedVectorType::get(
        ir.getFloatTy(), wmma_accumulator_elements * lane.wave_fragments.size());
    auto* zero = llvm::Constant::getNullValue(acc_type);
    auto* tile_row = a_panel.storage
        ? ir.CreateMul(ir.CreateZExt(lane.tile_x, word), ir.getInt64(staging.a_rows)) : nullptr;
    const auto load = [&](llvm::Value* k_tile) {
        wmma_operand_fragments values{};
        if (a_panel.storage) {
            values.a[0] = load_wmma_tile_slice(ir, a, ir.CreateZExt(a.stride, word),
                                              tile_row, k_tile, aligned.thread, a_panel);
        } else {
            auto* k = ir.CreateAdd(k_tile, k_lane);
            auto* row_and_k = ir.CreateAdd(aligned.a_row, k);
            for (unsigned i = 0; i < lane.wave_fragments.rows; ++i) {
                auto* offset = row_and_k;
                if (i) {
                    auto* delta = ir.CreateMul(ir.getInt64(i * wmma_tile_rows), ir.CreateZExt(a.stride, word));
                    offset = ir.CreateAdd(offset, delta);
                }
                auto* address = ir.CreateGEP(ir.getHalfTy(), a.base, offset);
                values.a[i] = load_aligned_k_fragment(ir, address);
            }
        }
        values.b = load_wmma_b_fragments(ir, lane, b, k_tile, aligned.b_tile_column, aligned.b_stride,
                                         aligned.thread, staging.b);
        return values;
    };
    const auto consume = [&](wmma_operand_fragments values, llvm::Value* acc) {
        values = gather_wmma_tiles(ir, lane, values, aligned.thread, aligned.b_tile_column,
                                   aligned.b_wave_column, staging, workgroup_memory::lds, a_panel, tile_row);
        return update_wmma_fragments(ir, lane, values, acc);
    };

    ir.CreateBr(loop);
    ir.SetInsertPoint(loop);
    auto* index = ir.CreatePHI(word, 2, "wmma.aligned.index");
    auto* accumulator = ir.CreatePHI(acc_type, 2, "wmma.aligned.accumulator");
    index->addIncoming(ir.getInt64(0), entry);
    accumulator->addIncoming(zero, entry);
    auto* group_end = ir.CreateAdd(index, ir.getInt64(group_size));
    ir.CreateCondBr(ir.CreateICmpULE(group_end, steps), batch, drain);

    ir.SetInsertPoint(batch);
    std::array<wmma_operand_fragments, 3> pending;
    const auto schedule_boundary = [&] {
        ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_sched_barrier, {}, {ir.getInt32(0)});
    };
    for (unsigned i = 0; i < group_size; ++i) {
        pending[i] = load(full_k_tile(ir.CreateAdd(index, ir.getInt64(i))));
        // LLVM can then wait for the oldest load group while leaving younger groups in flight.
        schedule_boundary();
    }
    llvm::Value* updated = accumulator;
    for (unsigned i = 0; i < group_size; ++i) {
        updated = consume(pending[i], updated);
        // The next LDS publication would otherwise be scheduled above the current WMMA.
        if (i + 1 < group_size)
            schedule_boundary();
    }
    ir.CreateBr(loop);
    index->addIncoming(group_end, batch);
    accumulator->addIncoming(updated, batch);

    ir.SetInsertPoint(drain);
    auto* tail_index = ir.CreatePHI(word, 2, "wmma.drain.index");
    auto* tail_acc = ir.CreatePHI(acc_type, 2, "wmma.drain.accumulator");
    tail_index->addIncoming(index, loop);
    tail_acc->addIncoming(accumulator, loop);
    ir.CreateCondBr(ir.CreateICmpULT(tail_index, steps), remaining, tail);

    // Full blocks left after the last group use the same aligned loads.
    ir.SetInsertPoint(remaining);
    auto* full_result = consume(load(full_k_tile(tail_index)), tail_acc);
    auto* tail_next = ir.CreateAdd(tail_index, ir.getInt64(1));
    ir.CreateBr(drain);
    tail_index->addIncoming(tail_next, remaining);
    tail_acc->addIncoming(full_result, remaining);

    ir.SetInsertPoint(tail);
    // Multi-step blocks enter the aligned path only if DepthU divides K.
    if (!masked) {
        ir.CreateBr(done);
        ir.SetInsertPoint(done);
        return tail_acc;
    }
    const auto tail_step = emit_reduction_step(ir, split, steps);
    ir.CreateCondBr(tail_step.active, masked, done);
    ir.SetInsertPoint(masked);
    auto* masked_result = update_wmma_fragments(
        ir, lane, fetch_wmma_fragments(ir, size, lane, a, b, tail_step.k_tile), tail_acc);
    auto* masked_end = ir.GetInsertBlock();
    ir.CreateBr(done);

    ir.SetInsertPoint(done);
    auto* result = ir.CreatePHI(acc_type, 2);
    result->addIncoming(tail_acc, tail);
    result->addIncoming(masked_result, masked_end);
    return result;
}

llvm::Value* emit_wmma_depth_panels(ir_builder& ir, const extents& size, const traversal& lane,
                                   const matrix_view& a, const matrix_view& b, const split_plan& split,
                                   wmma_staging staging, kernel::global_read_prefetch prefetch) {
    auto* entry = ir.GetInsertBlock();
    auto* function = entry->getParent();
    const auto block = [&](llvm::StringRef name) {
        return llvm::BasicBlock::Create(ir.getContext(), name, function);
    };
    auto* loop = block("wmma.depth.block");
    auto* fallback = block("wmma.depth.guarded");
    auto* done = block("wmma.depth.done");
    auto* word = ir.getInt64Ty();
    const auto depth = staging.tensor_b_panel_k;
    const auto steps = depth / split.matrix_k;
    const bool overlap = staging.tensor_schedule == tensor_depth_schedule::two_banks;
    auto* full_blocks = ir.CreateZExt(split.full_blocks, word);
    auto* k_limit = ir.CreateZExt(size.k, word);
    auto* last_k = ir.CreateSub(k_limit, ir.getInt64(1));
    auto* tile_row = ir.CreateMul(ir.CreateZExt(lane.tile_x, word), ir.getInt64(staging.a_rows));
    auto* tile_column = ir.CreateMul(ir.CreateZExt(lane.tile_y, word), ir.getInt64(staging.b.panel.columns));
    auto* wave_column = ir.CreateZExt(lane.operand_column, word);
    const auto last_a = describe_tensor_panel(ir, a, tile_row, last_k, staging.a_rows, 1, staging.operands.a);
    const auto last_b = describe_tensor_panel(ir, b, tile_column, last_k, staging.b.panel.columns, 1,
                                              staging.operands.b);
    auto* a_min_stride = staging.operands.a == kernel::contiguous_axis::reduction ? k_limit : ir.CreateZExt(size.m, word);
    auto* b_min_stride = staging.operands.b == kernel::contiguous_axis::reduction ? size.k : size.n;
    const auto fits = [&](const tensor_panel_source& panel, llvm::Value* stride_limit) {
        auto* unaligned = ir.CreateOr(ir.CreateAnd(panel.base, 15), ir.CreateAnd(panel.stride, 7));
        auto* aligned = ir.CreateICmpEQ(unaligned, ir.getInt64(0));
        auto* enough_stride = ir.CreateICmpUGE(panel.stride, stride_limit);
        return ir.CreateAnd(aligned, ir.CreateAnd(enough_stride, tensor_panel_last_byte_fits(ir, panel)));
    };
    auto* full_m = ir.CreateICmpULE(ir.CreateAdd(tile_row, ir.getInt64(staging.a_rows)), ir.CreateZExt(size.m, word));
    auto* full_n = ir.CreateICmpULE(ir.CreateAdd(tile_column, ir.getInt64(staging.b.panel.columns)),
                                   ir.CreateZExt(size.n, word));
    auto* full_depth = ir.CreateICmpEQ(ir.CreateURem(size.k, ir.getInt32(depth)), ir.getInt32(0));
    auto* nonempty = ir.CreateICmpNE(full_blocks, ir.getInt64(0));
    auto* full = ir.CreateAnd(ir.CreateAnd(full_m, full_n), ir.CreateAnd(full_depth, nonempty));
    auto* representable = ir.CreateAnd(fits(last_a, a_min_stride), fits(last_b, ir.CreateZExt(b_min_stride, word)));

    const auto slots = [&](llvm::Value* index) {
        auto bank = staging;
        if (overlap) {
            auto* number = ir.CreateAnd(index, ir.getInt64(1));
            auto* offset = ir.CreateMul(number, ir.getInt64(std::uint64_t{depth} *
                (staging.a_rows + staging.b.panel.columns)));
            auto* half = ir.getHalfTy();
            bank.tensor_a_storage = ir.CreateGEP(half, staging.tensor_a_storage, offset);
            bank.b.panel.storage = ir.CreateGEP(half, staging.b.panel.storage, offset);
        }
        return bank;
    };
    const auto start_panel = [&](llvm::Value* index, tensor_publication action) {
        auto* panel_k = emit_full_reduction_k_tile(ir, split, ir.CreateMul(index, ir.getInt64(steps)),
                                                   ir.getInt64(steps), full_blocks);
        const auto panel_a = staging.operands.a == kernel::contiguous_axis::reduction
            ? tensor_panel_source{last_a.base, last_a.stride, tile_row, panel_k, depth, staging.a_rows}
            : tensor_panel_source{last_a.base, last_a.stride, panel_k, tile_row, staging.a_rows, depth};
        const auto panel_b = staging.operands.b == kernel::contiguous_axis::reduction
            ? tensor_panel_source{last_b.base, last_b.stride, tile_column, panel_k, depth, staging.b.panel.columns}
            : tensor_panel_source{last_b.base, last_b.stride, panel_k, tile_column, staging.b.panel.columns, depth};
        const auto bank = slots(index);
        if (!overlap)
            emit_workgroup_barrier(ir, workgroup_memory::lds);
        const std::array panels{tensor_copy_to(ir, panel_a, bank.tensor_a_storage),
                                tensor_copy_to(ir, panel_b, bank.b.panel.storage)};
        publish_tensor_wmma(ir, panels, bank, action);
    };

    auto* first = overlap ? block("wmma.depth.first") : loop;
    ir.CreateCondBr(ir.CreateAnd(full, representable), first, fallback);
    auto* predecessor = entry;
    if (overlap) {
        ir.SetInsertPoint(first);
        start_panel(ir.getInt64(0), tensor_publication::synchronous);
        predecessor = ir.GetInsertBlock();
        ir.CreateBr(loop);
    }

    ir.SetInsertPoint(loop);
    auto* index = ir.CreatePHI(word, 2, "wmma.depth.index");
    index->addIncoming(ir.getInt64(0), predecessor);
    auto* acc_type = llvm::FixedVectorType::get(ir.getFloatTy(), wmma_accumulator_elements * lane.wave_fragments.size());
    auto* accumulator = ir.CreatePHI(acc_type, 2, "wmma.depth.accumulator");
    accumulator->addIncoming(llvm::Constant::getNullValue(acc_type), predecessor);
    llvm::Value* next = nullptr;
    llvm::Value* more = nullptr;
    if (overlap) {
        next = ir.CreateAdd(index, ir.getInt64(1));
        more = ir.CreateICmpULT(next, full_blocks);
        auto* prefetch_next = block("wmma.depth.prefetch");
        auto* consume = block("wmma.depth.consume");
        ir.CreateCondBr(more, prefetch_next, consume);
        ir.SetInsertPoint(prefetch_next);
        start_panel(next, tensor_publication::begin);
        ir.CreateBr(consume);
        ir.SetInsertPoint(consume);
    } else {
        start_panel(index, tensor_publication::synchronous);
    }

    // A prefetched pair writes the other bank while the waves read this bank.
    const auto bank = slots(index);
    llvm::Value* updated = accumulator;
    for (unsigned step = 0; step < steps; ++step) {
        auto* local_k = ir.getInt64(step * split.matrix_k);
        wmma_operand_fragments fragments{
            read_tensor_wmma_a(ir, lane, bank, tile_row, local_k),
            read_published_wmma_b(ir, lane, tile_column, wave_column, bank, local_k),
        };
        updated = update_wmma_fragments(ir, lane, fragments, updated);
    }
    auto* loop_end = ir.GetInsertBlock();
    if (overlap) {
        auto* complete = block("wmma.depth.complete");
        ir.CreateCondBr(more, complete, done);
        ir.SetInsertPoint(complete);
        // This publishes the new bank and proves the old bank is free to reuse.
        publish_tensor_wmma(ir, {}, staging, tensor_publication::finish);
        auto* published = ir.GetInsertBlock();
        index->addIncoming(next, published);
        accumulator->addIncoming(updated, published);
        ir.CreateBr(loop);
    } else {
        next = ir.CreateAdd(index, ir.getInt64(1));
        index->addIncoming(next, loop_end);
        accumulator->addIncoming(updated, loop_end);
        ir.CreateCondBr(ir.CreateICmpULT(next, full_blocks), loop, done);
    }

    ir.SetInsertPoint(fallback);
    // Preserve the former per-step eligibility for edges, tails and addresses
    // for which only a prefix of panels fits in the descriptor.
    auto* guarded = emit_wmma_pipeline(ir, size, lane, a, b, split, staging, prefetch);
    auto* fallback_end = ir.GetInsertBlock();
    ir.CreateBr(done);

    ir.SetInsertPoint(done);
    auto* result = ir.CreatePHI(acc_type, 2);
    result->addIncoming(updated, loop_end);
    result->addIncoming(guarded, fallback_end);
    return result;
}

}

llvm::Value* emit_wmma_prefetched_reduction(ir_builder& ir, const extents& size,
                                           const traversal& lane, const matrix_view& a,
                                           const matrix_view& b, const split_plan& split,
                                           wmma_staging staging, kernel::global_read_prefetch prefetch,
                                           bool full_block_addressing, bool full_depth_only, wmma_tile a_panel)
{
    if (staging.tensor_schedule != tensor_depth_schedule::guarded_steps)
        return emit_wmma_depth_panels(ir, size, lane, a, b, split, staging, prefetch);
    if (!staging.wide_a || !staging.b.active() || (split.depth_u != split.matrix_k && !full_depth_only))
        return emit_wmma_pipeline(ir, size, lane, a, b, split, staging, prefetch);

    auto* function = ir.GetInsertBlock()->getParent();
    auto& context = ir.getContext();
    auto* wide = llvm::BasicBlock::Create(context, "wmma.full.tile", function);
    auto* guarded = llvm::BasicBlock::Create(context, "wmma.guarded.tile", function);
    auto* done = llvm::BasicBlock::Create(context, "wmma.tile.done", function);
    auto* word = ir.getInt64Ty();
    const auto tile_end = [&](llvm::Value* tile, unsigned width) {
        return ir.CreateMul(ir.CreateAdd(ir.CreateZExt(tile, word), ir.getInt64(1)), ir.getInt64(width));
    };
    auto* full_m = ir.CreateICmpULE(tile_end(lane.tile_x, staging.a_rows), ir.CreateZExt(size.m, word));
    auto* full_n = ir.CreateICmpULE(tile_end(lane.tile_y, staging.b.panel.columns), ir.CreateZExt(size.n, word));
    auto* bases = ir.CreateOr(ir.CreatePtrToInt(a.base, word), ir.CreatePtrToInt(b.base, word));
    auto* aligned_bases = ir.CreateICmpEQ(ir.CreateAnd(bases, 15), ir.getInt64(0));
    auto* aligned_strides = ir.CreateICmpEQ(ir.CreateAnd(ir.CreateOr(a.stride, b.stride),
                                                        wmma_fragment_width - 1), ir.getInt32(0));
    // Branch on whole-workgroup facts so every wave takes the same LDS path.
    auto* full_tile = ir.CreateAnd(full_m, full_n);
    if (full_depth_only) {
        auto* remaining_k = ir.CreateURem(size.k, ir.getInt32(split.depth_u));
        full_tile = ir.CreateAnd(full_tile, ir.CreateICmpEQ(remaining_k, ir.getInt32(0)));
    }
    ir.CreateCondBr(ir.CreateAnd(full_tile, ir.CreateAnd(aligned_bases, aligned_strides)), wide, guarded);

    ir.SetInsertPoint(wide);
    const aligned_wmma_operands aligned{
        ir.CreateMul(ir.CreateZExt(lane.row, word), ir.CreateZExt(a.stride, word)),
        ir.CreateZExt(b.stride, word),
        ir.CreateMul(ir.CreateZExt(lane.tile_y, word), ir.getInt64(staging.b.panel.columns)),
        ir.CreateZExt(lane.operand_column, word),
        ir.CreateZExt(staging.workitem, word),
    };
    auto* wide_result = emit_aligned_wmma_pipeline(ir, size, lane, a, b, split, staging, prefetch, aligned,
                                                   full_block_addressing || full_depth_only, a_panel);
    auto* wide_end = ir.GetInsertBlock();
    ir.CreateBr(done);

    ir.SetInsertPoint(guarded);
    wmma_staging scalar;
    scalar.operands = staging.operands;
    auto* guarded_result = emit_wmma_pipeline(ir, size, lane, a, b, split,
                                              full_depth_only ? scalar : staging, prefetch);
    auto* guarded_end = ir.GetInsertBlock();
    ir.CreateBr(done);

    ir.SetInsertPoint(done);
    auto* result = ir.CreatePHI(wide_result->getType(), 2);
    result->addIncoming(wide_result, wide_end);
    result->addIncoming(guarded_result, guarded_end);
    return result;
}

}
