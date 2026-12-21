// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "generation.hpp"

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>

namespace tensilelite::codegen::llvm_ordinary {

using ir_builder = llvm::IRBuilder<>;

enum class kernarg_abi { release_v2 = 2, standalone_v3 = 3 };

struct extents {
    llvm::Value *m, *n, *k, *batches;
};

struct matrix {
    llvm::Value *base, *stride, *batch_stride;
};

struct matrix_view {
    llvm::Value *base, *stride;
};

struct output_parameters {
    llvm::Value *alpha, *beta, *scale, *bias;
    llvm::Value *bias_type, *bias_stride;
    llvm::Value *activation, *activation_alpha, *activation_beta;
    llvm::Value* scalar_scale_a = nullptr;
    llvm::Value* scalar_scale_b = nullptr;
};

struct arguments {
    llvm::Value *header, *packed_gsu;
    extents size;
    matrix a, b, c, d;
    output_parameters output;
};

enum class matrix_instruction { mfma, mfma_32, mfma_32x32x8, wmma_16, wmma_16_gfx12, wmma_32 };

constexpr matrix_instruction matrix_instruction_for(kernel::target processor, unsigned matrix_k = 16) {
    switch (processor) {
    case kernel::target::gfx90a:
    case kernel::target::gfx942:
        return matrix_k == 8 ? matrix_instruction::mfma_32x32x8 : matrix_instruction::mfma;
    case kernel::target::gfx950:
        return matrix_k == 32 ? matrix_instruction::mfma_32 : matrix_instruction::mfma;
    case kernel::target::gfx1100: return matrix_instruction::wmma_16;
    case kernel::target::gfx1200:
    case kernel::target::gfx1201: return matrix_instruction::wmma_16_gfx12;
    case kernel::target::gfx1250: return matrix_instruction::wmma_32;
    default: return matrix_instruction::mfma;
    }
}

constexpr bool uses_wave32(matrix_instruction instruction) {
    return instruction == matrix_instruction::wmma_16 || instruction == matrix_instruction::wmma_16_gfx12 ||
        instruction == matrix_instruction::wmma_32;
}

constexpr unsigned reduction_width(matrix_instruction instruction) {
    switch (instruction) {
    case matrix_instruction::wmma_32:
    case matrix_instruction::mfma_32: return 32;
    case matrix_instruction::mfma_32x32x8: return 8;
    default: return 16;
    }
}

enum class output_element_axis { contiguous_m, contiguous_n, interleaved_n };

struct traversal {
    llvm::Value *batch, *row, *operand_column, *output_column, *k_lane;
    llvm::Value *split_index, *split_count, *tile_x, *tile_y, *groups_x;
    output_element_axis output_axis = output_element_axis::contiguous_n;
    matrix_instruction instruction = matrix_instruction::mfma;
    kernel::fragment_grid wave_fragments{};

    bool output_rows_contiguous() const { return output_axis == output_element_axis::contiguous_m; }
};

inline constexpr unsigned matrix_fragment_columns = 16;
inline constexpr unsigned mfma_accumulator_elements = 4;
constexpr unsigned matrix_extent(matrix_instruction instruction) {
    return instruction == matrix_instruction::mfma_32x32x8 ? 32 : matrix_fragment_columns;
}

constexpr unsigned accumulator_width(matrix_instruction instruction) {
    return matrix_extent(instruction) * matrix_extent(instruction) / (uses_wave32(instruction) ? 32 : 64);
}

traversal output_fragment(ir_builder& ir, traversal lane, unsigned fragment);
llvm::Value* output_element_offset(ir_builder& ir, const traversal& lane, llvm::Value* element);
llvm::Value* accumulator_fragment(ir_builder& ir, llvm::Value* accumulator, unsigned fragment,
                                  unsigned width = mfma_accumulator_elements);

struct split_plan {
    llvm::Value *first_block, *block_stride, *full_blocks, *tail_start, *tail_elements, *rotation;
    unsigned depth_u;
    unsigned matrix_k;
};

split_plan emit_contiguous_k_range(ir_builder& ir, const kernel::configuration& config,
                                   llvm::Value* effective_k, llvm::Value* begin_block,
                                   llvm::Value* end_block);

struct reduction_step {
    llvm::Value *k_tile, *active;
};

void build_kernel(llvm::Module& module, std::string_view symbol, const kernel::configuration& config,
                  llvm::Function* tile_count = nullptr,
                  kernel::configuration_id id = kernel::configuration_id::k0,
                  kernel::target processor = kernel::target::gfx950);
llvm::Function* create_entry(llvm::Module& module, std::string_view symbol,
                             const kernel::configuration& config, kernel::target processor);
arguments load_arguments(ir_builder& ir, layout_view layout, llvm::Value* kernarg,
                         llvm::Value* header, llvm::Value* packed_gsu,
                         unsigned maximum_alignment = 8,
                         kernel::epilogue_fields epilogue = kernel::epilogue_fields::scale_bias_activation);
llvm::Type* operand_memory_type(ir_builder& ir, kernel::operand_encoding encoding);
llvm::Value* load_operand(ir_builder& ir, llvm::Value* base, llvm::Value* index, llvm::Value* valid,
                          kernel::operand_encoding encoding = kernel::operand_encoding::mfma_operand);
llvm::Value* launch_valid(ir_builder& ir, const arguments& args);
llvm::Value* emit_effective_k(ir_builder& ir, llvm::Value* k, llvm::Value* alpha);
kernel::generated attach_abi(std::string assembly, std::string_view symbol,
                             const kernel::configuration& config, kernel::target processor,
                             kernarg_abi abi);

llvm::Value* emit_xcc_workgroup(ir_builder& ir, llvm::Value* flat_workgroup,
                                llvm::Value* packed_wgm, llvm::Value* num_workgroups);
traversal emit_traversal(ir_builder& ir, const kernel::configuration& config,
                         llvm::Value* flat_workgroup, llvm::Value* workitem,
                         llvm::Value* m, llvm::Value* n,
                         llvm::Value* packed_gsu = nullptr, llvm::Value* packed_wgm = nullptr,
                         llvm::Function* tile_count = nullptr, matrix_instruction instruction = matrix_instruction::mfma);
split_plan emit_split_plan(ir_builder& ir, const kernel::configuration& config,
                           const traversal& lane, llvm::Value* effective_k, llvm::Value* packed_gsu,
                           llvm::Value* packed_stagger = nullptr);
reduction_step emit_reduction_step(ir_builder& ir, const split_plan& split, llvm::Value* step);
struct operands {
    llvm::Value *a, *b;
};

enum class b_tile_read { scalar, lds_transpose, global_transpose };

struct wmma_tile {
    llvm::Value* storage = nullptr;
    unsigned columns = 0;
    unsigned elements_per_thread = 0;
};

struct wmma_b_tile {
    wmma_tile panel;
    b_tile_read read = b_tile_read::scalar;

