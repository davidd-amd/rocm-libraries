// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"

#include "activation-kind.hpp"

#include <llvm/IR/Metadata.h>

#include <array>
#include <bit>
#include <cstdint>
#include <stdexcept>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

llvm::BasicBlock* block(ir_builder& ir, llvm::StringRef name) {
    return llvm::BasicBlock::Create(ir.getContext(), name, ir.GetInsertBlock()->getParent());
}

llvm::Constant* number(ir_builder& ir, double value) {
    return llvm::ConstantFP::get(ir.getFloatTy(), value);
}

llvm::Value* is_null(ir_builder& ir, llvm::Value* pointer) {
    return ir.CreateICmpEQ(pointer, llvm::ConstantPointerNull::get(
        llvm::cast<llvm::PointerType>(pointer->getType())));
}

llvm::Value* load_element(ir_builder& ir, llvm::Type* type, llvm::Value* base, llvm::Value* index) {
    return ir.CreateLoad(type, ir.CreateGEP(type, base, index));
}

llvm::Value* load_scale(ir_builder& ir, llvm::Value* base, llvm::Value* row) {
    auto* check = ir.GetInsertBlock();
    auto* load = block(ir, "output.scale.load");
    auto* join = block(ir, "output.scale.join");
    ir.CreateCondBr(is_null(ir, base), join, load);
    ir.SetInsertPoint(load);
    auto* value = load_element(ir, ir.getFloatTy(), base, row);
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* scale = ir.CreatePHI(ir.getFloatTy(), 2, "output.scale");
    scale->addIncoming(number(ir, 1.0), check);
    scale->addIncoming(value, load);
    return scale;
}

llvm::Value* load_bias(ir_builder& ir, const output_parameters& options,
                       llvm::Value* batch, llvm::Value* row, bool enable_bf16_bias) {
    auto* check = ir.GetInsertBlock();
    auto* dispatch = block(ir, "output.bias.dispatch");
    auto* load_f32 = block(ir, "output.bias.f32");
    auto* load_f16 = block(ir, "output.bias.f16");
    auto* join = block(ir, "output.bias.join");
    ir.CreateCondBr(is_null(ir, options.bias), join, dispatch);

    ir.SetInsertPoint(dispatch);
    auto* index = ir.CreateAdd(row, ir.CreateMul(ir.CreateZExt(batch, ir.getInt64Ty()),
                                                 ir.CreateZExt(options.bias_stride, ir.getInt64Ty())));
    auto* select = ir.CreateSwitch(options.bias_type, join, enable_bf16_bias ? 3 : 2);
    select->addCase(ir.getInt32(0), load_f32);
    select->addCase(ir.getInt32(4), load_f16);

    ir.SetInsertPoint(load_f32);
    auto* bias_f32 = load_element(ir, ir.getFloatTy(), options.bias, index);
    ir.CreateBr(join);
    ir.SetInsertPoint(load_f16);
    auto* bias_f16 = load_element(ir, ir.getHalfTy(), options.bias, index);
    auto* extended = ir.CreateFPExt(bias_f16, ir.getFloatTy());
    ir.CreateBr(join);

    ir.SetInsertPoint(join);
    auto* bias = ir.CreatePHI(ir.getFloatTy(), enable_bf16_bias ? 5 : 4, "output.bias");
    bias->addIncoming(number(ir, 0.0), check);
    bias->addIncoming(number(ir, 0.0), dispatch);
    bias->addIncoming(bias_f32, load_f32);
    bias->addIncoming(extended, load_f16);

    if (enable_bf16_bias) {
        constexpr unsigned bf16_bias_selector = 7;
        auto* load_bf16 = block(ir, "output.bias.bf16");
        select->addCase(ir.getInt32(bf16_bias_selector), load_bf16);
        ir.SetInsertPoint(load_bf16);
        auto* bf16_bits = load_element(ir, ir.getInt16Ty(), options.bias, index);
        auto* fp32_bits = ir.CreateShl(ir.CreateZExt(bf16_bits, ir.getInt32Ty()), ir.getInt32(16));
        auto* bias_bf16 = ir.CreateBitCast(fp32_bits, ir.getFloatTy());
        ir.CreateBr(join);
        bias->addIncoming(bias_bf16, load_bf16);
        ir.SetInsertPoint(join);
    }
    return bias;
}

