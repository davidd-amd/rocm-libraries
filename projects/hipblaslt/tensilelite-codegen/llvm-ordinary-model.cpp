// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-ordinary-builders.hpp"
#include "app/control-configuration.hpp"
#include "app/k0-configuration.hpp"

#include <llvm/IR/Verifier.h>
#include <llvm/Support/raw_ostream.h>

namespace {

namespace ordinary = tensilelite::codegen::llvm_ordinary;
namespace kernel = tensilelite::kernel;

void emit_lane(llvm::Module& module, const kernel::configuration& config,
               llvm::StringRef name, bool read_operands)
{
    auto& context = module.getContext();
    ordinary::ir_builder ir(context);
    auto* ptr = ir.getPtrTy();
    auto* word = ir.getInt32Ty();
    std::vector<llvm::Type*> parameters{ptr, word, word};
    if (read_operands)
        parameters.insert(parameters.end(), {ir.getInt64Ty(), ptr, ptr});
    else
        parameters.push_back(ptr);
    auto* type = llvm::FunctionType::get(word, parameters, false);
    auto* function = llvm::Function::Create(type, llvm::Function::ExternalLinkage, name, module);

    auto* entry = llvm::BasicBlock::Create(context, "entry", function);
    auto* map = llvm::BasicBlock::Create(context, "mapping", function);
    auto* evaluate = llvm::BasicBlock::Create(context, "evaluate", function);
    auto* skipped = llvm::BasicBlock::Create(context, "skipped", function);
    ir.SetInsertPoint(entry);
    auto* kernarg = function->getArg(0);
    auto* header = ir.CreateAlignedLoad(word, kernarg, llvm::Align(4));
    auto* packed_gsu = ir.CreateAlignedLoad(word, ir.CreateGEP(word, kernarg, ir.getInt32(1)),
                                           llvm::Align(4));
    auto args = ordinary::load_arguments(ir, config.launch_layout, kernarg, header, packed_gsu);
    ir.CreateCondBr(ordinary::ordinary_launch_valid(ir, args), map, skipped);

    ir.SetInsertPoint(skipped);
    ir.CreateRet(ir.getInt32(0));
    ir.SetInsertPoint(map);
    const auto lane = ordinary::emit_traversal(ir, config, function->getArg(1), function->getArg(2),
                                               args.size.m, args.size.n);
    ir.CreateCondBr(ir.CreateICmpULT(lane.batch, args.size.batches), evaluate, skipped);

    ir.SetInsertPoint(evaluate);
    if (read_operands) {
        const auto a = ordinary::emit_batch_base(ir, args.a, ir.getHalfTy(), lane.batch);
        const auto b = ordinary::emit_batch_base(ir, args.b, ir.getHalfTy(), lane.batch);
        args.size.k = ordinary::emit_effective_k(ir, args.size.k, args.output.alpha);
        const auto input = ordinary::emit_operands(ir, args.size, lane, a, b, function->getArg(3));
        llvm::Value* positions[] = {lane.batch, lane.row, lane.operand_column,
                                    lane.output_column, lane.k_lane};
        auto* coordinates = function->getArg(4);
        for (unsigned index = 0; index < std::size(positions); ++index)
            ir.CreateAlignedStore(positions[index],
                                 ir.CreateGEP(word, coordinates, ir.getInt32(index)), llvm::Align(4));
        auto* values = function->getArg(5);
        ir.CreateAlignedStore(input.a, values, llvm::Align(2));
        ir.CreateAlignedStore(input.b, ir.CreateGEP(ir.getHalfTy(), values, ir.getInt32(4)),
                              llvm::Align(2));
    } else {
        const auto c = ordinary::emit_batch_base(ir, args.c, ir.getFloatTy(), lane.batch);
        const auto d = ordinary::emit_batch_base(ir, args.d, ir.getFloatTy(), lane.batch);
        auto* vector = llvm::FixedVectorType::get(ir.getFloatTy(), 4);
        auto* accumulator = ir.CreateAlignedLoad(vector, function->getArg(3), llvm::Align(4));
        ordinary::emit_output(ir, args.size, lane, c, d, args.output, accumulator);
    }
    ir.CreateRet(ir.getInt32(1));
}

}

int main(int argc, char** argv)
{
    llvm::LLVMContext context;
    llvm::Module module("ordinary-model", context);
    namespace app = tensilelite::app;
    if (argc == 2 && std::string_view(argv[1]) == "--device-ir") {
        module.setTargetTriple("amdgcn-amd-amdhsa");
        ordinary::build_kernel(module, "ordinary_device_model", app::k0_configuration);
    } else if (argc == 1) {
        module.setTargetTriple("x86_64-unknown-linux-gnu");
        emit_lane(module, app::k0_configuration, "ordinary_k0_operands", true);
        emit_lane(module, app::k0_configuration, "ordinary_k0_output", false);
        emit_lane(module, app::k0_16x16_configuration, "ordinary_16x16_operands", true);
        emit_lane(module, app::k0_16x16_configuration, "ordinary_16x16_output", false);
    } else {
        return 2;
    }
    if (llvm::verifyModule(module, &llvm::errs()))
        return 1;
    module.print(llvm::outs(), nullptr);
}
