// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-yaml.hpp"

#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: llvm-k0-yaml-probe SOLUTION_YAML\n";
        return 2;
    }
    try {
        const auto result = tensilelite::kernel::generate(tensilelite::app::load_k0_yaml(argv[1]));
        if (const auto* error = std::get_if<tensilelite::kernel::diagnostic>(&result))
            throw std::runtime_error(error->message);
        std::cout << std::get<tensilelite::kernel::generated>(result).source.text;
        return std::cout ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
