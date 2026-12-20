// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-output-conversion.hpp"

#include "app/k0-conversion-contract.hpp"
#include "llvm-ordinary-builders.hpp"
#include "llvm-ordinary.hpp"

#include <llvm/IR/IntrinsicsAMDGPU.h>
#include <llvm/IR/Verifier.h>

#include <cstddef>
#include <stdexcept>

namespace tensilelite::codegen::llvm_ordinary {
namespace {

llvm::Function* static_parallel_entry(llvm::Module& module, std::string_view symbol) {
    auto& context = module.getContext();
    auto* i8 = llvm::Type::getInt8Ty(context);
    auto* i32 = llvm::Type::getInt32Ty(context);
    auto* i64 = llvm::Type::getInt64Ty(context);
    auto* packet = llvm::ArrayType::get(i8, offsetof(K0ConversionArguments, batch_mode));
    auto* signature = llvm::FunctionType::get(llvm::Type::getVoidTy(context),
        {llvm::PointerType::get(context, 4), i32, i32, i64, i64}, false);
    auto* entry = llvm::Function::Create(signature, llvm::GlobalValue::ExternalLinkage,
        symbol, module);
    entry->setCallingConv(llvm::CallingConv::AMDGPU_KERNEL);
    entry->setVisibility(llvm::GlobalValue::ProtectedVisibility);
    entry->addParamAttr(0, llvm::Attribute::getWithByRefType(context, packet));
    entry->addParamAttr(0, llvm::Attribute::getWithAlignment(context, llvm::Align(1)));
    entry->addParamAttr(0, llvm::Attribute::ReadOnly);
    entry->addFnAttr(llvm::Attribute::NoUnwind);
    entry->addFnAttr("amdgpu-flat-work-group-size", "1,1024");
    entry->addFnAttr("uniform-work-group-size", "true");
    for (const auto* attribute : {
             "amdgpu-no-dispatch-id", "amdgpu-no-dispatch-ptr", "amdgpu-no-queue-ptr",
             "amdgpu-no-hostcall-ptr", "amdgpu-no-default-queue", "amdgpu-no-completion-action",
             "amdgpu-no-multigrid-sync-arg", "amdgpu-no-heap-ptr", "amdgpu-no-flat-scratch-init",
             "amdgpu-no-lds-kernel-id", "amdgpu-no-workgroup-id-y", "amdgpu-no-workgroup-id-z",
         })
        entry->addFnAttr(attribute);
    return entry;
}

void build_static_parallel_conversion(llvm::Function& entry, unsigned rows, unsigned cols,
                                      unsigned width, unsigned split_count) {
    const bool post_gsu16 = split_count > 8;
    const bool exact_split_count = split_count > 16;
    auto& context = entry.getContext();
    auto* valid = llvm::BasicBlock::Create(context, "convert", &entry);
    auto* read_c = llvm::BasicBlock::Create(context, "load.c", &entry);
    auto* store = llvm::BasicBlock::Create(context, "store.d", &entry);
    auto* done = llvm::BasicBlock::Create(context, "done", &entry);
    ir_builder ir(llvm::BasicBlock::Create(context, "entry", &entry, valid));
    llvm::FastMathFlags rounding;
    rounding.setAllowContract();
    ir.setFastMathFlags(rounding);

    auto* i32 = ir.getInt32Ty();
    auto* i64 = ir.getInt64Ty();
    auto* f16 = ir.getHalfTy();
    auto* f32 = ir.getFloatTy();
    auto* global = ir.getPtrTy(1);
    const auto load_at = [&](llvm::Value* base, llvm::Type* type, std::size_t offset, llvm::Align alignment) {
        auto* address = ir.CreateGEP(ir.getInt8Ty(), base, ir.getInt64(offset));
        return ir.CreateAlignedLoad(type, address, alignment);
    };
    const auto load = [&](llvm::Type* type, std::size_t offset) {
        return load_at(entry.getArg(0), type, offset, llvm::Align(1));
    };
    using packet = K0ConversionArguments;
    auto* d = load(global, offsetof(packet, d));
    auto* workspace = load(global, offsetof(packet, workspace));
    auto* c = load(global, offsetof(packet, c));
    auto* alpha = load(f32, offsetof(packet, alpha));
    auto* beta = load(f32, offsetof(packet, beta));
    auto* stride_d = load(i32, offsetof(packet, stride_d1));
    auto* stride_c = load(i32, offsetof(packet, stride_c1));
    auto* zero_float = llvm::ConstantFP::get(f32, 0.0);
    auto* beta_active = ir.CreateFCmpUNE(beta, zero_float);

    const auto elements = rows * cols;
    constexpr unsigned threads = K0OutputConversion::work_group_size;
    constexpr llvm::ArrayRef<llvm::Type*> types;
    auto* implicit = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_implicitarg_ptr, types, {});
    // The AMDHSA implicit arguments follow the five explicit converter fields.
    constexpr std::size_t group_size_x_offset = 12, global_offset_x_offset = 40;
    auto* group_size = load_at(implicit, ir.getInt16Ty(), group_size_x_offset, llvm::Align(4));
    auto* global_offset = load_at(implicit, i64, global_offset_x_offset, llvm::Align(8));
    auto* group = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workgroup_id_x, types, {});
    auto* lane = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workitem_id_x, types, {});
    auto* id = ir.CreateAdd(ir.CreateMul(group, ir.CreateZExt(group_size, i32)), lane);
    if (width > 1)
        id = ir.CreateMul(id, ir.getInt32(width));
    const auto matches = [&](std::size_t offset, unsigned expected) {
        return ir.CreateICmpEQ(load(i32, offset), ir.getInt32(expected));
    };
    llvm::Value* sixteen_splits = nullptr;
    const auto valid_splits = [&] {
        if (exact_split_count)
            return matches(offsetof(packet, split_count), split_count);
        if (!post_gsu16)
            return matches(offsetof(packet, split_count), 8);
        auto* splits = load(i32, offsetof(packet, split_count));
        sixteen_splits = ir.CreateICmpEQ(splits, ir.getInt32(16));
        return ir.CreateOr(ir.CreateICmpEQ(splits, ir.getInt32(12)), sixteen_splits);
    };
    auto* valid_c = ir.CreateAnd(ir.CreateIsNotNull(c), ir.CreateICmpUGE(stride_c, ir.getInt32(rows)));
    llvm::Value* contract = ir.getTrue();
    for (auto* condition : {
             ir.CreateICmpEQ(entry.getArg(1), ir.getInt32(0)),
             matches(offsetof(packet, size_m), rows), matches(offsetof(packet, size_n), cols),
             matches(offsetof(packet, size_batch), 1), valid_splits(),
             matches(offsetof(packet, stride_w1), rows), matches(offsetof(packet, stride_w2), elements),
             matches(offsetof(packet, activation_type), 0),
             ir.CreateIsNull(load(global, offsetof(packet, bias))),
             ir.CreateIsNull(load(global, offsetof(packet, scale_alpha_vector))),
             ir.CreateIsNotNull(d), ir.CreateIsNotNull(workspace), ir.CreateOr(ir.CreateNot(beta_active), valid_c),
             ir.CreateICmpUGE(stride_d, ir.getInt32(rows)),
             ir.CreateICmpEQ(group_size, ir.getInt16(threads)), ir.CreateICmpEQ(global_offset, ir.getInt64(0)),
             ir.CreateICmpULT(id, ir.getInt32(elements)),
         })
        contract = ir.CreateAnd(contract, condition);
    ir.CreateCondBr(contract, valid, done);
    ir.SetInsertPoint(valid);

    const auto widen = [&](llvm::Value* value) {
        return width == 1 ? value : ir.CreateVectorSplat(width, value);
    };
    auto* zero = widen(zero_float);
    auto* accumulation_type = zero->getType();
    auto* output_type = width == 1 ? f16 : llvm::FixedVectorType::get(f16, width);
    const auto add_planes = [&](llvm::Value* sum, unsigned first, unsigned last) {
        for (unsigned part = first; part < last; ++part) {
            auto* index = ir.CreateAdd(id, ir.getInt32(part * elements));
            auto* address = ir.CreateGEP(f32, workspace, index);
            sum = ir.CreateFAdd(sum, ir.CreateAlignedLoad(accumulation_type, address, llvm::Align(4)));
        }
        return sum;
    };
    auto* sum = add_planes(zero, 0, exact_split_count ? split_count : post_gsu16 ? 12 : 8);
    if (post_gsu16 && !exact_split_count) {
        auto* extra = llvm::BasicBlock::Create(context, "convert.last.four", &entry, read_c);
        auto* join = llvm::BasicBlock::Create(context, "convert.sum", &entry, read_c);
        ir.CreateCondBr(sixteen_splits, extra, join);
        ir.SetInsertPoint(extra);
        auto* full = add_planes(sum, 12, 16);
        ir.CreateBr(join);
        ir.SetInsertPoint(join);
        auto* selected = ir.CreatePHI(accumulation_type, 2);
        selected->addIncoming(sum, valid);
        selected->addIncoming(full, extra);
        sum = selected;
    }
    auto* convert = ir.GetInsertBlock();
    auto* scaled = ir.CreateFMul(sum, widen(alpha));
    auto* row = ir.CreateZExt(ir.CreateURem(id, ir.getInt32(rows)), i64);
    auto* col = ir.CreateZExt(ir.CreateUDiv(id, ir.getInt32(rows)), i64);
    const auto index = [&](llvm::Value* stride) {
        return ir.CreateAdd(row, ir.CreateMul(col, ir.CreateZExt(stride, i64)));
    };
    ir.CreateCondBr(beta_active, read_c, store);
    ir.SetInsertPoint(read_c);
    auto* input = ir.CreateAlignedLoad(output_type, ir.CreateGEP(f16, c, index(stride_c)), llvm::Align(2));
    auto* combined = ir.CreateFAdd(scaled, ir.CreateFMul(widen(beta), ir.CreateFPExt(input, accumulation_type)));
    ir.CreateBr(store);
    ir.SetInsertPoint(store);
    auto* result = ir.CreatePHI(accumulation_type, 2);
    result->addIncoming(scaled, convert);
    result->addIncoming(combined, read_c);
    ir.CreateAlignedStore(ir.CreateFPTrunc(result, output_type), ir.CreateGEP(f16, d, index(stride_d)), llvm::Align(2));
    ir.CreateBr(done);
    ir.SetInsertPoint(done);
    ir.CreateRetVoid();
}

}

