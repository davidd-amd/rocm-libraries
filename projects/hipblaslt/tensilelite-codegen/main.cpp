// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/generator-command.hpp"
#include "app/k0-compute-probe-bindings.hpp"
#include "app/k0-generate.hpp"
#include "probe.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    namespace app=tensilelite::app;
    namespace codegen=tensilelite::codegen;
    namespace kernel=tensilelite::kernel;
    const auto invocation=argc>0
        ? app::parse_generator_arguments({argv+1, static_cast<std::size_t>(argc-1)}) : std::nullopt;
    if (!invocation) {
        std::cerr<<"Usage: generator --emit-k0|--emit-compute-probe|--emit-batched-compute-probe PATH\n       generator --emit-config k0|k1|product-k0|k0-32x16 --output PATH\n";
        return 2;
    }
    try {
        const std::filesystem::path output=invocation->output;
        if (std::filesystem::exists(std::filesystem::symlink_status(output))) {
            std::cerr<<"Refusing to overwrite an existing output.\n";
            return 2;
        }
        if (invocation->operation==app::generator_operation::kernel) {
            auto selected=kernel::k0_request;
            selected.solution=invocation->solution;
            const auto generated=kernel::generate(selected);
            if (const auto* error=std::get_if<kernel::generation_error>(&generated)) {
                std::cerr<<error->message<<'\n';
                return 1;
            }
            std::ofstream destination(output, std::ios::binary);
            destination<<std::get<kernel::generated>(generated).primary.source;
            destination.close();
            if (!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
            return 0;
        }
        const auto mode=invocation->operation==app::generator_operation::batched_compute_probe
            ? codegen::compute_probe_mode::batched : codegen::compute_probe_mode::compute;
        const auto probe=codegen::build_compute_probe(
            mode, tensilelite::app::k0_compute_probe_argument_slots,
            codegen::reference_probe_register_pins(mode), codegen::wavefront_size::wave64);
        std::ofstream destination(output);
        codegen::declarations(destination, probe.symbol, probe.body, tensilelite::app::k0_launch_argument_layout, probe.usage);
        if (!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
