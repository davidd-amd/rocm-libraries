// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary.hpp"
#include "llvm-amdgpu.hpp"
#include "llvm-ordinary-builders.hpp"

#include <llvm/IR/IntrinsicsAMDGPU.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>

namespace tensilelite::codegen::llvm_ordinary {

void build_kernel(llvm::Module& module, std::string_view symbol,
                  const kernel::configuration& config) {
    auto* entry = create_entry(module, symbol, config);
    auto& context = module.getContext();
    auto* done = llvm::BasicBlock::Create(context, "done", entry);
    ir_builder ir(llvm::BasicBlock::Create(context, "entry", entry, done));
    const auto region = [&](std::string_view name) {
        return llvm::BasicBlock::Create(context, llvm::StringRef(name), entry, done);
    };
    auto* kernarg = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_kernarg_segment_ptr, {}, {});
    auto args = load_arguments(ir, config.launch_layout, kernarg,
                               entry->getArg(0), entry->getArg(1));

    auto* mapping = region("mapping");
    ir.CreateCondBr(ordinary_launch_valid(ir, args), mapping, done);

    ir.SetInsertPoint(mapping);
    auto* workgroup = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workgroup_id_x, {}, {});
    auto* workitem = ir.CreateIntrinsic(llvm::Intrinsic::amdgcn_workitem_id_x, {}, {});
    const auto lane = emit_traversal(ir, config, workgroup, workitem, args.size.m, args.size.n);
    auto* gemm = region("gemm");
    ir.CreateCondBr(ir.CreateICmpULT(lane.batch, args.size.batches), gemm, done);

    ir.SetInsertPoint(gemm);
    const auto a = emit_batch_base(ir, args.a, ir.getHalfTy(), lane.batch);
    const auto b = emit_batch_base(ir, args.b, ir.getHalfTy(), lane.batch);
    const auto c = emit_batch_base(ir, args.c, ir.getFloatTy(), lane.batch);
    const auto d = emit_batch_base(ir, args.d, ir.getFloatTy(), lane.batch);
    args.size.k = emit_effective_k(ir, args.size.k, args.output.alpha);
    auto* acc = emit_reduction(ir, args.size, lane, a, b);
    emit_output(ir, args.size, lane, c, d, args.output, acc);
    ir.CreateBr(done);

    ir.SetInsertPoint(done);
    ir.CreateRetVoid();
}

namespace {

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

}

kernel::generated generate(const kernel::configuration& config) {
    auto machine = make_gfx950_machine();
    llvm::LLVMContext context;
    llvm::Module module("tensilelite.ordinary", context);
    module.setDataLayout(machine->createDataLayout());
    module.setTargetTriple(amdgpu_triple);
    const auto symbol = config.macro_tile[0] == 32 ? "tensilelite_ordinary_k0" : "tensilelite_ordinary_16x16";
    build_kernel(module, symbol, config);
    std::string errors;
    llvm::raw_string_ostream diagnostics(errors);
    if (llvm::verifyModule(module, &diagnostics))
        throw std::runtime_error("invalid ordinary LLVM kernel: " + errors);
    optimize(module, *machine);
    return attach_abi(compile_amdgpu_assembly(module, *machine), symbol, config);
}

}