std::string generate_static_parallel_converter(const kernel::configuration& config) {
    const auto& extent = config.static_stream_k;
    if (config.schedule != kernel::tile_schedule::stream_k_static_parallel || config.cd != kernel::cd_format::f16 ||
        !extent.tiles || !extent.tile_columns || extent.tiles % extent.tile_columns || extent.workgroups % extent.tiles)
        throw std::invalid_argument("invalid static parallel converter grid");
    const auto [rows, cols] = extent.parallel_matrix(config.macro_tile);
    const auto splits = extent.splits_per_tile();
    if (!k0_static_parallel_output(rows, cols, splits))
        throw std::invalid_argument("unsupported static parallel converter geometry");
    const auto width_index = k0_conversion_width_index(rows * cols, rows);
    const auto symbol = k0_conversion_symbols(k0_output_format::f16, splits)[width_index];
    const auto& pipeline = default_pipeline();
    auto machine = pipeline.make_machine("gfx1250", llvm::CodeGenOptLevel::TL_LLVM_BACKEND_OPT);
    llvm::LLVMContext context;
    llvm::Module module("tensilelite.output_conversion", context);
    module.setDataLayout(machine->createDataLayout());
    set_module_target(module, amdgpu_triple);
    module.getOrInsertNamedMetadata("opencl.ocl.version")->addOperand(llvm::MDNode::get(context, {
        llvm::ConstantAsMetadata::get(llvm::ConstantInt::get(llvm::Type::getInt32Ty(context), 2)),
        llvm::ConstantAsMetadata::get(llvm::ConstantInt::get(llvm::Type::getInt32Ty(context), 0))}));
    auto* entry = static_parallel_entry(module, symbol);
    build_static_parallel_conversion(*entry, rows, cols, 1u << width_index, splits);
    pipeline.prepare_module(module, *entry, kernel::llvm_scheduler::default_strategy);
    if (llvm::verifyModule(module))
        throw std::runtime_error("Invalid static parallel converter IR");
    return pipeline.emit_assembly(module, *machine, symbol, nullptr);
}

}
