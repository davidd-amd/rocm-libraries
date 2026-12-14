// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-generate.hpp"

#include <iostream>
#include <stdexcept>

namespace {

namespace k = tensilelite::kernel;

void require(bool accepted, std::string_view problem)
{
    if (!accepted)
        throw std::runtime_error(std::string(problem));
}

void check_error(const k::result<k::generated>& result, std::string_view expected)
{
    const auto* error = std::get_if<k::generation_error>(&result);
    if (!error)
        throw std::runtime_error("Generation succeeded; expected error: " + std::string(expected));
    if (error->message != expected)
        throw std::runtime_error("Expected generation error: " + std::string(expected)
            + "; actual error: " + error->message);
}

void check_narrow_k0_replay()
{
    auto narrow = k::describe(k::k0_request);
    const auto original = k::launch_arguments(narrow.arguments);
    narrow.tile[1] = 16;
    narrow.wave_group[1] = 1;
    narrow.workgroup.x = 16;
    narrow.lds_bytes = 7424;
    constexpr std::string_view symbol = "test_ordinary_narrow";
    constexpr unsigned math_clocks = 456;
    const auto replay = k::detail::generate_ordinary(narrow, symbol, math_clocks);
    require(replay.info.arguments.slots.data() == original.slots.data(), "Narrow K0 changed its launch ABI");
    require(replay.info.lds_bytes == 7424, "Narrow K0 reported the wrong LDS allocation");
    const auto& resources = replay.info.resources;
    require(resources.scalar == 80 && resources.vector == 53 && resources.accumulator_offset == 56,
        "Narrow K0 reported the wrong register allocation");
    require(replay.primary.source.find(".amdhsa_user_sgpr_kernarg_preload_length 11") != std::string::npos,
        "Narrow K0 changed its kernarg preload");
    require(replay.worker.has_value(), "Narrow K0 omitted worker facts");
    require(replay.worker->math_clocks_unrolled_loop == math_clocks && replay.worker->threads == 128,
        "Narrow K0 reported the wrong worker clock or thread count");

    --narrow.lds_bytes;
    try {
        static_cast<void>(k::detail::generate_ordinary(narrow, symbol, math_clocks));
    } catch (const std::invalid_argument& error) {
        require(std::string_view(error.what()) == "ordinary LDS allocation does not match reduction layout", error.what());
        return;
    }
    throw std::runtime_error("Narrow K0 accepted an LDS allocation smaller than its reduction layout");
}

} // namespace

int main()
{
    try {
        check_error(k::generate({"bogus", "gfx950", 64}), "unsupported request identifier: bogus");
        check_error(k::generate({"k0", "gfx1100", 64}), "unsupported target: expected gfx950");
        check_error(k::generate({"k0", "gfx950", 32}), "unsupported wavefront: expected 64");
        check_error(k::generate_product_k0("0foo"), "invalid product K0 export");
        check_narrow_k0_replay();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
