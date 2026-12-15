// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <string>
#include <llvm/Support/CodeGen.h>
#include <llvm/Target/TargetMachine.h>

namespace llvm {
class Function;
class raw_ostream;
}

namespace tensilelite::codegen {

inline constexpr char amdgpu_triple[] = "amdgcn-amd-amdhsa";

void set_module_target(llvm::Module& module, llvm::StringRef triple);
std::unique_ptr<llvm::TargetMachine> make_amdgpu_machine(
    llvm::StringRef processor, llvm::CodeGenOptLevel level = llvm::CodeGenOptLevel::Default);
std::string compile_amdgpu_assembly(llvm::Module& module, llvm::TargetMachine& machine);
llvm::Function* declare_tile_count(llvm::Module& module);
std::string compile_amdgpu_lto(llvm::Module& module, const llvm::TargetMachine& machine,
                               llvm::StringRef entry, llvm::raw_ostream* optimized_ir);

}