llvm::Value* multiply_add(ir_builder& ir, llvm::Value* a, llvm::Value* b, llvm::Value* c) {
    return ir.CreateIntrinsic(llvm::Intrinsic::fma, {ir.getFloatTy()}, {a, b, c});
}

llvm::Value* reciprocal_exp_sum(ir_builder& ir, llvm::Value* value) {
    auto* exponential = ir.CreateIntrinsic(llvm::Intrinsic::exp2, {ir.getFloatTy()}, {value});
    auto* one = number(ir, 1.0);
    return ir.CreateFDiv(one, ir.CreateFAdd(one, exponential));
}

llvm::Value* activate_value(ir_builder& ir, Activation activation, llvm::Value* value,
                            const output_parameters& options) {
    switch (activation) {
    case Activation::None:
        return value;
    case Activation::Relu:
        return ir.CreateMaxNum(value, number(ir, 0.0));
    case Activation::Clamp:
        return ir.CreateMaxNum(options.activation_alpha, ir.CreateMinNum(options.activation_beta, value));
    case Activation::Gelu: {
        auto* quadratic = ir.CreateFMul(number(ir, std::bit_cast<float>(std::uint32_t{0x3d372713})), value);
        auto* polynomial = multiply_add(ir, value, quadratic, number(ir, 1.0));
        auto* weighted = ir.CreateFMul(value, polynomial);
        auto* exponential = ir.CreateFMul(number(ir, std::bit_cast<float>(std::uint32_t{0x40135761})), weighted);
        auto* reciprocal = reciprocal_exp_sum(ir, exponential);
        auto* factor = multiply_add(ir, number(ir, -2.0), reciprocal, number(ir, 2.0));
        return ir.CreateFMul(number(ir, 0.5), ir.CreateFMul(value, factor));
    }
    case Activation::Sigmoid:
    case Activation::Silu: {
        auto* exponential = ir.CreateFMul(number(ir, std::bit_cast<float>(std::uint32_t{0xbfb8aa3b})), value);
        auto* sigmoid = reciprocal_exp_sum(ir, exponential);
        return activation == Activation::Silu ? ir.CreateFMul(value, sigmoid) : sigmoid;
    }
    }
    llvm_unreachable("invalid K0 activation");
}

llvm::Value* emit_activation(ir_builder& ir, llvm::Value* value, const output_parameters& options) {
    static constexpr std::array activations{
        Activation::Gelu, Activation::Relu, Activation::Sigmoid, Activation::Silu, Activation::Clamp};
    auto* dispatch = ir.GetInsertBlock();
    auto* join = block(ir, "output.activation.join");
    auto* select = ir.CreateSwitch(options.activation, join, activations.size());
    ir.SetInsertPoint(join);
    auto* result = ir.CreatePHI(ir.getFloatTy(), activations.size() + 1, "output.activated");
    result->addIncoming(value, dispatch);

    for (auto activation : activations) {
        ir.SetInsertPoint(dispatch);
        auto* path = block(ir, "output.activation.case");
        select->addCase(ir.getInt32(static_cast<unsigned>(activation)), path);
        ir.SetInsertPoint(path);
        result->addIncoming(activate_value(ir, activation, value, options), path);
        ir.CreateBr(join);
    }

    ir.SetInsertPoint(join);
    return result;
}

llvm::Value* output_slot(ir_builder& ir, llvm::Type* element, const matrix_view& matrix,
                         llvm::Value* row, llvm::Value* column) {
    auto* index = ir.CreateAdd(row, ir.CreateMul(column, ir.CreateZExt(matrix.stride, ir.getInt64Ty())));
    return ir.CreateGEP(element, matrix.base, index);
}

}

llvm::Value* output_reads_c(ir_builder& ir, llvm::Value* beta) {
    auto* bits = ir.CreateBitCast(beta, ir.getInt32Ty(), "output.beta.bits");
    return ir.CreateICmpNE(bits, ir.getInt32(0));
}

