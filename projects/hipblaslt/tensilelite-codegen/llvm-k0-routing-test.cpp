// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-k0-routing.hpp"
#include "llvm-amdgpu.hpp"
#include "app/k0-configuration.hpp"

#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>

int main(int argc, char** argv) {
    namespace routing = tensilelite::codegen::llvm_ordinary;
    llvm::LLVMContext context;
    llvm::Module module("k0-routing-test", context);
    tensilelite::codegen::set_module_target(module, "x86_64-unknown-linux-gnu");
    routing::ir_builder ir(context);
    auto* word = ir.getInt32Ty();
    auto* type = llvm::FunctionType::get(word, {ir.getPtrTy(), word, ir.getPtrTy()}, false);
    auto* function = llvm::Function::Create(type, llvm::Function::ExternalLinkage,
                                            "check_k0_route", module);
    auto* entry = llvm::BasicBlock::Create(context, "entry", function);
    auto* rejected = llvm::BasicBlock::Create(context, "rejected", function);
    ir.SetInsertPoint(entry);
    auto* kernarg = function->getArg(0);
    auto* header = ir.CreateAlignedLoad(word, kernarg, llvm::Align(4));
    auto* split_addr = ir.CreateGEP(word, kernarg, ir.getInt32(1));
    auto* packed_gsu = ir.CreateAlignedLoad(word, split_addr, llvm::Align(4));
    auto routes = routing::k0_routes;
    if (argc == 2 && std::string_view(argv[1]) == "--round-extents-in-64-bits")
        routes.round_extents_in_64_bits = true;
    else if (argc != 1)
        return 2;
    const auto routed = routing::route_arguments(ir, tensilelite::app::k0_configuration,
        kernarg, header, packed_gsu, function->getArg(1), rejected, routes);
    const auto& args = routed.values;
    const auto& offsets = routed.batch_offsets;
    const std::array fields{
        routed.local_workgroup, routed.pointer_array, offsets[0], offsets[1], offsets[2], offsets[3],
        args.size.m, args.size.n, args.size.k, args.size.batches,
        args.a.base, args.a.stride, args.a.batch_stride, args.b.base, args.b.stride, args.b.batch_stride,
        args.c.base, args.c.stride, args.c.batch_stride, args.d.base, args.d.stride, args.d.batch_stride,
        args.output.alpha, args.output.beta, args.output.scale, args.output.bias, args.output.bias_type,
        args.output.bias_stride, args.output.activation, args.output.activation_alpha, args.output.activation_beta
    };
    auto* qword = ir.getInt64Ty();
    for (std::size_t i = 0; i < fields.size(); ++i) {
        auto* value = fields[i];
        if (value->getType()->isPointerTy())
            value = ir.CreatePtrToInt(value, qword);
        if (value->getType()->isFloatTy())
            value = ir.CreateBitCast(value, word);
        auto* destination = ir.CreateGEP(qword, function->getArg(2), ir.getInt32(i));
        ir.CreateAlignedStore(ir.CreateZExtOrTrunc(value, qword), destination, llvm::Align(8));
    }
    ir.CreateRet(ir.getInt32(1));
    ir.SetInsertPoint(rejected);
    ir.CreateRet(ir.getInt32(0));
    if (llvm::verifyModule(module, &llvm::errs()))
        return 1;
    module.print(llvm::outs(), nullptr);
}
