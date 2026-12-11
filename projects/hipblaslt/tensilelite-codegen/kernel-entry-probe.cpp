// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-entry.hpp"
#include "app/k0-reference-assembly.hpp"

#include <iostream>

int main(int argc,char** argv) {
    namespace cg=tensilelite::codegen;
    if(argc!=2 && argc!=3) return 2;
    const auto inputs=cg::k0::entry_inputs();
    const bool assemble=argc==3 && std::string_view(argv[2])=="--assemble";
    if(argc==3 && !assemble) return 2;
    const auto entry=cg::emit_kernel_entry(inputs,cg::k0::entry_registers);
    const auto aliases=cg::k0::entry_aliases();
    const auto emit=[&](const auto& program){cg::render_reference_program(std::cout,program,aliases);};
    if(assemble) {
        std::cout<<".text\n.globl "<<argv[1]<<'\n';
        cg::render_reference_aliases(std::cout,aliases);
        std::cout<<argv[1]<<":\n";
    }
    emit(entry.ordinary);
    emit(entry.preload);
    emit(entry.common);
    if(!assemble) std::cout.put('\0');
    emit(entry.ordinary_dispatch);
    if(assemble) std::cout<<entry.routes.grouped<<":\n";
    else std::cout.put('\0');
    emit(entry.grouped_early_stop);
    if(assemble) std::cout<<"s_endpgm\n";
}