llvm::Value* aligned_simple_fp32_output(ir_builder& ir, const matrix_view& c, const matrix_view& d,
                                        const output_parameters& options) {
    const auto aligned = [&](const matrix_view& matrix) {
        auto* base = ir.CreatePtrToInt(matrix.base, ir.getInt64Ty());
        auto* address_aligned = ir.CreateICmpEQ(ir.CreateAnd(base, ir.getInt64(15)), ir.getInt64(0));
        auto* stride_aligned = ir.CreateICmpEQ(ir.CreateAnd(matrix.stride, ir.getInt32(3)), ir.getInt32(0));
        return ir.CreateAnd(address_aligned, stride_aligned);
    };
    auto* activation_is_none = ir.CreateICmpEQ(options.activation,
                                               ir.getInt32(static_cast<unsigned>(Activation::None)));
    auto* plain = ir.CreateAnd(ir.CreateAnd(is_null(ir, options.scale), is_null(ir, options.bias)),
                              activation_is_none);
    if (options.scalar_scale_a)
        plain = ir.CreateAnd(plain, ir.CreateAnd(is_null(ir, options.scalar_scale_a),
                                               is_null(ir, options.scalar_scale_b)));
    auto* c_valid = ir.CreateOr(ir.CreateNot(output_reads_c(ir, options.beta)), aligned(c));
    return ir.CreateAnd(plain, ir.CreateAnd(aligned(d), c_valid));
}

void emit_aligned_fp32_rows(ir_builder& ir, const traversal& lane, const matrix_view& c, const matrix_view& d,
                            const output_parameters& options, llvm::Value* accumulator) {
    auto* type = llvm::FixedVectorType::get(ir.getFloatTy(), 4);
    auto* row = ir.CreateZExt(lane.row, ir.getInt64Ty());
    auto* column = ir.CreateZExt(lane.output_column, ir.getInt64Ty());
    auto* alpha = ir.CreateVectorSplat(4, options.alpha);
    auto* beta = ir.CreateVectorSplat(4, options.beta);
    auto* zero = llvm::Constant::getNullValue(type);
    auto* one = llvm::ConstantVector::getSplat(llvm::ElementCount::getFixed(4), number(ir, 1.0));
    const auto output = [&](bool use_c) {
        for (int first_component = 0; first_component < 8; first_component += 4) {
            const std::array indices{first_component, first_component + 1, first_component + 2, first_component + 3};
            auto* product = ir.CreateFMul(ir.CreateShuffleVector(accumulator, indices), alpha);
            auto* value = ir.CreateFMul(product, one);
            auto* first = ir.CreateAdd(row, ir.getInt64(first_component));
            if (use_c) {
                auto* address = output_slot(ir, ir.getFloatTy(), c, first, column);
                auto* previous = ir.CreateAlignedLoad(type, address, llvm::Align(16));
                value = ir.CreateIntrinsic(llvm::Intrinsic::fma, {type}, {previous, beta, value});
            }
            auto* result = ir.CreateFAdd(value, zero);
            auto* address = output_slot(ir, ir.getFloatTy(), d, first, column);
            ir.CreateAlignedStore(result, address, llvm::Align(16));
        }
    };
    auto* load_c = block(ir, "output.wide.beta.active");
    auto* skip_c = block(ir, "output.wide.beta.zero");
    auto* done = block(ir, "output.wide.done");
    ir.CreateCondBr(output_reads_c(ir, options.beta), load_c, skip_c);
    ir.SetInsertPoint(load_c);
    output(true);
    ir.CreateBr(done);
    ir.SetInsertPoint(skip_c);
    output(false);
    ir.CreateBr(done);
    ir.SetInsertPoint(done);
}

