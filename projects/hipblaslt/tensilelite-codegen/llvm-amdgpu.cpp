// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-amdgpu.hpp"

#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/raw_ostream.h>

#include <stdexcept>

namespace tensilelite::codegen {

std::unique_ptr<llvm::TargetMachine> make_gfx950_machine() {
    static const auto* target = [] {
        unsigned major, minor, patch;
        LLVMGetVersion(&major, &minor, &patch);
        if (major != 20 || minor != 1 || patch != 2)
            throw std::runtime_error("TensileLite code generation requires LLVM 20.1.2");
        LLVMInitializeAMDGPUTargetInfo();
        LLVMInitializeAMDGPUTarget();
        LLVMInitializeAMDGPUTargetMC();
        LLVMInitializeAMDGPUAsmPrinter();
        std::string error;
        const auto* resolved = llvm::TargetRegistry::lookupTarget(amdgpu_triple, error);
        if (!resolved) throw std::runtime_error(error);
        return resolved;
    }();
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
        amdgpu_triple, "gfx950", "+wavefrontsize64", llvm::TargetOptions{}, std::nullopt));
    if (!machine) throw std::runtime_error("cannot create the LLVM gfx950 target machine");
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
