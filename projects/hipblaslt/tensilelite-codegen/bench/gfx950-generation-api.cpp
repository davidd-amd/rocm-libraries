// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/control-configuration.hpp"
#include "app/k0-configuration.hpp"
#include "app/k1-configuration.hpp"
#include "generation.hpp"

#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <variant>

namespace {
namespace app = tensilelite::app;
namespace kernel = tensilelite::kernel;

std::string reference(const char* path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

bool verify_sequence(char** paths) {
    const std::array requests{&app::k0_request, &app::k1_request, &app::k0_16x16_request};
    const std::array expected{reference(paths[0]), reference(paths[1]), reference(paths[2])};
    for (std::size_t index : {0u, 1u, 2u, 1u, 0u, 2u}) {
        const auto result = kernel::generate(*requests[index]);
        const auto* generated = std::get_if<kernel::generated>(&result);
        if (expected[index].empty() || !generated || generated->source.text != expected[index]) {
            std::cerr << "Same-process generation differs for request index " << index << '\n';
            return false;
        }
    }
    return true;
}
}

int main(int argc, char** argv) {
    if (argc == 5 && std::string_view(argv[1]) == "--verify-sequence")
        return verify_sequence(argv + 2) ? 0 : 1;
    if (argc != 4)
        return 2;

    const std::string_view name = argv[1];
    const kernel::request* request = nullptr;
    if (name == "k0")
        request = &app::k0_request;
    else if (name == "k1")
        request = &app::k1_request;
    else if (name == "k0-16x16")
        request = &app::k0_16x16_request;
    if (!request)
        return 2;

    const std::string expected = reference(argv[2]);
    const int rounds = std::stoi(argv[3]);
    if (expected.empty() || rounds < 1)
        return 2;

    for (int round = -3; round < rounds; ++round) {
        const auto begin = std::chrono::steady_clock::now();
        const auto result = kernel::generate(*request);
        const auto end = std::chrono::steady_clock::now();
        const auto* generated = std::get_if<kernel::generated>(&result);
        if (!generated || generated->source.text != expected) {
            std::cerr << "Generated assembly differs for " << name << '\n';
            return 1;
        }
        if (round >= 0)
            std::cout << std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count() << '\n';
    }
}