    bool active() const { return panel.storage || read == b_tile_read::global_transpose; }
};

enum class tensor_depth_schedule { guarded_steps, one_bank, two_banks };
inline constexpr unsigned wmma32_grouped_fragment_axis_limit = 8;

struct wmma_staging {
    bool wide_a = false;
    wmma_b_tile b;
    llvm::Value* workitem = nullptr;
    unsigned a_rows = 0;
    kernel::operand_layout operands{};
    unsigned tensor_b_depth = 0;
    unsigned tensor_b_panel_k = 0;
    llvm::Value* tensor_a_storage = nullptr;
    tensor_depth_schedule tensor_schedule = tensor_depth_schedule::guarded_steps;
    bool tensor_clip_k = false;
    bool tensor_clip_spatial = false;
};

wmma_b_tile create_wmma_b_tile(ir_builder& ir, unsigned columns, unsigned threads,
                               b_tile_read read = b_tile_read::scalar, unsigned buffered_k = 0,
                               unsigned bank_count = 1, unsigned paired_a_rows = 0);
wmma_tile create_wmma_a_tile(ir_builder& ir, unsigned rows, unsigned threads);
enum class workgroup_memory { all, lds };
void emit_workgroup_barrier(ir_builder& ir, workgroup_memory memory = workgroup_memory::all);
llvm::Value* emit_mfma(ir_builder& ir, matrix_instruction instruction, kernel::ab_format format,
                       const operands& input, llvm::Value* accumulator);
operands emit_operands(ir_builder& ir, const extents& size, const traversal& lane,
                       const matrix_view& a, const matrix_view& b, llvm::Value* k_tile, wmma_staging staging = {});
llvm::Value* emit_reduction(ir_builder& ir, const extents& size, const traversal& lane,
                            const matrix_view& a, const matrix_view& b,
                            const split_plan* split = nullptr, wmma_staging staging = {},
                            kernel::ab_format format = kernel::ab_format::f16);
llvm::Value* emit_wmma_prefetched_reduction(ir_builder& ir, const extents& size,
                                           const traversal& lane, const matrix_view& a,
                                           const matrix_view& b, const split_plan& split,
                                           wmma_staging staging, kernel::global_read_prefetch prefetch,
                                           bool full_block_addressing, bool full_depth_only, wmma_tile a_panel);

void emit_output(ir_builder& ir, const extents& size, const traversal& lane,
                 const matrix_view& c, const matrix_view& d,
                 const output_parameters& options, llvm::Value* accumulator,
                 llvm::Type* cd_type, bool enable_bf16_bias, kernel::output_element_loop loop_policy);
llvm::Value* output_reads_c(ir_builder& ir, llvm::Value* beta);
llvm::Value* aligned_simple_fp32_output(ir_builder& ir, const matrix_view& c, const matrix_view& d,
                                        const output_parameters& options);
void emit_aligned_fp32_rows(ir_builder& ir, const traversal& lane, const matrix_view& c, const matrix_view& d,
                            const output_parameters& options, llvm::Value* accumulator);
void emit_workspace_output(ir_builder& ir, const extents& size, const traversal& lane,
                           const matrix& c, const matrix_view& batch_d,
                           llvm::Value* split_index, llvm::Value* accumulator);

}
