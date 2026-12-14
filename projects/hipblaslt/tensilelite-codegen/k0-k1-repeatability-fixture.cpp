// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc!=2) return 2;
    namespace k=tensilelite::kernel;
    namespace fs=std::filesystem;
    try {
        const fs::path evidence=argv[1];
        if (!fs::create_directory(evidence)) throw std::runtime_error("evidence directory exists");
        for (unsigned round=1;round<=3;++round) {
            for (const auto request:{k::k0_request, k::k1_request}) {
                const auto result=k::generate(request);
                if (const auto* e=std::get_if<k::generation_error>(&result))
                    throw std::runtime_error(e->message);
                const auto& generated=std::get<k::generated>(result);
                const auto& info=generated.info;
                const bool grouped=request.solution==k::k1_request.solution;
                if (info.arguments.slots.size()!=(grouped ? 29u : 33u) ||
                    info.arguments.segment_bytes!=(grouped ? 144u : 176u) ||
                    info.symbol!=(grouped ? tensilelite::app::k1_reference_symbol : tensilelite::app::k0_reference_symbol) ||
                    info.target!="gfx950" || info.wavefront!=64 || info.lds_bytes!=(grouped ? 6528u : 12672u)
                    || info.resources.scalar!=(grouped ? 70u : 76u)
                    || info.resources.vector!=(grouped ? 44u : 27u)
                    || info.resources.accumulator_offset!=(grouped ? 48u : 32u)
                    || info.resources.accumulator_count!=4u
                    || generated.primary.name!="kernel.s")
                    throw std::runtime_error("Unexpected launch metadata for "+std::string(request.solution));
                const auto dir=evidence/("round-"+std::to_string(round))/request.solution;
                if (!fs::create_directories(dir)) throw std::runtime_error("request directory exists");
                std::ofstream file(dir/generated.primary.name, std::ios::binary);
                file.exceptions(std::ios::failbit|std::ios::badbit);
                file<<generated.primary.source;
                file.close();
            }
        }
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