void emit_output(ir_builder& ir, const extents& size, const traversal& lane,
                 const matrix_view& c, const matrix_view& d,
                 const output_parameters& options, llvm::Value* accumulator,
                 llvm::Type* cd_type, bool enable_bf16_bias, kernel::output_element_loop loop_policy) {
    auto* prepare = block(ir, "output.prepare");
    auto* loop = block(ir, "output.loop");
    auto* value = block(ir, "output.value");
    auto* load_c = block(ir, "output.load.c");
    auto* store = block(ir, "output.store");
    auto* done = block(ir, "output.done");
    const unsigned count = llvm::cast<llvm::FixedVectorType>(accumulator->getType())->getNumElements();
    const bool unroll = loop_policy == kernel::output_element_loop::full_unroll;
    if (unroll && count != 4)
        throw std::invalid_argument("Full output unrolling requires four accumulator elements per fragment");
    auto* advance = unroll ? block(ir, "output.advance") : nullptr;

    auto* row_valid = ir.CreateICmpULT(lane.row, size.m);
    auto* column_valid = ir.CreateICmpULT(lane.output_column, size.n);
    ir.CreateCondBr(ir.CreateAnd(row_valid, column_valid), prepare, done);

    ir.SetInsertPoint(prepare);
    const bool along_rows = lane.output_rows_contiguous();
    auto* first_row = ir.CreateZExt(lane.row, ir.getInt64Ty());
    auto* first_column = ir.CreateZExt(lane.output_column, ir.getInt64Ty());
    auto* extent = ir.CreateZExt(along_rows ? size.m : size.n, ir.getInt64Ty());
    auto* alpha = options.alpha;
    if (options.scalar_scale_a) {
        auto* first = ir.CreateFMul(alpha, load_scale(ir, options.scalar_scale_a, ir.getInt64(0)));
        alpha = ir.CreateFMul(first, load_scale(ir, options.scalar_scale_b, ir.getInt64(0)));
    }
    auto* scale = along_rows ? nullptr : load_scale(ir, options.scale, first_row);
    auto* bias = along_rows ? nullptr : load_bias(ir, options, lane.batch, first_row, enable_bf16_bias);
    auto* use_c = output_reads_c(ir, options.beta);
    auto* begin_loop = ir.GetInsertBlock();
    ir.CreateBr(loop);

    ir.SetInsertPoint(loop);
    auto* element = ir.CreatePHI(ir.getInt32Ty(), 2, "output.element");
    element->addIncoming(ir.getInt32(0), begin_loop);
    auto* offset = output_element_offset(ir, lane, ir.CreateZExt(element, ir.getInt64Ty()));
    auto* row = along_rows ? ir.CreateAdd(first_row, offset) : first_row;
    auto* column = along_rows ? first_column : ir.CreateAdd(first_column, offset);
    auto* coordinate = along_rows ? row : column;
    if (advance) {
        // Predicate memory accesses while keeping the loop trip count constant.
        ir.CreateCondBr(ir.CreateICmpULT(coordinate, extent), value, advance);
    } else {
        auto* in_bounds = ir.CreateAnd(ir.CreateICmpULT(element, ir.getInt32(count)),
                                        ir.CreateICmpULT(coordinate, extent));
        ir.CreateCondBr(in_bounds, value, done);
    }

    ir.SetInsertPoint(value);
    if (along_rows) {
        scale = load_scale(ir, options.scale, row);
        bias = load_bias(ir, options, lane.batch, row, enable_bf16_bias);
    }
    auto* product = ir.CreateFMul(ir.CreateExtractElement(accumulator, element), alpha);
    auto* scaled = ir.CreateFMul(product, scale);
    auto* scaled_block = ir.GetInsertBlock();
    ir.CreateCondBr(use_c, load_c, store);

    ir.SetInsertPoint(load_c);
    llvm::Value* previous = ir.CreateLoad(cd_type, output_slot(ir, cd_type, c, row, column), true);
    if (!cd_type->isFloatTy())
        previous = ir.CreateFPExt(previous, ir.getFloatTy());
    auto* combined = multiply_add(ir, previous, options.beta, scaled);
    ir.CreateBr(store);

    ir.SetInsertPoint(store);
    auto* sum = ir.CreatePHI(ir.getFloatTy(), 2);
    sum->addIncoming(scaled, scaled_block);
    sum->addIncoming(combined, load_c);
    auto* result = emit_activation(ir, ir.CreateFAdd(sum, bias), options);
    if (!cd_type->isFloatTy())
        result = ir.CreateFPTrunc(result, cd_type);
    ir.CreateStore(result, output_slot(ir, cd_type, d, row, column));
    if (advance) {
        ir.CreateBr(advance);
        ir.SetInsertPoint(advance);
        auto* next = ir.CreateAdd(element, ir.getInt32(1));
        element->addIncoming(next, advance);
        auto* backedge = ir.CreateCondBr(ir.CreateICmpULT(next, ir.getInt32(count)), loop, done);
        auto& context = ir.getContext();
        auto* full = llvm::MDNode::get(context, llvm::MDString::get(context, "llvm.loop.unroll.full"));
        auto* loop_id = llvm::MDNode::getDistinct(context, {nullptr, full});
        loop_id->replaceOperandWith(0, loop_id);
        backedge->setMetadata(llvm::LLVMContext::MD_loop, loop_id);
    } else {
        element->addIncoming(ir.CreateAdd(element, ir.getInt32(1)), ir.GetInsertBlock());
        ir.CreateBr(loop);
    }

    ir.SetInsertPoint(done);
}

}
