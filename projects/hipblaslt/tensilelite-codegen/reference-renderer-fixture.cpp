// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reference-layout.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc!=2) return 2;
    try {
        const std::filesystem::path output=argv[1];
        if (!std::filesystem::create_directory(output)) throw std::runtime_error("output already exists");
        const auto rendering=tensilelite::app::k0_reference_layout();
        const std::array owned{&rendering.heading, &rendering.config, &rendering.entry_aliases, &rendering.join_aliases,
            &rendering.alpha_guard, &rendering.begin_tile, &rendering.end_tile, &rendering.trailer};
        for (std::size_t i=0;i<owned.size();++i) {
            std::ofstream file(output / (std::to_string(i+1)+".s"), std::ios::binary);
            file.exceptions(std::ios::failbit|std::ios::badbit);
            file << tensilelite::codegen::render_reference_assembly(*owned[i]);
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
