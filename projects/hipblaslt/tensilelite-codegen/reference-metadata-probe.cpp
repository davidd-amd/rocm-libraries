// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-entry.hpp"
#include "app/k0-reference-assembly.hpp"
#include "reference-metadata.hpp"

#include <iostream>

int main(int argc,char** argv) {
    namespace codegen=tensilelite::codegen;
    if(argc!=2) return 2;
    const auto& config=codegen::k0::reference_config;
    const auto accumulator_offset=(config.vgprs+3u)&~3u;
    const auto entry=codegen::k0::entry_inputs();
    const codegen::ReferenceMetadata metadata{
        {argv[1],{config.sgprs,config.vgprs,accumulator_offset,config.accumulators},
         {},entry.lds_bytes,0,256},
        3,codegen::WavefrontSize::wave64};
    try {
        codegen::emit_reference_metadata(std::cout,metadata,tensilelite::app::k0_launch_argument_layout);
    } catch(const std::invalid_argument& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
    return !std::cout.good();
}
