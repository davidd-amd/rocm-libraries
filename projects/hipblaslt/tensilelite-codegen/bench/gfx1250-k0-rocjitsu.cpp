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

void replay(const char* profile, const char* image, const char* symbol,
            std::span<const std::byte> packet, unsigned groups, unsigned threads,
            const auto& prepare, const auto& verify)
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

    const auto upload = [memory](std::span<const std::byte> bytes, std::uint64_t address) {
        memory->load_image(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), address);
    };
    prepare(upload);
    upload(packet, packet_base);

    auto* processor = soc->xcd(0)->command_processor();
    rocjitsu::test::AqlQueue queue(memory, processor);
    queue.dispatch(image_base + descriptor, groups * threads, threads, packet_base);
    engine.run();
    soc->flush_all();
    if (processor->dispatched_count() != 1)
        throw std::runtime_error("expected one K0 dispatch");

    verify([memory](std::uint64_t address) {
        return std::bit_cast<float>(memory->read32(address));
    });
}

bool check_gemm(const char* profile, const char* image, const char* symbol,
                const k0_bench::workload& workload, bool pointer_array = false,
                bool wrong_second_a = false)
{
    const k0_bench::problem data(workload);
    auto packet = data.args;
    const std::array bases{a_base, b_base, c_base, d_base};
    constexpr std::array tables{0x600000UL, 0x610000UL, 0x620000UL, 0x630000UL};
    const auto batch_span = [](auto& data, unsigned batch, unsigned batches) {
        const auto length = data.size() / batches;
        return std::span(data).subspan(batch * length, length);
    };
    const auto matrix_address = [&](unsigned matrix, unsigned batch) {
        return bases[matrix] + batch * 0x40000 + k0_bench::pointer_array_byte_offsets[matrix];
    };
    if (pointer_array) {
        if (packet.batches != 2)
            throw std::runtime_error("pointer-array replay requires two batches");
        const unsigned stagger = workload.name == "pointer-array-staggered" ? 16u : 0u;
        packet = k0_bench::pointer_array_packet(packet, tables, stagger);
    } else {
        packet.a = a_base;
        packet.b = b_base;
        packet.c = c_base;
        packet.d = d_base;
    }
    const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
    auto output = pristine;
    replay(profile, image, symbol, std::as_bytes(std::span(&packet, 1)), packet.groups,
           k0_bench::threads / 2, [&](const auto& upload) {
        if (!pointer_array) {
            upload(std::as_bytes(std::span(data.a)), a_base);
            upload(std::as_bytes(std::span(data.b)), b_base);
            upload(std::as_bytes(std::span(data.c)), c_base);
            upload(std::as_bytes(std::span(pristine)), d_base);
            return;
        }
        for (unsigned matrix = 0; matrix < bases.size(); ++matrix) {
            const auto offset = k0_bench::pointer_array_byte_offsets[matrix];
            const std::array raw_addresses{matrix_address(matrix, 0) - offset,
                matrix_address(matrix, wrong_second_a && matrix == 0 ? 0 : 1) - offset};
            upload(std::as_bytes(std::span(raw_addresses)), tables[matrix]);
        }
        for (unsigned batch = 0; batch < packet.batches; ++batch) {
            upload(std::as_bytes(batch_span(data.a, batch, packet.batches)), matrix_address(0, batch));
            upload(std::as_bytes(batch_span(data.b, batch, packet.batches)), matrix_address(1, batch));
            upload(std::as_bytes(batch_span(data.c, batch, packet.batches)), matrix_address(2, batch));
            upload(std::as_bytes(batch_span(pristine, batch, packet.batches)), matrix_address(3, batch));
        }
    }, [&](const auto& read) {
        for (unsigned batch = 0; batch < packet.batches; ++batch) {
            auto batch_output = batch_span(output, batch, packet.batches);
            const auto base = pointer_array ? matrix_address(3, batch)
                                           : d_base + batch * batch_output.size_bytes();
            for (std::size_t i = 0; i < batch_output.size(); ++i)
                batch_output[i] = read(base + i * sizeof(float));
        }
    });
    const auto mismatch = std::ranges::mismatch(output, data.expected);
    if (wrong_second_a)
        return mismatch.in1 != output.end() &&
            std::size_t(mismatch.in1 - output.begin()) >= data.args.batch_d;
    if (mismatch.in1 != output.end())
        throw std::runtime_error(std::string(workload.name) + " GEMM or padding mismatch at slot "
                                 + std::to_string(mismatch.in1 - output.begin()) + ": expected "
                                 + std::to_string(*mismatch.in2) + ", observed "
                                 + std::to_string(*mismatch.in1));
    const auto cells = workload.m * workload.n * workload.batches;
    std::cout << workload.name << " matched " << cells << " CPU GEMM cells and preserved "
              << output.size() - cells << " padding slots\n";
    return true;
}

