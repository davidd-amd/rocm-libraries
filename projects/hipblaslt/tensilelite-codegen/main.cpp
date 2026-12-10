// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "app/k0-generate.hpp"
#include "probe.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc,char** argv) {
    namespace codegen=tensilelite::codegen;
    namespace kernel=tensilelite::kernel;
    const auto request=argc==3 ? std::string_view(argv[1]) : std::string_view{};
    const bool batched=request=="--emit-batched-compute-probe";
    if (request!="--emit-k0" && !batched && request!="--emit-compute-probe") {
        std::cerr<<"Usage: generator --emit-k0|--emit-compute-probe|--emit-batched-compute-probe PATH\n";
        return 2;
    }
    try {
        const std::filesystem::path output=argv[2];
        if (std::filesystem::exists(std::filesystem::symlink_status(output))) {
            std::cerr<<"Refusing to overwrite an existing output.\n";
            return 2;
        }
        if (request=="--emit-k0") {
            const auto generated=kernel::generate(kernel::k0_request);
            if (const auto* error=std::get_if<kernel::generation_error>(&generated)) {
                std::cerr<<error->message<<'\n';
                return 1;
            }
            std::ofstream destination(output,std::ios::binary);
            destination<<std::get<kernel::generated>(generated).primary.source;
            destination.close();
            if (!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
            return 0;
        }
        const auto mode=batched?codegen::ComputeProbeMode::batched:codegen::ComputeProbeMode::compute;
        const auto probe=codegen::build_compute_probe(
            mode,tensilelite::app::k0_compute_probe_argument_slots,
            codegen::reference_probe_register_pins(mode),codegen::WavefrontSize::wave64);
        std::ofstream destination(output);
        codegen::declarations(destination,probe.symbol,probe.body,tensilelite::app::k0_launch_argument_layout,probe.usage);
        if (!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
