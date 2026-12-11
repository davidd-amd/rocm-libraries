// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reference-declarations.hpp"

#include <iostream>

int main(int argc,char** argv) {
    namespace codegen=tensilelite::codegen;
    if(argc!=2) return 2;
    const auto metadata=codegen::k0::reference_declarations(argv[1]);
    try {
        codegen::emit_reference_metadata(std::cout,metadata,tensilelite::app::k0_launch_argument_layout);
    } catch(const std::invalid_argument& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
    return !std::cout.good();
}