bool check_split_workspace(const char* profile, const char* image, const char* symbol,
                           const k0_bench::workload& workload, bool wrong_offset = false)
{
    constexpr std::uint64_t allocation = 0x700000;
    constexpr std::size_t guard_slots = 8;
    constexpr auto workspace = allocation + guard_slots * sizeof(float);
    const bool coalesced = workload.name.ends_with("-coalesced");
    const k0_bench::problem data(workload);
    const k0_bench::split_workspace_reference reference(data.args, coalesced);

    auto args = data.args;
    args.a = a_base;
    args.b = b_base;
    args.c = c_base;
    args.d = d_base;
    const auto packet = k0_bench::split_workspace_packet(
        args, workspace + (wrong_offset ? sizeof(float) : 0), coalesced);
    const std::vector<float> pristine(reference.values.size() + 2 * guard_slots, k0_bench::unwritten);
    auto observed = pristine;
    const std::vector<float> untouched(data.expected.size(), k0_bench::unwritten);
    replay(profile, image, symbol, std::as_bytes(std::span(&packet, 1)), packet.groups,
           k0_bench::threads / 2, [&](const auto& upload) {
        upload(std::as_bytes(std::span(data.a)), a_base);
        upload(std::as_bytes(std::span(data.b)), b_base);
        upload(std::as_bytes(std::span(untouched)), d_base);
        upload(std::as_bytes(std::span(pristine)), allocation);
    }, [&](const auto& read) {
        for (std::size_t i = 0; i < observed.size(); ++i)
            observed[i] = read(allocation + i * sizeof(float));
        for (std::size_t i = 0; i < untouched.size(); ++i)
            if (read(d_base + i * sizeof(float)) != untouched[i])
                throw std::runtime_error("split K0 wrote to the final D buffer");
    });

    const auto planes = std::span(observed).subspan(guard_slots, reference.values.size());
    auto expected = pristine;
    std::ranges::copy(reference.values, expected.begin() + guard_slots);
    if (wrong_offset)
        return observed != expected && observed[guard_slots] == k0_bench::unwritten &&
            observed[guard_slots + planes.size()] != k0_bench::unwritten;
    const auto mismatch = std::ranges::mismatch(observed, expected);
    if (mismatch.in1 != observed.end())
        throw std::runtime_error(std::string(workload.name) + " split plane or guard mismatch at slot "
                                 + std::to_string(mismatch.in1 - observed.begin()));
    auto final_d = untouched;
    reference.finish(data, planes, final_d);
    if (final_d != data.expected)
        throw std::runtime_error(std::string(workload.name) + " CPU conversion did not reproduce CPU GEMM");
    std::cout << workload.name << " matched " << planes.size()
              << " split-plane values, preserved workspace and D guards, and reproduced CPU GEMM\n";
    return true;
}

}

int main(int argc, char** argv)
{
    try {
        if (argc != 4)
            throw std::invalid_argument("expected ROCJITSU_PROFILE K0_CODE_OBJECT K0_SYMBOL");
        for (const auto& workload : cases)
            check_gemm(argv[1], argv[2], argv[3], workload);
        for (const auto& workload : k0_bench::pointer_array_workloads)
            check_gemm(argv[1], argv[2], argv[3], workload, true);
        if (!check_gemm(argv[1], argv[2], argv[3], k0_bench::pointer_array_workloads[0], true, true))
            throw std::runtime_error("wrong second-batch A base did not fail the batch oracle");
        std::cout << "wrong second-batch A base rejected by the CPU GEMM comparison\n";
        for (const auto& workload : k0_bench::split_workspace_workloads)
            check_split_workspace(argv[1], argv[2], argv[3], workload);
        if (!check_split_workspace(argv[1], argv[2], argv[3], k0_bench::split_workspace_workloads[0], true))
            throw std::runtime_error("wrong workspace offset did not fail the split oracle and overwrite the guard");
        std::cout << "wrong workspace offset rejected by the split-plane and guard comparison\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
