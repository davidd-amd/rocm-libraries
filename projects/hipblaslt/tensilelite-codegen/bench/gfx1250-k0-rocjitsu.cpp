// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-inputs.hpp"

#include "aql_queue.h"
#include "embedded_schema.h"
#include "rocjitsu/code/executable.h"
#include "rocjitsu/config/config_loader.h"
#include "rocjitsu/vm/soc.h"
#include "simdojo/sim/simulation.h"
#include "util/diagnostic.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

constexpr std::uint64_t image_base = 0x10000;
constexpr std::uint64_t a_base = 0x100000;
constexpr std::uint64_t b_base = 0x200000;
constexpr std::uint64_t c_base = 0x300000;
constexpr std::uint64_t d_base = 0x400000;
constexpr std::uint64_t packet_base = 0x500000;

constexpr k0_bench::workload cases[]{
    {"one-tile", 32, 32, 32},
    {"multiple-k-blocks-and-tiles", 64, 96, 64},
    {"edge-tiles-with-sub-block-k", 33, 19, 19, 2, 1, 1},
    {"batched-beta-with-k-tail", 35, 17, 65, 2, 1, 1, 0, 0, 2},
    {"zero-alpha", 33, 17, 65, 2, 0, 0, 0, 0, 2, 0},
};

void check_gemm(const char* profile, const char* image, const char* symbol,
                const k0_bench::workload& workload)
{
    util::StringDiagnostic diagnostic;
    auto config = rocjitsu::config::load_config(profile, rocjitsu::kEmbeddedSchema,
                                                diagnostic.emitter());
    if (config.failed())
        throw std::runtime_error(diagnostic.message());
    auto loaded = std::move(config).value();
    if (loaded.target != ROCJITSU_CODE_TARGET_GFX1250)
        throw std::runtime_error("expected a gfx1250 simulator profile");

    auto* soc = loaded.soc();
    auto* memory = loaded.memory();
    loaded.engine_config.num_threads = 1;
    simdojo::SimulationEngine engine(loaded.engine_config);
    engine.topology().set_root(loaded.take_root());
    if (loaded.wire_links(engine.topology(), diagnostic.emitter()).failed()
        || engine.create(diagnostic.emitter()).failed())
        throw std::runtime_error(diagnostic.message());

    rocjitsu::Executable executable(image);
    if (!executable.is_valid())
        throw std::runtime_error("unable to open the K0 image");
    auto* object = executable.code_object(ROCJITSU_CODE_TARGET_GFX1250, 0);
    if (!object)
        throw std::runtime_error("missing gfx1250 code object");
    const auto descriptor = object->kernel_descriptor_offset(symbol);
    if (!descriptor)
        throw std::runtime_error("missing K0 kernel descriptor");
    object->load_to_memory(memory, image_base);

    const k0_bench::problem data(workload);
    auto packet = data.args;
    packet.a = a_base;
    packet.b = b_base;
    packet.c = c_base;
    packet.d = d_base;
    std::vector<float> output(data.expected.size(), k0_bench::unwritten);
    const auto upload = [memory](std::span<const std::byte> bytes, std::uint64_t address) {
        memory->load_image(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), address);
    };
    upload(std::as_bytes(std::span(data.a)), a_base);
    upload(std::as_bytes(std::span(data.b)), b_base);
    upload(std::as_bytes(std::span(data.c)), c_base);
    upload(std::as_bytes(std::span(output)), d_base);
    upload(std::as_bytes(std::span(&packet, 1)), packet_base);

    auto* processor = soc->xcd(0)->command_processor();
    rocjitsu::test::AqlQueue queue(memory, processor);
    constexpr unsigned threads = k0_bench::threads / 2;
    queue.dispatch(image_base + descriptor, packet.groups * threads, threads, packet_base);
    engine.run();
    soc->flush_all();
    if (processor->dispatched_count() != 1)
        throw std::runtime_error("expected one K0 dispatch");

    for (std::size_t i = 0; i < output.size(); ++i)
        output[i] = std::bit_cast<float>(memory->read32(d_base + i * sizeof(float)));
    const auto mismatch = std::ranges::mismatch(output, data.expected);
    if (mismatch.in1 != output.end())
        throw std::runtime_error(std::string(workload.name) + " GEMM or padding mismatch at slot "
                                 + std::to_string(mismatch.in1 - output.begin()) + ": expected "
                                 + std::to_string(*mismatch.in2) + ", observed "
                                 + std::to_string(*mismatch.in1));
    const auto cells = workload.m * workload.n * workload.batches;
    std::cout << workload.name << " matched " << cells << " CPU GEMM cells and preserved "
              << output.size() - cells << " padding slots\n";
}

}

int main(int argc, char** argv)
{
    try {
        if (argc != 4)
            throw std::invalid_argument("expected ROCJITSU_PROFILE K0_CODE_OBJECT K0_SYMBOL");
        for (const auto& workload : cases)
            check_gemm(argv[1], argv[2], argv[3], workload);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
