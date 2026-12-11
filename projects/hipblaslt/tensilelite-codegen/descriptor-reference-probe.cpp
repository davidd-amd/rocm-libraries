// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reference-declarations.hpp"

#include <iostream>

int main(int argc,char** argv) {
    namespace codegen=tensilelite::codegen;
    if(argc!=3) return 2;
    const std::string_view mode=argv[1];
    const std::string_view symbol=argv[2];
    const auto declarations=codegen::k0::reference_declarations(symbol);
    constexpr auto& layout=tensilelite::app::k0_launch_argument_layout;
    try {
        if(mode=="--descriptor") {
            codegen::emit_descriptor_directives(std::cout,declarations.kernel,layout,
                                                codegen::DescriptorStyle::Reference);
        } else if(mode=="--metadata") {
            codegen::emit_reference_metadata(std::cout,declarations,layout);
        } else if(mode=="--assemble") {
            codegen::validate_descriptor(declarations.kernel,layout);
            codegen::render_reference_header(std::cout,
                {std::string(symbol),"amdgcn-amd-amdhsa--gfx950"});
            codegen::emit_descriptor_directives(std::cout,declarations.kernel,layout,
                                                codegen::DescriptorStyle::Reference);
            std::cout<<".text\n";
            codegen::emit_reference_metadata(std::cout,declarations,layout);
            std::cout<<symbol<<":\ns_endpgm\n";
        } else return 2;
    } catch(const std::invalid_argument& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
    return !std::cout.good();
}
