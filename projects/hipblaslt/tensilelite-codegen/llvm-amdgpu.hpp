// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <memory>
#include <string>
#include <llvm/Target/TargetMachine.h>

namespace tensilelite::codegen {

inline constexpr char amdgpu_triple[] = "amdgcn-amd-amdhsa";

void set_module_target(llvm::Module& module, llvm::StringRef triple);
std::unique_ptr<llvm::TargetMachine> make_gfx950_machine();
std::string compile_amdgpu_assembly(llvm::Module& module, llvm::TargetMachine& machine);

}
