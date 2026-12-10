// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "probe.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc,char** argv) {
    namespace codegen=tensilelite::codegen;
    const auto& layout=tensilelite::app::k0_launch_argument_layout;
    const bool batched=argc==3 && std::string_view(argv[1])=="--emit-batched-compute-probe";
    if(argc!=3 || (!batched && std::string_view(argv[1])!="--emit-compute-probe")) {
        std::cerr<<"Full K0 emission is incomplete: argument routing, grouped dispatch, XCC/workgroup mapping, runtime GSU and full-kernel parity checks remain.\n"
                 <<"The available developer probe requires --emit-compute-probe PATH.\n";
        return 2;
    }
    if(std::filesystem::exists(argv[2])) {
        std::cerr<<"Refusing to overwrite an existing output.\n"; return 2;
    }
    const auto mode=batched?codegen::ComputeProbeMode::batched:codegen::ComputeProbeMode::compute;
    const auto probe=codegen::build_compute_probe(
        mode,tensilelite::app::k0_compute_probe_argument_slots,
        codegen::reference_probe_register_pins(mode),codegen::WavefrontSize::wave64);
    std::ofstream destination(argv[2]);
    codegen::declarations(destination,probe.symbol,probe.body,layout,probe.usage);
    if(!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
}
