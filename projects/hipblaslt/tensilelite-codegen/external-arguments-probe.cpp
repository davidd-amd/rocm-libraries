// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped.hpp"
#include "app/k0-reference-assembly.hpp"

#include <iostream>

int main(int argc,char** argv) {
    namespace codegen=tensilelite::codegen;
    constexpr std::string_view symbol="external_arguments_probe";
    const codegen::KernelDescriptor descriptor{symbol,{56,1,4,0}};
    if(argc==2 && std::string_view(argv[1])=="--declarations") {
        codegen::emit_descriptor(std::cout,descriptor,tensilelite::app::k0_launch_argument_layout);
        return !std::cout.good();
    }
    if(argc!=1) return 2;
    const auto entry=codegen::emit_kernel_entry(codegen::k0::entry_inputs(),codegen::k0::entry_registers);
    const auto route=codegen::k0::emit_grouped_route(entry.bindings);
    const auto external=codegen::k0::emit_external_route(route.selected,route.packed_arguments);
    const auto aliases=codegen::k0::entry_aliases();

    std::cout<<".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl "<<symbol
             <<"\n.p2align 8\n.type "<<symbol<<",@function\n"<<symbol<<":\n";
    codegen::render_reference_aliases(std::cout,aliases);
    codegen::render_reference_program(std::cout,route.selected.instructions,aliases);
    codegen::render_reference_program(std::cout,route.packed_arguments.instructions,aliases);
    codegen::render_reference_program(std::cout,external.instructions,aliases);
    codegen::render_reference_program(std::cout,external.join,aliases);
    std::cout<<"s_waitcnt lgkmcnt(0)\ns_endpgm\n.size "<<symbol<<", .-"<<symbol<<'\n';
    codegen::emit_descriptor(std::cout,descriptor,tensilelite::app::k0_launch_argument_layout);
    return !std::cout.good();
}
