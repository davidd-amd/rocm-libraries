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
    const bool config_mode=argc==5 && std::string_view(argv[1])=="--emit-config" &&
        std::string_view(argv[3])=="--output";
    const bool batched=request=="--emit-batched-compute-probe";
    if (!config_mode && request!="--emit-k0" && !batched && request!="--emit-compute-probe") {
        std::cerr<<"Usage: generator --emit-k0|--emit-compute-probe|--emit-batched-compute-probe PATH\n       generator --emit-config k0|k1|product-k0 --output PATH\n";
        return 2;
    }
    try {
        const std::filesystem::path output=argv[config_mode ? 4 : 2];
        if (std::filesystem::exists(std::filesystem::symlink_status(output))) {
            std::cerr<<"Refusing to overwrite an existing output.\n";
            return 2;
        }
        if (config_mode || request=="--emit-k0") {
            auto selected=kernel::k0_request;
            if (config_mode) selected.solution=argv[2];
            const auto generated=kernel::generate(selected);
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
        const auto mode=batched?codegen::compute_probe_mode::batched:codegen::compute_probe_mode::compute;
        const auto probe=codegen::build_compute_probe(
            mode,tensilelite::app::k0_compute_probe_argument_slots,
            codegen::reference_probe_register_pins(mode),codegen::wavefront_size::wave64);
        std::ofstream destination(output);
        codegen::declarations(destination,probe.symbol,probe.body,tensilelite::app::k0_launch_argument_layout,probe.usage);
        if (!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
