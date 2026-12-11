// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reference-assembly.hpp"

#include <iostream>

int main(int argc,char** argv) {
    namespace cg=tensilelite::codegen;
    if(argc!=2) return 2;
    const cg::ReferenceHeader header{argv[1],"amdgcn-amd-amdhsa--gfx950"};
    const auto entry=cg::k0::entry_assignments();
    const auto tile=cg::k0::tile_assignments();
    const auto aliases=cg::k0::entry_aliases();
    cg::render_reference_header(std::cout,header);
    std::cout.put('\0');
    cg::render_reference_config(std::cout,cg::k0::reference_config);
    std::cout.put('\0');
    std::cout<<header.symbol<<":\n";
    cg::render_reference_sections(std::cout,entry);
    std::cout.put('\0');
    cg::render_reference_sections(std::cout,tile);
    std::cout.put('\0');
    cg::render_reference_program(std::cout,
        cg::k0::alpha_guard_reference(cg::s(36),cg::s(27),"label_AlphaNonZero",cg::WavefrontSize::wave64),
        aliases);
    std::cout.put('\0');
    std::cout<<'\n'<<cg::reference_banner("Begin setupNewTile")<<'\n';
    std::cout.put('\0');
    std::cout<<cg::reference_banner("End setupNewTile");
    std::cout.put('\0');
    cg::render_reference_program(std::cout,cg::k0::end_kernel_reference(),{});
}
