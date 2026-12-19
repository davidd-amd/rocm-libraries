// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-amdgpu.hpp"

#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/TargetParser/Triple.h>

#include <stdexcept>

namespace tensilelite::codegen {

void set_module_target(llvm::Module& module, llvm::StringRef triple) {
#if LLVM_VERSION_MAJOR >= 22
    module.setTargetTriple(llvm::Triple(triple));
#else
    module.setTargetTriple(triple);
#endif
}

std::unique_ptr<llvm::TargetMachine> make_amdgpu_machine(llvm::StringRef processor,
                                                       llvm::CodeGenOptLevel level) {
    static const auto* target = [] {
        unsigned major, minor, patch;
        LLVMGetVersion(&major, &minor, &patch);
        if (major != LLVM_VERSION_MAJOR || minor != LLVM_VERSION_MINOR || patch != LLVM_VERSION_PATCH)
            throw std::runtime_error("LLVM library version does not match the headers used to build the generator");
        LLVMInitializeAMDGPUTargetInfo();
        LLVMInitializeAMDGPUTarget();
        LLVMInitializeAMDGPUTargetMC();
        LLVMInitializeAMDGPUAsmPrinter();
        std::string error;
#if LLVM_VERSION_MAJOR >= 23
        const auto* resolved = llvm::TargetRegistry::lookupTarget(llvm::Triple(amdgpu_triple), error);
#else
        const auto* resolved = llvm::TargetRegistry::lookupTarget(amdgpu_triple, error);
#endif
        if (!resolved) throw std::runtime_error(error);
        return resolved;
    }();
#if LLVM_VERSION_MAJOR >= 22
    const llvm::Triple triple(amdgpu_triple);
#else
    constexpr auto triple = amdgpu_triple;
#endif
    const bool wave32 =
        processor == "gfx1100" || processor == "gfx1200" || processor == "gfx1201" || processor == "gfx1250";
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        triple, processor, wave32 ? "+wavefrontsize32" : "+wavefrontsize64", llvm::TargetOptions{}, std::nullopt, std::nullopt, level));
    if (!machine) throw std::runtime_error("cannot create the LLVM target machine for " + processor.str());
    return machine;
}

std::string compile_amdgpu_assembly(llvm::Module& module, llvm::TargetMachine& machine) {
    llvm::SmallVector<char, 0> bytes;
    llvm::raw_svector_ostream stream(bytes);
    llvm::legacy::PassManager passes;
    if (machine.addPassesToEmitFile(passes, stream, nullptr, llvm::CodeGenFileType::AssemblyFile))
        throw std::runtime_error("LLVM AMDGPU assembly emission is unavailable");
    passes.run(module);
    return std::string(stream.str());
}

}
