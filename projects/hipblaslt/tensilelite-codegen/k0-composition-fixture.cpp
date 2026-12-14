// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc!=2) return 2;
    namespace kernel=tensilelite::kernel;
    namespace fs=std::filesystem;
    try {
        const fs::path evidence=argv[1];
        if (!fs::create_directory(evidence)) throw std::runtime_error("evidence directory already exists");
        if (!std::holds_alternative<kernel::generation_error>(kernel::generate({"k0", "gfx1100", 64})))
            throw std::runtime_error("unsupported target did not return an error");
        for (unsigned round=1;round<=3;++round) {
            const auto result=kernel::generate(kernel::k0_request);
            if (const auto* error=std::get_if<kernel::generation_error>(&result))
                throw std::runtime_error(std::string(error->message));
            const auto& generated=std::get<kernel::generated>(result);
            const auto& info=generated.info;
            if (info.symbol!=tensilelite::app::k0_reference_symbol || info.target!="gfx950" || info.wavefront!=64
                || info.arguments.segment_bytes!=176 || info.arguments.slots.size()!=33
                || info.lds_bytes!=12672 || generated.primary.name!="kernel.s")
                throw std::runtime_error("K0 returned inconsistent launch information");
            const auto directory=evidence/("in-process-"+std::to_string(round));
            if (!fs::create_directory(directory)) throw std::runtime_error("output already exists");
            std::ofstream source(directory/generated.primary.name, std::ios::binary);
            source.exceptions(std::ios::failbit|std::ios::badbit);
            source << generated.primary.source;
            source.close();
            if (round==1) {
                std::ofstream regions(evidence/"regions.tsv");
                regions.exceptions(std::ios::failbit|std::ios::badbit);
                for (const auto& region:generated.regions)
                    regions << region.owner << '\t' << region.begin << '\t' << region.end << '\t' << region.name << '\n';
                regions.close();
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
