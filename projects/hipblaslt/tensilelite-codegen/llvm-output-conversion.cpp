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

llvm::Function* static_parallel_entry(llvm::Module& module) {
    auto& context = module.getContext();
    auto* i8 = llvm::Type::getInt8Ty(context);
    auto* i32 = llvm::Type::getInt32Ty(context);
    auto* i64 = llvm::Type::getInt64Ty(context);
    auto* packet = llvm::ArrayType::get(i8, offsetof(K0ConversionArguments, batch_mode));
    auto* signature = llvm::FunctionType::get(llvm::Type::getVoidTy(context),
        {llvm::PointerType::get(context, 4), i32, i32, i64, i64}, false);
    auto* entry = llvm::Function::Create(signature, llvm::GlobalValue::ExternalLinkage,
        fp16_static_parallel_converter, module);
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

void build_static_parallel_conversion(llvm::Function& entry) {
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

    constexpr unsigned rows = 32, cols = 32, parts = 8, elements = rows * cols;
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
    const auto matches = [&](std::size_t offset, unsigned expected) {
        return ir.CreateICmpEQ(load(i32, offset), ir.getInt32(expected));
    };
    auto* valid_c = ir.CreateAnd(ir.CreateIsNotNull(c), ir.CreateICmpUGE(stride_c, ir.getInt32(rows)));
    llvm::Value* contract = ir.getTrue();
    for (auto* condition : {
             ir.CreateICmpEQ(entry.getArg(1), ir.getInt32(0)),
             matches(offsetof(packet, size_m), rows), matches(offsetof(packet, size_n), cols),
             matches(offsetof(packet, size_batch), 1), matches(offsetof(packet, split_count), parts),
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

    llvm::Value* sum = zero_float;
    for (unsigned part = 0; part < parts; ++part) {
        auto* index = ir.CreateAdd(id, ir.getInt32(part * elements));
        auto* address = ir.CreateGEP(f32, workspace, index);
        sum = ir.CreateFAdd(sum, ir.CreateAlignedLoad(f32, address, llvm::Align(4)));
    }
    auto* scaled = ir.CreateFMul(sum, alpha);
    auto* row = ir.CreateZExt(ir.CreateURem(id, ir.getInt32(rows)), i64);
    auto* col = ir.CreateZExt(ir.CreateUDiv(id, ir.getInt32(rows)), i64);
    const auto index = [&](llvm::Value* stride) {
        return ir.CreateAdd(row, ir.CreateMul(col, ir.CreateZExt(stride, i64)));
    };
    ir.CreateCondBr(beta_active, read_c, store);
    ir.SetInsertPoint(read_c);
    auto* input = ir.CreateAlignedLoad(f16, ir.CreateGEP(f16, c, index(stride_c)), llvm::Align(2));
    auto* combined = ir.CreateFAdd(scaled, ir.CreateFMul(beta, ir.CreateFPExt(input, f32)));
    ir.CreateBr(store);
    ir.SetInsertPoint(store);
    auto* result = ir.CreatePHI(f32, 2);
    result->addIncoming(scaled, valid);
    result->addIncoming(combined, read_c);
    ir.CreateAlignedStore(ir.CreateFPTrunc(result, f16), ir.CreateGEP(f16, d, index(stride_d)), llvm::Align(2));
    ir.CreateBr(done);
    ir.SetInsertPoint(done);
    ir.CreateRetVoid();
}

}

std::string generate_static_parallel_converter() {
    const auto& pipeline = default_pipeline();
    auto machine = pipeline.make_machine("gfx1250", llvm::CodeGenOptLevel::TL_LLVM_BACKEND_OPT);
    llvm::LLVMContext context;
    llvm::Module module("tensilelite.output_conversion", context);
    module.setDataLayout(machine->createDataLayout());
    set_module_target(module, amdgpu_triple);
    module.getOrInsertNamedMetadata("opencl.ocl.version")->addOperand(llvm::MDNode::get(context, {
        llvm::ConstantAsMetadata::get(llvm::ConstantInt::get(llvm::Type::getInt32Ty(context), 2)),
        llvm::ConstantAsMetadata::get(llvm::ConstantInt::get(llvm::Type::getInt32Ty(context), 0))}));
    auto* entry = static_parallel_entry(module);
    build_static_parallel_conversion(*entry);
    pipeline.prepare_module(module, *entry, kernel::llvm_scheduler::default_strategy);
    if (llvm::verifyModule(module))
        throw std::runtime_error("Invalid static parallel converter IR");
    return pipeline.emit_assembly(module, *machine, fp16_static_parallel_converter, nullptr);
}

}
