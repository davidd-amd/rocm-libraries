// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "split-k-inputs.hpp"
#include "stream-k-inputs.hpp"
#include "gfx1250-ordinary-row0-inputs.hpp"
#include "gfx1250-row246-inputs.hpp"
#include "gfx1250-row30-inputs.hpp"
#include "gfx1250-row39-inputs.hpp"
#include "k1-inputs.hpp"
#include "k1-catalog-inputs.hpp"
#include "k1-fp8-inputs.hpp"

#include "gfx90a-scratch-queue.hpp"
#include "embedded_schema.h"
#include "rocjitsu/code/executable.h"
#include "rocjitsu/config/config_loader.h"
#include "rocjitsu/vm/plugins/plugin_loader.h"
#include "rocjitsu/vm/soc.h"
#include "simdojo/sim/simulation.h"
#include "util/diagnostic.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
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
    {"one-three-block-group", 32, 32, 96},
    {"two-groups-and-remainder", 32, 64, 224},
    {"aligned-rows-with-masked-tail", 64, 64, 225, 2, 4},
    {"edge-tiles-with-sub-block-k", 33, 19, 19, 2, 1, 1},
    {"batched-beta-with-k-tail", 35, 17, 65, 2, 1, 1, 0, 0, 2},
    {"zero-alpha", 33, 17, 65, 2, 0, 0, 0, 0, 2, 0},
};

constexpr k0_bench::workload aligned_split_cases[]{
    {"aligned-split-interleaved", 32, 32, 192, 2, 0, 0, 0, 0, 2},
    {"aligned-split-coalesced", 32, 32, 224, 1, 0, 0, 0, 0, 2},
    {"aligned-split-masked-tail-coalesced", 32, 32, 225, 1, 4, 0, 0, 0, 2},
};

struct dispatch_request
{
    const char* image;
    std::string_view symbol;
    unsigned groups;
    unsigned threads;
    std::span<const std::byte> packet;
    std::uint64_t executable_address = image_base;
    std::uint64_t argument_address = packet_base;
    bool expect_no_memory = false;
};

struct row0_output_capture {
    struct matrix {
        std::uint64_t address;
        unsigned pitch;
        std::vector<unsigned char> seen;
        std::array<std::size_t, 2> widths{};
    };
    unsigned m, n;
    std::array<matrix, 2> operands;
    bool aligned;
};

struct tensor_panels {
    static constexpr unsigned panel_bytes = 2 * 32 * 256;
    static constexpr unsigned bank_bytes = 2 * panel_bytes;
    struct panel { unsigned stride, remaining, width, height, valid_width, valid_height; };
    struct bank_schedule {
        unsigned issued = 0, waited = 0, wmma = 0;
        std::array<unsigned, 4> wave_publications{};
    };
    std::map<std::uint64_t, panel> expected;
    std::map<std::uint32_t, bank_schedule> schedule;
    std::size_t issues = 0, reads = 0, global_elements = 0, clipped = 0;
    std::array<std::size_t, 8> slice_reads{};
    std::array<std::array<std::size_t, 2>, 8> a_slice_reads{};
    std::array<std::array<std::size_t, 2>, 8> b_k_slice_reads{};
    std::array<std::array<std::size_t, 2>, 8> b_transposed_slice_reads{};
    std::size_t a_issues = 0, b_issues = 0;
    unsigned rows = 32;
    std::array<unsigned, 2> tile{32, 32};
    tensilelite::kernel::fragment_grid fragments{};
    std::map<std::tuple<unsigned, bool, unsigned, unsigned, unsigned>, std::size_t> wide_reads;
    std::optional<row0_output_capture> output;
    bool large_tile() const { return tile == std::array{256u, 128u}; }
    unsigned plane_elements(bool a) const { return rows * tile[a ? 0 : 1]; }
    bool pair = false;
    bool double_bank = false;
    bool require_wave_zero = false;
    bool a_contiguous_m = false;
    bool b_contiguous_k = false;
    bool valid = true;

    void expect(std::uint64_t address, unsigned stride, unsigned width, unsigned height,
                unsigned valid_width, unsigned valid_height) {
        auto [entry, created] = expected.try_emplace(address,
            panel{stride, 0, width, height, valid_width, valid_height});
        if (!created && (entry->second.stride != stride || entry->second.width != width
            || entry->second.height != height || entry->second.valid_width != valid_width
            || entry->second.valid_height != valid_height))
            throw std::runtime_error("test matrix views alias at the same tensor origin");
        ++entry->second.remaining;
    }
};

struct tensor_bounds : rocjitsu::ExecutionPlugin {
    explicit tensor_bounds(tensor_panels& capture)
        : ExecutionPlugin("grouped-tensor-bounds"), capture(capture),
          footprint(std::max(capture.plane_elements(true), capture.plane_elements(false))) {}

    bool observes_tensor_dma_issue() const override { return true; }
    bool observes_tensor_dma_memory_access() const override { return true; }
    bool observes_memory_routing() const override { return true; }
    bool observes_before_execute_instruction() const override { return capture.double_bank; }
    bool observes_after_execute_instruction() const override { return false; }
    bool requires_serial_hot_hooks() const override { return true; }

    void onAmdgpuTensorDmaIssued(const rocjitsu::amdgpu::TensorDmaIssueObservation& issue,
                                const rocjitsu::amdgpu::Wavefront& wf) override {
        ++capture.issues;
        if (capture.require_wave_zero)
            capture.valid &= wf.wave_in_group() == 0;
        if (!issue.is_load || issue.lds_ranges.size() != 1) {
            capture.valid = false;
            return;
        }
        const auto& range = issue.lds_ranges.front();
        auto offset = range.address - wf.lds_base();
        if (capture.double_bank) {
            auto& schedule = capture.schedule[wf.wg_id()];
            capture.valid &= offset / tensor_panels::bank_bytes == (schedule.issued / 2) % 2 && wf.wave_in_group() == 0;
            capture.valid &= schedule.issued < schedule.waited * 2 + 2;
            ++schedule.issued;
            offset %= tensor_panels::bank_bytes;
        }
        if (offset == 0 && range.bytes == 2 * capture.plane_elements(false))
            ++capture.b_issues;
        else if (capture.pair && offset == 2 * capture.plane_elements(false)
                 && range.bytes == 2 * capture.plane_elements(true))
            ++capture.a_issues;
        else
            capture.valid = false;
    }

    void onAmdgpuBeforeExecuteInstruction(std::uint64_t, const rocjitsu::Instruction& inst,
                                         rocjitsu::amdgpu::Wavefront& wave) override {
        const std::string_view mnemonic = inst.mnemonic();
        if (mnemonic == "s_barrier_wait") {
            ++capture.schedule[wave.wg_id()].wave_publications.at(wave.wave_in_group());
        }
        if (wave.wave_in_group() != 0) {
            capture.valid &= mnemonic != "s_wait_tensorcnt";
            return;
        }
        if (mnemonic.starts_with("v_wmma_f32") || mnemonic == "s_wait_tensorcnt") {
            auto& schedule = capture.schedule[wave.wg_id()];
            if (mnemonic == "s_wait_tensorcnt") {
                capture.valid &= schedule.issued == (schedule.waited + 1) * 2;
                capture.valid &= schedule.wmma == (schedule.waited == 0 ? 0 : 8);
                ++schedule.waited;
                schedule.wmma = 0;
            } else if (schedule.issued > schedule.waited * 2) {
                ++schedule.wmma;
            }
        }
    }

    void onAmdgpuTensorDmaMemoryAccess(const rocjitsu::amdgpu::TensorDmaMemoryAccessObservation& access) override {
        ++capture.reads;
        if (access.addresses.empty() || access.addresses.size() > footprint.size()) {
            capture.valid = false;
            return;
        }
        auto addresses = std::span(footprint).first(access.addresses.size());
        if (access.mnemonic != "tensor_load_to_lds" || !access.is_load || access.element_size_bytes != 2
            || !access.addresses.copy_to(addresses)) {
            capture.valid = false;
            return;
        }
        const auto origin = addresses.front();
        const auto match = capture.expected.find(origin);
        if (match == capture.expected.end() || !match->second.remaining ||
            access.tile_dim0 != match->second.width || access.tile_dim1 != match->second.height) {
            capture.valid = false;
            return;
        }
        const auto stride = match->second.stride;
        const auto width = match->second.valid_width;
        if (addresses.size() != width * match->second.valid_height) {
            capture.valid = false;
            return;
        }
        capture.global_elements += addresses.size();
        if (width < match->second.width || match->second.valid_height < match->second.height)
            ++capture.clipped;
        --match->second.remaining;
        for (unsigned i = 0; i < addresses.size(); ++i)
            capture.valid &= addresses[i] == origin + 2 * (i / width * stride + i % width);
    }

    void onAmdgpuMemoryAccessRouted(const rocjitsu::amdgpu::MemoryAccessObservation& access,
                                  const rocjitsu::amdgpu::Wavefront& wave) override {
        if (capture.output && access.route == rocjitsu::amdgpu::MemoryRoute::GLOBAL)
            check_row0_output(access);
        const bool direct = capture.pair && access.mnemonic == "ds_load_b128";
        if ((!capture.large_tile() && capture.rows != 256) || access.route != rocjitsu::amdgpu::MemoryRoute::LOCAL ||
            (!direct && access.mnemonic != "ds_load_tr16_b128"))
            return;
        if (!access.is_load || access.wavefront_size != 32 || access.request_lane_mask != 0xffffffffu ||
            access.valid_lane_mask != 0xffffffffu || !access.secondary_addresses.empty()) {
            capture.valid = false;
            return;
        }
        if (capture.large_tile()) {
            check_wide_fragment(access, wave, direct);
            return;
        }
        const auto base = wave.lds_base();
        const auto relative_address = [&](std::uint64_t address) {
            const auto relative = address - base;
            if (capture.double_bank) {
                const auto found = capture.schedule.find(wave.wg_id());
                if (found != capture.schedule.end()) {
                    const auto publications = found->second.wave_publications.at(wave.wave_in_group());
                    capture.valid &= publications != 0 && relative < 2 * tensor_panels::bank_bytes
                        && relative / tensor_panels::bank_bytes == (publications - 1) % 2;
                }
                return relative % tensor_panels::bank_bytes;
            }
            return relative;
        };
        if (direct) {
            constexpr unsigned row_bytes = 512, panel_bytes = tensor_panels::panel_bytes;
            const auto start = relative_address(access.addresses.front());
            const bool a_read = start >= panel_bytes;
            const auto panel_offset = a_read ? panel_bytes : 0;
            const auto first = start - panel_offset;
            if (first >= panel_bytes || (first % 32) != 0 ||
                (a_read ? capture.a_contiguous_m : !capture.b_contiguous_k)) {
                capture.valid = false;
                return;
            }
            const auto slice = first % row_bytes / 64;
            const auto second = (first % 64) / 32;
            auto& slices = a_read ? capture.a_slice_reads : capture.b_k_slice_reads;
            ++slices[slice][second];
            const unsigned wave_coordinate = a_read ? wave.wave_in_group() % 2 : wave.wave_in_group() / 2;
            for (unsigned lane = 0; lane < 32; ++lane) {
                const auto relative = relative_address(access.addresses[lane]) - panel_offset;
                if (relative >= panel_bytes) {
                    capture.valid = false;
                    continue;
                }
                const auto row_bytes_index = relative % row_bytes;
                const auto expected = slice * 64 + second * 32 + (lane / 16) * 16;
                capture.valid &= relative / row_bytes == 16 * wave_coordinate + lane % 16 && row_bytes_index == expected;
            }
            return;
        }
        const auto start = relative_address(access.addresses.front());
        const bool a_read = start >= tensor_panels::panel_bytes;
        if (capture.a_contiguous_m && (a_read || !capture.b_contiguous_k)) {
            constexpr unsigned stride = 32;
            constexpr unsigned slice_bytes = 2 * stride * 32;
            const auto panel_offset = a_read ? tensor_panels::panel_bytes : 0;
            const auto relative = start - panel_offset;
            const auto slice = relative / slice_bytes;
            const auto second = (relative % slice_bytes) / (slice_bytes / 2);
            if (slice >= capture.a_slice_reads.size()) {
                capture.valid = false;
                return;
            }
            auto& slices = a_read ? capture.a_slice_reads : capture.b_transposed_slice_reads;
            ++slices[slice][second];
            const auto wave_free = 16 * (a_read ? wave.wave_in_group() % 2 : wave.wave_in_group() / 2);
            for (unsigned lane = 0; lane < 32; ++lane) {
                const auto free = wave_free + lane % 16;
                const auto k = 32 * slice + 16 * second + 8 * (lane / 16) + lane % 8;
                const auto expected = panel_offset + 2 * (k * stride + (free & ~7u));
                capture.valid &= relative_address(access.addresses[lane]) == expected;
            }
            return;
        }
        if (capture.b_contiguous_k) {
            capture.valid = false;
            return;
        }
        const auto slice = relative_address(access.addresses.front()) / 2048;
        if (slice >= capture.slice_reads.size()) {
            capture.valid = false;
            return;
        }
        ++capture.slice_reads[slice];
        for (auto address : access.addresses) {
            const auto offset = relative_address(address);
            capture.valid &= offset / 2048 == slice && offset % 2048 + 16 <= 2048;
        }
    }

    void check_row0_output(const rocjitsu::amdgpu::MemoryAccessObservation& access) {
        auto& output = *capture.output;
        auto& matrix = output.operands[access.is_load ? 0 : 1];
        auto lanes = access.request_lane_mask & access.valid_lane_mask
            & ~(access.scratch_lane_mask | access.flat_local_lane_mask | access.flat_dds_lane_mask);
        const auto bytes = access.element_size_bytes * access.elements_per_lane;
        while (lanes) {
            const auto lane = static_cast<unsigned>(std::countr_zero(lanes));
            lanes &= lanes - 1;
            const auto start = access.addresses[lane];
            const auto end = matrix.address + 4ull * matrix.pitch * output.n;
            if (start < matrix.address || start >= end)
                continue;
            capture.valid &= (bytes == 4 || bytes == 16) && (start - matrix.address) % 4 == 0;
            if (bytes != 4 && bytes != 16)
                continue;
            for (unsigned element = 0; element < access.elements_per_lane; ++element) {
                if (!access.element_lane_masks.empty()
                    && (access.element_lane_masks[element] & (std::uint64_t{1} << lane)) == 0)
                    continue;
                for (unsigned byte = 0; byte < access.element_size_bytes; byte += 4) {
                    const auto address = start + element * access.element_size_bytes + byte;
                    const auto slot = (address - matrix.address) / 4;
                    const auto row = slot % matrix.pitch, column = slot / matrix.pitch;
                    if (column >= output.n || row >= output.m) {
                        capture.valid = false;
                        continue;
                    }
                    const bool vector = output.aligned && (row / 256 + 1) * 256 <= output.m
                        && (column / 128 + 1) * 128 <= output.n;
                    capture.valid &= (bytes == 16) == vector && matrix.seen[column * output.m + row]++ == 0;
                    ++matrix.widths[bytes == 16 ? 1 : 0];
                }
            }
        }
    }

    void check_wide_fragment(const rocjitsu::amdgpu::MemoryAccessObservation& access,
                             const rocjitsu::amdgpu::Wavefront& wave, bool direct) {
        const auto base = wave.lds_base();
        const auto origin = access.addresses.front() - base;
        const unsigned b_bytes = 2 * capture.plane_elements(false);
        if (origin >= b_bytes + 2 * capture.plane_elements(true) || origin % 2) {
            capture.valid = false;
            return;
        }
        const bool read_a = origin >= b_bytes;
        const bool expected_direct = read_a ? !capture.a_contiguous_m : capture.b_contiguous_k;
        if (direct != expected_direct) {
            capture.valid = false;
            return;
        }
        const unsigned panel = read_a ? b_bytes : 0;
        const unsigned pitch = direct ? capture.rows : capture.tile[read_a ? 0 : 1];
        const auto element = (origin - panel) / 2;
        const auto first_free = direct ? element / pitch : element % pitch;
        const auto first_k = direct ? element % pitch : element / pitch;
        const unsigned wave_index = wave.wave_in_group();
        const unsigned waves_m = capture.tile[0] / (16 * capture.fragments.rows);
        const unsigned count = read_a ? capture.fragments.rows : capture.fragments.columns;
        const unsigned free_base = 16 * count * (read_a ? wave_index % waves_m : wave_index / waves_m);
        if (first_free < free_base || first_free >= free_base + 16 * count ||
            first_free % 16 || first_k >= capture.rows || first_k % 16) {
            capture.valid = false;
            return;
        }
        const unsigned fragment = (first_free - free_base) / 16;
        const unsigned slice = first_k / 32, half = first_k % 32 / 16;
        ++capture.wide_reads[{wave_index, read_a, fragment, slice, half}];
        for (unsigned lane = 0; lane < 32; ++lane) {
            const auto free = first_free + lane % 16;
            const auto k = first_k + 8 * (lane / 16);
            const auto index = direct ? free * pitch + k : (k + lane % 8) * pitch + (free & ~7u);
            capture.valid &= access.addresses[lane] == base + panel + 2 * index;
        }
    }

    tensor_panels& capture;
    std::vector<std::uint64_t> footprint;
};

struct buffer_bounds : rocjitsu::ExecutionPlugin
{
    struct buffer {
        std::uint64_t address;
        std::uint64_t size;
    };
    struct bad_access {
        std::uint64_t address;
        std::uint64_t bytes;
        std::string operation;
    };

    buffer_bounds() : ExecutionPlugin("gemm-buffer-bounds") {}

    bool observes_memory_routing() const override { return true; }
    bool observes_before_execute_instruction() const override { return false; }
    bool observes_after_execute_instruction() const override { return false; }
    bool observes_memory_instruction_routing() const override { return false; }
    bool requires_serial_hot_hooks() const override { return true; }

    void onAmdgpuMemoryAccessRouted(const rocjitsu::amdgpu::MemoryAccessObservation& access) override
    {
        using rocjitsu::amdgpu::MemoryRoute;
        if (access.route != MemoryRoute::GLOBAL && access.route != MemoryRoute::SCALAR)
            return;
        auto lanes = access.request_lane_mask & access.valid_lane_mask
                   & ~(access.scratch_lane_mask | access.flat_local_lane_mask | access.flat_dds_lane_mask);
        while (lanes && !violation) {
            const auto lane = static_cast<unsigned>(std::countr_zero(lanes));
            lanes &= lanes - 1;
            for (unsigned element = 0; element < access.elements_per_lane && !violation; ++element) {
                if (!access.element_lane_masks.empty()
                    && ((access.element_lane_masks[element] >> lane) & 1u) == 0)
                    continue;
                const auto bytes = access.element_size_bytes;
                const auto address = access.addresses[lane] + std::uint64_t{element} * bytes;
                ++requests;
                const auto fits = [&](const buffer& span) {
                    return address >= span.address && bytes <= span.size
                        && address - span.address <= span.size - bytes;
                };
                if (std::ranges::none_of(buffers, fits))
                    violation = bad_access{address, bytes, std::string(access.mnemonic)};
            }
        }
    }

    std::vector<buffer> buffers;
    std::optional<bad_access> violation;
    std::size_t requests = 0;
};

void simulate(const char* profile, const auto& run,
              rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250, bool collect_metrics = false,
              std::uint64_t minimum_tick_budget = 0, tensor_panels* tensor = nullptr)
{
    util::StringDiagnostic diagnostic;
    auto config = rocjitsu::config::load_config(profile, rocjitsu::kEmbeddedSchema,
                                                diagnostic.emitter());
    if (config.failed())
        throw std::runtime_error(diagnostic.message());
    auto loaded = std::move(config).value();
    if (loaded.target != target)
        throw std::runtime_error("simulator profile target differs from replay target");

    auto* soc = loaded.soc();
    auto* memory = loaded.memory();
    loaded.engine_config.num_threads = 1;
    if (loaded.engine_config.max_ticks && loaded.engine_config.max_ticks < minimum_tick_budget)
        loaded.engine_config.max_ticks = minimum_tick_budget;
    simdojo::SimulationEngine engine(loaded.engine_config);
    engine.topology().set_root(loaded.take_root());
    if (loaded.wire_links(engine.topology(), diagnostic.emitter()).failed()
        || engine.create(diagnostic.emitter()).failed())
        throw std::runtime_error(diagnostic.message());

    std::shared_ptr<rocjitsu::ExecutionPluginGroup> plugins;
    if (collect_metrics) {
        std::ifstream config_file(profile);
        if (!config_file)
            throw std::runtime_error("unable to read simulator plugin configuration");
        const std::string source{std::istreambuf_iterator<char>(config_file), {}};
        auto group = rocjitsu::PluginLoader::configure_plugin_group(source, {}, diagnostic.emitter());
        if (group.failed())
            throw std::runtime_error(diagnostic.message());
        plugins = std::move(group).value();
    }
    buffer_bounds* bounds = nullptr;
    if (std::getenv("TL_ROCJITSU_CHECK_BUFFERS")) {
        if (!plugins)
            plugins = std::make_shared<rocjitsu::ExecutionPluginGroup>(rocjitsu::PluginSinkConfig{});
        auto check = std::make_unique<buffer_bounds>();
        bounds = check.get();
        if (!plugins->add(std::move(check)))
            throw std::runtime_error("unable to attach the GEMM buffer bounds check");
    }
    if (tensor) {
        if (!plugins)
            plugins = std::make_shared<rocjitsu::ExecutionPluginGroup>(rocjitsu::PluginSinkConfig{});
        if (!plugins->add(std::make_unique<tensor_bounds>(*tensor)))
            throw std::runtime_error("unable to attach the grouped Tensor DMA bounds check");
    }
    if (plugins) {
        soc->set_plugin_group(plugins);
        plugins->onInit();
    }

    const auto upload = [memory, bounds](std::span<const std::byte> bytes, std::uint64_t address) {
        memory->load_image(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), address);
        if (bounds && !bytes.empty())
            bounds->buffers.push_back({address, bytes.size()});
    };
    const auto read = [memory](std::uint64_t address) {
        return std::bit_cast<float>(memory->read32(address));
    };
    auto* processor = soc->xcd(0)->command_processor();
    std::optional<rocjitsu::test::AqlQueue> queue;
    std::optional<tensilelite::bench::gfx90a_scratch_queue> scratch_queue;
    if (const auto* requested = std::getenv("TL_ROCJITSU_GFX90A_SCRATCH_QUEUE");
        requested && std::string_view(requested) == "1") {
        if (target != ROCJITSU_CODE_TARGET_GFX90A)
            throw std::invalid_argument("the scratch replay queue requires a gfx90a profile");
        scratch_queue.emplace(*memory, *processor);
    } else {
        queue.emplace(memory, processor);
    }
    const auto dispatch = [&](const dispatch_request& request) {
        rocjitsu::Executable executable(request.image);
        if (!executable.is_valid())
            throw std::runtime_error("unable to open code object " + std::string(request.image));
        auto* object = executable.code_object(target, 0);
        if (!object)
            throw std::runtime_error("missing code object for the replay target");
        const auto descriptor = object->kernel_descriptor_offset(std::string(request.symbol));
        if (!descriptor)
            throw std::runtime_error("missing kernel descriptor for " + std::string(request.symbol));
        object->load_to_memory(memory, request.executable_address);
        upload(request.packet, request.argument_address);
        const auto previous_dispatches = processor->dispatched_count();
        // The first dword pair is the signal kind. The second holds its completion value.
        constexpr std::uint64_t signal_address = packet_base + 0x2000;
        constexpr std::uint64_t signal_value_address = signal_address + 8;
        const std::array<std::uint64_t, 8> signal{1, 1};
        upload(std::as_bytes(std::span(signal)), signal_address);
        hsa_kernel_dispatch_packet_t aql{};
        aql.header = HSA_PACKET_TYPE_KERNEL_DISPATCH;
        aql.setup = 1;
        aql.workgroup_size_x = request.threads;
        aql.workgroup_size_y = aql.workgroup_size_z = 1;
        aql.grid_size_x = request.groups * request.threads;
        aql.grid_size_y = aql.grid_size_z = 1;
        aql.kernel_object = request.executable_address + descriptor;
        aql.kernarg_address = reinterpret_cast<void*>(request.argument_address);
        aql.completion_signal.handle = signal_address;
        if (bounds) {
            bounds->requests = 0;
            bounds->violation.reset();
        }
        if (scratch_queue)
            scratch_queue->submit(aql);
        else
            queue->submit(aql);
        // Stop at packet completion so a second dispatch can use the same GPU memory.
        constexpr unsigned max_events = 10000000;
        unsigned events = 0;
        for (; events < max_events && memory->read64(signal_value_address) != 0; ++events)
            if (!engine.step())
                break;
        soc->flush_all();
        const auto remaining = memory->read64(signal_value_address);
        if (remaining != 0 || processor->dispatched_count() != previous_dispatches + 1)
            throw std::runtime_error("dispatch did not complete after " + std::to_string(events) +
                " simulator events, completion signal=" + std::to_string(remaining) +
                ", compute packets=" + std::to_string(processor->dispatched_count() - previous_dispatches) +
                ", simulator exit=" + engine.last_exit().message + ", symbol=" + std::string(request.symbol));
        if (bounds && bounds->violation) {
            const auto& [address, bytes, op] = *bounds->violation;
            throw std::runtime_error(op + " requested " + std::to_string(bytes) +
                                     " bytes outside uploaded buffers at " + std::to_string(address));
        }
        if (bounds && request.expect_no_memory && bounds->requests != 0)
            throw std::runtime_error("rejected GEMM accessed memory");
        if (bounds && !request.expect_no_memory && bounds->requests == 0)
            throw std::runtime_error("GEMM buffer bounds check saw no issued memory accesses");
    };
    run(upload, read, dispatch);
    if (plugins)
        plugins->onShutdown();
}

void replay(const char* profile, const char* image, const char* symbol,
            std::span<const std::byte> packet, unsigned groups, unsigned threads,
            const auto& prepare, const auto& verify,
            rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250, bool collect_metrics = false,
            tensor_panels* tensor = nullptr, bool expect_no_memory = false)
{
    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        prepare(upload);
        dispatch({.image = image, .symbol = symbol, .groups = groups, .threads = threads,
                  .packet = packet, .expect_no_memory = expect_no_memory});
        verify(read);
    }, target, collect_metrics, 0, tensor);
}

using matrix_storage = tensilelite::codegen::k0_output_format;
using k0_bench::encode_narrow;
using k0_bench::decode_narrow;
using k0_bench::encode_bf16_inputs;

struct replay_precision {
    bool bf16_inputs = false;
    matrix_storage output = matrix_storage::f32;
};

replay_precision parse_precision(std::string_view ab, std::string_view cd)
{
    if (ab != "f16" && ab != "bf16")
        throw std::invalid_argument("expected f16 or bf16 for A and B");
    if (cd == "f32") return {ab == "bf16", matrix_storage::f32};
    if (cd == "f16") return {ab == "bf16", matrix_storage::f16};
    if (cd == "bf16") return {ab == "bf16", matrix_storage::bf16};
    throw std::invalid_argument("expected f32, f16 or bf16 for C and D");
}

std::size_t storage_bytes(matrix_storage format)
{
    return format == matrix_storage::f32 ? sizeof(float) : sizeof(std::uint16_t);
}

float rounded_output(float value, matrix_storage format)
{
    return format == matrix_storage::f32 ? value : decode_narrow(encode_narrow(value, format), format);
}

void upload_output(const auto& upload, std::span<const float> values, std::uint64_t address,
                   matrix_storage format)
{
    if (format == matrix_storage::f32) {
        upload(std::as_bytes(values), address);
        return;
    }
    std::vector<std::uint16_t> packed;
    packed.reserve(values.size());
    for (float value : values)
        packed.push_back(encode_narrow(value, format));
    upload(std::as_bytes(std::span(packed)), address);
}

std::uint16_t read_narrow_output_bits(const auto& read, std::uint64_t address)
{
    const auto word = std::bit_cast<std::uint32_t>(read(address & ~std::uint64_t{3}));
    return static_cast<std::uint16_t>(word >> (8 * (address & 3)));
}

float read_output(const auto& read, std::uint64_t address, matrix_storage format)
{
    if (format == matrix_storage::f32)
        return read(address);
    return decode_narrow(read_narrow_output_bits(read, address), format);
}

using k1_bench::decode_fp8_fnuz;
using k1_bench::mixed_fp8_geometry;
using k1_bench::fp8_32x16;
using k1_bench::fp8_64x16;

enum class fp8_control { correct, wrong_width, wrong_format };

std::uint8_t encode_ocp_counterexample(std::uint8_t fnuz) {
    const auto magnitude = fnuz & 0x7f;
    if (magnitude == 0)
        return 0;
    const auto equivalent = magnitude < 16 ? magnitude / 2 : magnitude - 8;
    return static_cast<std::uint8_t>((fnuz & 0x80) | equivalent);
}

enum class grouped_fp8_output { plain, mixed, late_activation_fault };

struct fp8_epilogue_case {
    bool scalar_scales = false;
    std::optional<float> a, b;
    bool order_probe = false;
    grouped_fp8_output grouped_output = grouped_fp8_output::plain;
};

void check_shared_mixed_fp8(const char* profile, const char* image, const char* symbol, bool fp8_a,
                            unsigned m, unsigned n, unsigned k, unsigned batches, fp8_control control,
                            fp8_epilogue_case epilogue = {}, mixed_fp8_geometry geometry = fp8_32x16,
                            std::optional<k1_bench::route> grouped_route = {}) {
    const auto operand = fp8_a ? k1_bench::fp8_operand::a : k1_bench::fp8_operand::b;
    k1_bench::fp8_fixture_inputs data(operand, {m, n, k, batches}, geometry, epilogue.order_probe);
    auto common = data.args;
    const auto [rows, columns, threads] = geometry.launch;
    const float alpha = common.alpha, beta = common.beta;
    constexpr float guard = k1_bench::fp8_output_sentinel;
    constexpr unsigned padding = k1_bench::fp8_d_guard_elements;
    const float effective_alpha = (alpha * epilogue.a.value_or(1.0f)) * epilogue.b.value_or(1.0f);
    std::vector<float> d(data.output_slots(), guard);
    auto expected = d;
    auto second_expected = grouped_route ? d : std::vector<float>{};
    constexpr float second_scale_a = k1_bench::fp8_row35_scales[2];
    constexpr float second_scale_b = k1_bench::fp8_row35_scales[3];
    const float second_alpha = (alpha * second_scale_a) * second_scale_b;
    const bool mixed_output = epilogue.grouped_output != grouped_fp8_output::plain;
    const bool late_fault = epilogue.grouped_output == grouped_fp8_output::late_activation_fault;
    if (mixed_output && !grouped_route)
        throw std::invalid_argument("mixed FP8 epilogues require grouped records");

    constexpr std::array<std::uint64_t, 2> row_scale_addresses{0x580000, 0x581000};
    constexpr std::array<std::uint64_t, 2> bias_addresses{0x590000, 0x591000};
    constexpr std::array bias_formats{matrix_storage::f32, matrix_storage::f16};
    constexpr float clamp_min = -0.75f, clamp_max = 1.5f;
    // Public external byte 164 is reserved. Zero means this bias is shared across batches.
    const unsigned bias_stride = grouped_route == k1_bench::route::packed ? m + 4 : 0;
    std::array<std::vector<float>, 2> row_scales, biases;
    if (mixed_output) {
        for (unsigned record = 0; record < row_scales.size(); ++record) {
            row_scales[record].resize(m);
            biases[record].resize(bias_stride ? batches * bias_stride : m, guard);
            for (unsigned row = 0; row < m; ++row) {
                row_scales[record][row] = 0.25f * (1 + (row*3 + record*2) % 7);
                for (unsigned batch = 0; batch < (bias_stride ? batches : 1u); ++batch) {
                    const auto value = static_cast<int>((row*5 + batch*3 + record*4) % 13) - 6;
                    biases[record][batch*bias_stride + row] = 0.125f * value;
                }
            }
        }
    }
    const auto output = [&](unsigned record, unsigned batch, unsigned row, float product, float cv,
                            bool apply_activation) {
        if (!mixed_output)
            return rounded_output(product + cv*beta, matrix_storage::f16);
        const float scaled = product * row_scales[record][row];
        const float result = std::fma(cv, beta, scaled) + biases[record][batch*bias_stride + row];
        const float activated = !apply_activation ? result :
            record == 0 ? std::max(result, 0.0f) : std::clamp(result, clamp_min, clamp_max);
        return rounded_output(activated, matrix_storage::f16);
    };
    auto fault_expected = late_fault ? d : std::vector<float>{};
    for (const auto& point : data.output) {
        expected[point.slot] = output(0, point.batch, point.row, effective_alpha * point.dot, point.c, true);
        if (grouped_route)
            second_expected[point.slot] = output(1, point.batch, point.row, second_alpha * point.dot, point.c, true);
        if (late_fault)
            fault_expected[point.slot] = output(1, point.batch, point.row, second_alpha * point.dot, point.c, false);
    }
    auto& narrow = fp8_a ? data.a_narrow : data.b_narrow;
    auto& half = fp8_a ? data.a_half : data.b_half;
    if (control == fp8_control::wrong_width)
        std::ranges::transform(narrow, half.begin(), [](auto code) {
            return encode_narrow(decode_fp8_fnuz(code), matrix_storage::f16);
        });
    if (control == fp8_control::wrong_format)
        std::ranges::transform(narrow, narrow.begin(), encode_ocp_counterexample);

    common.a = a_base;
    common.b = b_base;
    common.c = c_base;
    common.d = d_base + padding*sizeof(std::uint16_t);
    constexpr std::uint64_t scale_base = 0x570000;
    const std::array scale_values{epilogue.a.value_or(1.0f), epilogue.b.value_or(1.0f)};
    const std::array<std::uint64_t, 2> scale_pointers{epilogue.a ? scale_base : 0,
        epilogue.b ? scale_base + sizeof(float) : 0};
    std::array<std::byte, 192> packet{};
    std::memcpy(packet.data(), &common, offsetof(k0_bench::launch_args, optional));
    if (epilogue.scalar_scales)
        std::memcpy(packet.data() + 104, scale_pointers.data(), sizeof(scale_pointers));
    auto packet_size = epilogue.scalar_scales ? 192u : 136u;
    auto launch_groups = common.groups;
    constexpr std::uint64_t second_d_base = d_base + 0x80000, records_base = 0x900000;
    constexpr auto records_guard = k1_bench::catalog_d_guard;
    constexpr auto records_guard_bytes = sizeof(records_guard);
    std::vector<std::uint32_t> guarded_records;
    if (grouped_route) {
        if (!epilogue.a || !epilogue.b || control != fp8_control::correct)
            throw std::invalid_argument("grouped FP8 replay requires both scale values and correct inputs");
        auto second = common;
        second.d = second_d_base + padding * sizeof(std::uint16_t);
        std::array inputs{common, second};
        if (mixed_output) {
            k0_bench::store_epilogue(inputs[0], {
                .scale=row_scale_addresses[0], .bias=bias_addresses[0], .bias_type=0,
                .bias_stride=bias_stride, .activation_type=static_cast<unsigned>(k0_bench::Activation::Relu)});
            k0_bench::store_epilogue(inputs[1], {
                .scale=row_scale_addresses[1], .bias=bias_addresses[1], .bias_type=4,
                .bias_stride=bias_stride,
                .activation_alpha=late_fault ? 0.0f : clamp_min,
                .activation_beta=late_fault ? 0.0f : clamp_max,
                .activation_type=static_cast<unsigned>(late_fault ? k0_bench::Activation::None : k0_bench::Activation::Clamp)});
        }
        const std::array scales{k1_bench::scalar_ab_addresses{scale_pointers[0], scale_pointers[1]},
            k1_bench::scalar_ab_addresses{scale_base + 2*sizeof(float), scale_base + 3*sizeof(float)}};
        const k1_bench::grouped_launch grouped(inputs, *grouped_route, {rows, columns},
                                               k1_bench::argument_packet::scaled_fp8, scales);
        const auto& records = grouped.records;
        guarded_records.resize(records.size() / sizeof(std::uint32_t) + 2 * records_guard.size());
        std::ranges::copy(records_guard, guarded_records.begin());
        std::memcpy(guarded_records.data() + records_guard.size(), records.data(), records.size());
        std::ranges::copy(records_guard, guarded_records.end() - records_guard.size());
        auto launch = grouped.arguments(records_base);
        launch.mapping = 1u | (1u << 16) | (k1_bench::gfx942_mi300x_compute_units << 22);
        const k1_bench::scaled_fp8_launch_args expanded{launch};
        std::memcpy(packet.data(), &expanded, sizeof(expanded));
        packet_size = sizeof(expanded);
        launch_groups = grouped.groups;
    }
    const auto launch = std::span(packet).first(packet_size);
    unsigned differing = 0;
    const bool use_fp8_upload = control != fp8_control::wrong_width;
    replay(profile, image, symbol, launch, launch_groups, threads, [&](const auto& upload) {
        upload(data.a_bytes(use_fp8_upload), a_base);
        upload(data.b_bytes(use_fp8_upload), b_base);
        upload(std::as_bytes(std::span(data.c)), c_base);
        upload_output(upload, d, d_base, matrix_storage::f16);
        if (grouped_route) {
            const std::array scales{scale_values[0], scale_values[1], second_scale_a, second_scale_b};
            upload(std::as_bytes(std::span(scales)), scale_base);
            if (mixed_output)
                for (unsigned record = 0; record < row_scales.size(); ++record) {
                    upload_output(upload, row_scales[record], row_scale_addresses[record], matrix_storage::f32);
                    upload_output(upload, biases[record], bias_addresses[record], bias_formats[record]);
                }
            upload_output(upload, d, second_d_base, matrix_storage::f16);
            upload(std::as_bytes(std::span(guarded_records)), records_base - records_guard_bytes);
        } else if (epilogue.scalar_scales) {
            upload(std::as_bytes(std::span(scale_values)), scale_base);
        }
    }, [&](const auto& read) {
        if (grouped_route) {
            for (std::size_t word = 0; word < guarded_records.size(); ++word) {
                const auto address = records_base - records_guard_bytes + word * sizeof(std::uint32_t);
                if (std::bit_cast<std::uint32_t>(read(address)) != guarded_records[word])
                    throw std::runtime_error("grouped FP8 record or record guard changed");
            }
            const std::array output_addresses{d_base, second_d_base};
            const std::array expected_outputs{std::span<const float>(expected), std::span<const float>(second_expected)};
            for (std::size_t record = 0; record < expected_outputs.size(); ++record)
                for (std::size_t i = 0; i < d.size(); ++i) {
                    const auto address = output_addresses[record] + i * sizeof(std::uint16_t);
                    const auto observed = read_narrow_output_bits(read, address);
                    const auto want = encode_narrow(expected_outputs[record][i], matrix_storage::f16);
                    const auto submitted = late_fault && record == 1
                        ? encode_narrow(fault_expected[i], matrix_storage::f16) : want;
                    if (observed != submitted)
                        throw std::runtime_error("grouped FP8 record " + std::to_string(record)
                            + " D mismatch at slot " + std::to_string(i) + ": expected FP16 bits "
                            + std::to_string(submitted) + ", observed " + std::to_string(observed));
                    if (submitted != want)
                        ++differing;
                }
            return;
        }
        for (std::size_t i = 0; i < d.size(); ++i) {
            const auto actual = read_output(read, d_base + i*sizeof(std::uint16_t), matrix_storage::f16);
            if (actual == expected[i])
                continue;
            const auto local = (i >= padding ? (i - padding) % common.batch_d : common.batch_d);
            const bool active = i >= padding && i < padding + common.batch_d*batches
                && local/common.stride_d < n && local%common.stride_d < m;
            if (!active || control == fp8_control::correct)
                throw std::runtime_error("shared unscaled FP8 mismatch at D slot " + std::to_string(i)
                    + ": expected " + std::to_string(expected[i]) + ", observed " + std::to_string(actual));
            ++differing;
        }
    }, ROCJITSU_CODE_TARGET_GFX942);
    if (grouped_route) {
        const std::size_t cells = m*n*batches;
        const auto route = *grouped_route == k1_bench::route::packed ? "packed" : "external";
        if (late_fault && differing == 0)
            throw std::runtime_error("dropping activation from the second grouped FP8 record changed no output");
        std::cout << route << " FNUZ " << (fp8_a ? 'A' : 'B') << " " << m << "x" << n << "x" << k << ", " << batches
                  << " batches per record: " << 2*cells << " exact FP16 D, "
                  << 2*(d.size()-cells-2*padding) << " untouched padding slots, "
                  << 4*padding << " D guard slots, and both records with guards match\n";
        if (mixed_output)
            std::cout << "M-row alpha vectors, FP32/FP16 D-row bias and ReLU/Clamp, bias batch stride "
                      << bias_stride << "\n";
        if (late_fault)
            std::cout << "Dropped Clamp changed " << differing << " active D slots in the second record only\n";
        return;
    }
    if (control == fp8_control::correct) {
        std::cout << "FNUZ " << (fp8_a ? 'A' : 'B') << " " << m << "x" << n << "x" << k
                  << ", " << batches << " batches";
        if (epilogue.scalar_scales)
            std::cout << ", scales " << epilogue.a.has_value() << epilogue.b.has_value();
        std::cout << ": " << m*n*batches << " F16 outputs and "
                  << d.size() - m*n*batches << " guards match\n";
        if (epilogue.order_probe) {
            const auto ordered = rounded_output(effective_alpha, matrix_storage::f16);
            const auto reversed = rounded_output((alpha * epilogue.b.value()) * epilogue.a.value(),
                                                 matrix_storage::f16);
            const auto combined = rounded_output(alpha * (epilogue.a.value() * epilogue.b.value()),
                                                 matrix_storage::f16);
            if (ordered != 1.0f || reversed != 1.0009765625f || combined != reversed)
                throw std::runtime_error("alpha-scale order witness does not distinguish reassociation");
            std::cout << "Scale order witness writes 1.0. Reversed or reassociated scales give 1.0009765625.\n";
        }
        return;
    }
    if (!differing)
        throw std::runtime_error("incorrect FP8 operand storage unexpectedly matched");
    std::cout << (control == fp8_control::wrong_width ? "two-byte FP16 storage" : "OCP E4M3 encoding")
              << " rejected numerically at " << differing << " active D slots, all guards intact\n";
}

void check_scaled_mixed_fp8(const char* profile, const char* image, const char* symbol,
                            bool fp8_a, mixed_fp8_geometry geometry) {
    const auto [rows, columns, _] = geometry.launch;
    const std::array shapes{std::array{rows, columns, geometry.depth, 1u},
                            std::array{rows + 8, columns + 3, geometry.depth*2 + 1, 2u}};
    for (const auto shape : shapes)
        for (bool a : {false, true})
            for (bool b : {false, true})
                check_shared_mixed_fp8(profile, image, symbol, fp8_a, shape[0], shape[1], shape[2],
                    shape[3], fp8_control::correct,
                    {.scalar_scales=true, .a=a ? std::optional<float>{0.75f} : std::nullopt,
                     .b=b ? std::optional<float>{-0.5f} : std::nullopt}, geometry);
    check_shared_mixed_fp8(profile, image, symbol, fp8_a, rows, columns, geometry.depth, 1,
        fp8_control::correct,
        {.scalar_scales=true, .a=std::bit_cast<float>(0x3f86625eu),
         .b=std::bit_cast<float>(0x3f431121u), .order_probe=true}, geometry);
}

void check_large_tensor_slices(tensor_panels& tensor, std::span<const std::size_t> expected_slices) {
    for (unsigned wave = 0; wave < 4; ++wave)
        for (bool a : {true, false}) {
            const auto count = a ? tensor.fragments.rows : tensor.fragments.columns;
            for (unsigned fragment = 0; fragment < count; ++fragment)
                for (unsigned slice = 0; slice < tensor.rows / 32; ++slice)
                    for (unsigned half = 0; half < 2; ++half)
                        if (tensor.wide_reads[{wave, a, fragment, slice, half}] != expected_slices[slice])
                            throw std::runtime_error("large Tensor DMA fragment plan did not cover the live LDS slices");
        }
}

std::size_t expect_ordinary_tensor_depth64(tensor_panels& tensor, const k0_bench::launch_args& packet) {
    const auto [rows, columns] = tensor.tile;
    const auto depth = tensor.rows;
    const auto min_stride_a = tensor.a_contiguous_m ? packet.m : packet.k;
    if (!packet.a || !packet.b || !packet.k || packet.k % depth
        || packet.stride_a < min_stride_a || packet.stride_b < packet.n
        || packet.stride_a % 8 || packet.stride_b % 8)
        return 0;

    std::size_t panels = 0;
    for (unsigned batch = 0; batch < packet.batches; ++batch) {
        const auto a = packet.a + 2ull * batch * packet.batch_a;
        const auto b = packet.b + 2ull * batch * packet.batch_b;
        if (a % 16 || b % 16)
            continue;
        for (unsigned m = 0; m + rows <= packet.m; m += rows)
            for (unsigned n = 0; n + columns <= packet.n; n += columns)
                for (unsigned k = 0; k < packet.k; k += depth) {
                    const auto [a_row, a_col] = tensor.a_contiguous_m ? std::pair{k, m} : std::pair{m, k};
                    const auto [a_width, a_height] = tensor.a_contiguous_m
                        ? std::pair{rows, depth} : std::pair{depth, rows};
                    tensor.expect(a + 2 * (std::uint64_t{a_row} * packet.stride_a + a_col),
                                  packet.stride_a, a_width, a_height, a_width, a_height);
                    tensor.expect(b + 2 * (std::uint64_t{k} * packet.stride_b + n),
                                  packet.stride_b, columns, depth, columns, depth);
                    ++panels;
                }
    }
    return panels;
}

struct gemm_replay_options
{
    bool pointer_array = false;
    bool wrong_second_a = false;
    bool print_summary = true;
    bool high_addresses = false;
    unsigned stagger = 0;
    bool align_first_batch_operands = false;
    unsigned gfx950_threads = 0;
    unsigned gfx950_tile_rows = 32;
    unsigned gfx950_tile_columns = 64;
    bool collect_metrics = false;
    std::optional<k0_bench::launch_geometry> gfx1250_geometry{};
    std::optional<rj_code_target_id_t> target{};
    std::uint64_t strided_spacing = a_base;
    matrix_storage output = matrix_storage::f32;
    std::optional<k0_bench::stream_k::replay_mode> stream_k;
    bool alpha_beta_packet = false;
    std::optional<tensilelite::kernel::operand_layout> ordinary_tensor_dma{};
};

bool check_gemm(const char* profile, const char* image, const char* symbol,
                const k0_bench::workload& workload, const k0_bench::problem& data,
                gemm_replay_options options)
{
    auto packet = data.args;
    const std::uint64_t address_offset = options.high_addresses ? 0x100000000 : 0;
    const auto strided_a = options.strided_spacing + address_offset + workload.shift_a * sizeof(std::uint16_t);
    const auto strided_b = 2 * options.strided_spacing + address_offset + workload.shift_b * sizeof(std::uint16_t);
    const auto strided_c = 3 * options.strided_spacing + address_offset;
    const auto strided_d = 4 * options.strided_spacing + address_offset;
    const std::array bases{a_base, b_base, c_base, d_base};
    const std::array tables{address_offset + 0x600000, address_offset + 0x610000,
                            address_offset + 0x620000, address_offset + 0x630000};
    const auto batch_span = [](auto& data, unsigned batch, unsigned batches) {
        const auto length = data.size() / batches;
        return std::span(data).subspan(batch * length, length);
    };
    const auto matrix_address = [&](unsigned matrix, unsigned batch) {
        const auto base = options.high_addresses
            ? address_offset + 0x1000000 + (2 * matrix + batch) * options.strided_spacing
            : bases[matrix] + batch * 0x40000;
        const auto address = base + k0_bench::pointer_array_byte_offsets[matrix];
        // Keep the same packet offsets while making only the first batch's A and B aligned.
        return options.align_first_batch_operands && batch == 0 && matrix < 2
            ? (address + 15) & ~std::uint64_t{15} : address;
    };
    if (options.pointer_array) {
        if (packet.batches != 2)
            throw std::runtime_error("pointer-array replay requires two batches");
        packet = k0_bench::pointer_array_packet(packet, tables, options.stagger);
    } else {
        packet.gsu |= options.stagger << 16;
        packet.a = packet.alpha == 0 ? 0 : strided_a;
        packet.b = packet.alpha == 0 ? 0 : strided_b;
        packet.c = packet.beta == 0 ? 0 : strided_c;
        packet.d = strided_d;
    }
    const auto target = options.target.value_or(options.gfx950_threads
        ? ROCJITSU_CODE_TARGET_GFX950 : ROCJITSU_CODE_TARGET_GFX1250);
    const auto default_threads = target == ROCJITSU_CODE_TARGET_GFX1250
        ? k0_bench::threads / 2 : k0_bench::threads;
    const auto threads = options.gfx1250_geometry ? options.gfx1250_geometry->threads
        : (options.gfx950_threads ? options.gfx950_threads : default_threads);
    if (options.gfx950_threads || options.gfx1250_geometry) {
        const auto [rows, columns, _] = options.gfx1250_geometry.value_or(k0_bench::launch_geometry{
            options.gfx950_tile_rows, options.gfx950_tile_columns, threads});
        packet.groups = ((packet.m + rows - 1) / rows) * ((packet.n + columns - 1) / columns) * packet.batches;
    }
    const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
    auto output = pristine;
    std::array<std::byte, k0_bench::stream_k::segment_bytes> stream_packet;
    auto bytes = std::as_bytes(std::span(&packet, 1));
    unsigned launch_groups = packet.groups;
    if (options.stream_k) {
        stream_packet = k0_bench::stream_k::pack(packet, *options.stream_k);
        bytes = std::span<const std::byte>(stream_packet);
        if (options.stream_k->persistent_grid)
            launch_groups = options.stream_k->persistent_grid;
    } else if (options.alpha_beta_packet) {
        // This strided layout puts the four unused batch offsets after stride C.
        bytes = bytes.first(136);
    }
    tensor_panels tensor;
    std::size_t expected_panels = 0;
    if (const auto& operands = options.ordinary_tensor_dma) {
        tensor.rows = 64;
        tensor.tile = {256, 128};
        tensor.fragments = {8, 4};
        tensor.pair = true;
        tensor.require_wave_zero = true;
        tensor.a_contiguous_m = operands->a == tensilelite::kernel::contiguous_axis::free;
        expected_panels = expect_ordinary_tensor_depth64(tensor, packet);
        if ((workload.name == "full" && expected_panels != 2)
            || (workload.name == "odd-a" && expected_panels != 0))
            throw std::runtime_error("ordinary DepthU64 fixture lost its expected DMA or scalar coverage");
    }
    replay(profile, image, symbol, bytes, launch_groups,
           threads, [&](const auto& upload) {
        if (options.stream_k) {
            const std::array<std::uint32_t, 1024> flags{};
            upload(std::as_bytes(std::span(flags)), k0_bench::stream_k::flag_address);
        }
        if (!options.pointer_array) {
            upload(std::as_bytes(std::span(data.a)), strided_a);
            upload(std::as_bytes(std::span(data.b)), strided_b);
            upload_output(upload, data.c, strided_c, options.output);
            upload_output(upload, pristine, strided_d, options.output);
            return;
        }
        for (unsigned matrix = 0; matrix < bases.size(); ++matrix) {
            const auto offset = k0_bench::pointer_array_byte_offsets[matrix];
            const std::array raw_addresses{matrix_address(matrix, 0) - offset,
                matrix_address(matrix, options.wrong_second_a && matrix == 0 ? 0 : 1) - offset};
            upload(std::as_bytes(std::span(raw_addresses)), tables[matrix]);
        }
        for (unsigned batch = 0; batch < packet.batches; ++batch) {
            upload(std::as_bytes(batch_span(data.a, batch, packet.batches)), matrix_address(0, batch));
            upload(std::as_bytes(batch_span(data.b, batch, packet.batches)), matrix_address(1, batch));
            upload_output(upload, batch_span(data.c, batch, packet.batches), matrix_address(2, batch), options.output);
            upload_output(upload, batch_span(pristine, batch, packet.batches), matrix_address(3, batch), options.output);
        }
    }, [&](const auto& read) {
        const auto bytes = storage_bytes(options.output);
        for (unsigned batch = 0; batch < packet.batches; ++batch) {
            auto batch_output = batch_span(output, batch, packet.batches);
            const auto base = options.pointer_array ? matrix_address(3, batch)
                                           : strided_d + batch * batch_output.size() * bytes;
            for (std::size_t i = 0; i < batch_output.size(); ++i)
                batch_output[i] = read_output(read, base + i * bytes, options.output);
        }
    }, target, options.collect_metrics, options.ordinary_tensor_dma ? &tensor : nullptr);
    if (options.ordinary_tensor_dma) {
        const std::array expected_slices{expected_panels, expected_panels};
        check_large_tensor_slices(tensor, expected_slices);
        if (!tensor.valid || tensor.issues != 2 * expected_panels || tensor.reads != 2 * expected_panels
            || tensor.a_issues != expected_panels || tensor.b_issues != expected_panels || tensor.clipped
            || tensor.global_elements != expected_panels * (tensor.plane_elements(true) + tensor.plane_elements(false))
            || !std::ranges::all_of(tensor.expected, [](const auto& entry) { return entry.second.remaining == 0; }))
            throw std::runtime_error("ordinary DepthU64 Tensor DMA footprints differ");
        std::cout << "Tensor DMA matched " << expected_panels << " A/B panel pairs, "
                  << tensor.global_elements << " in-range FP16 reads and every live LDS fragment\n";
    }
    const auto mismatch = std::ranges::mismatch(output, data.expected, [&](float actual, float expected) {
        return actual == rounded_output(expected, options.output);
    });
    if (options.wrong_second_a)
        return mismatch.in1 != output.end() &&
            std::size_t(mismatch.in1 - output.begin()) >= data.args.batch_d;
    if (mismatch.in1 != output.end())
        throw std::runtime_error(std::string(workload.name) + " GEMM or padding mismatch at slot "
                                 + std::to_string(mismatch.in1 - output.begin()) + ": expected "
                                 + std::to_string(*mismatch.in2) + ", observed "
                                 + std::to_string(*mismatch.in1));
    const auto cells = workload.m * workload.n * workload.batches;
    if (options.print_summary)
        std::cout << workload.name << " matched " << cells << " CPU GEMM cells and preserved "
                  << output.size() - cells << " padding slots\n";
    return true;
}

bool check_gemm(const char* profile, const char* image, const char* symbol,
                const k0_bench::workload& workload, gemm_replay_options options = {})
{
    return check_gemm(profile, image, symbol, workload, k0_bench::problem(workload), options);
}

void check_gfx950_stream_k(const char* profile, const char* image, const char* symbol, std::string_view mode)
{
    const auto& [rows, columns, threads] = k0_bench::stream_k::geometry;
    const auto options = [&](k0_bench::stream_k::replay_mode schedule) {
        return gemm_replay_options{.gfx950_threads=threads, .gfx950_tile_rows=rows,
            .gfx950_tile_columns=columns, .target=ROCJITSU_CODE_TARGET_GFX950, .stream_k=schedule};
    };
    if (mode == "--gfx950-stream-k-static") {
        const k0_bench::workload cases[]{
            {"stream-k-one-full-tile", 160, 32, 64},
            {"stream-k-two-full-tiles", 320, 32, 96},
            {"stream-k-four-workgroups-with-tails", 161, 33, 65, 1, 0, 0, 0, 0, -0.5f},
            {"stream-k-zero-k-beta-active", 160, 32, 0, 1, 0, 0, 0, 0, 1},
        };
        for (const auto& workload : cases)
            check_gemm(profile, image, symbol, workload, options({}));
    } else if (mode == "--gfx950-stream-k-persistent") {
        const std::pair<k0_bench::workload, unsigned> cases[]{
            {{"persistent-three-tiles-one-workgroup", 480, 32, 96}, 1},
            {{"persistent-ten-tiles-three-workgroups", 641, 33, 65, 1, 0, 0, 0, 0, -0.5f}, 3},
            {{"persistent-six-tiles-four-workgroups", 321, 33, 97}, 4},
            {{"persistent-eight-tiles-two-batches", 161, 33, 97, 2, 0, 0, 0, 0, 1}, 3},
            {{"persistent-zero-k-beta-active", 161, 33, 0, 2, 0, 0, 0, 0, 1}, 3},
        };
        for (const auto& [workload, grid] : cases)
            check_gemm(profile, image, symbol, workload, options({grid}));
    } else {
        using change = k0_bench::stream_k::packet_change;
        const k0_bench::workload workload{"persistent-rejected-packet", 161, 33, 65};
        auto data = k0_bench::problem(workload);
        std::fill(data.expected.begin(), data.expected.end(), k0_bench::unwritten);
        for (const auto mutation : {change::dynamic, change::partial, change::no_uniform, change::null_flags})
            check_gemm(profile, image, symbol, workload, data, options({3, mutation}));
    }
}

void check_gfx950_stream_k_dynamic(const char* profile, const char* image, const char* symbol,
                                  bool rejected)
{
    namespace stream_k = tensilelite::stream_k;
    constexpr auto geometry = k0_bench::stream_k::geometry;
    constexpr auto flag_address = k0_bench::stream_k::flag_address;
    constexpr std::uint64_t workspace_address = 0x900000;
    enum class mode { valid, mixed, all_partial, static_mode, invalid_xcc, null_flags, short_grid };
    struct test_case {
        k0_bench::workload problem;
        unsigned grid;
        mode packet = mode::valid;
    };
    constexpr test_case valid_cases[]{
        {{"eight-full-tiles", 640, 64, 64}, 8},
        {{"contiguous-tile-remap", 641, 33, 65, 1, 0, 0, 0, 0, -0.5f}, 10},
        {{"more-tiles-than-workgroups", 641, 63, 97, 2, 0, 0, 0, 0, 2}, 9},
    };
    constexpr test_case invalid_cases[]{
        {{"mixed-partial-and-whole", 641, 33, 65}, 8, mode::mixed},
        {{"all-partial", 641, 33, 65}, 8, mode::all_partial},
        {{"static-alias-words", 641, 33, 65}, 8, mode::static_mode},
        {{"unsupported-xcd-count", 641, 33, 65}, 8, mode::invalid_xcc},
        {{"null-flags-pointer", 641, 33, 65}, 8, mode::null_flags},
        {{"fewer-workgroups-than-queues", 641, 33, 65}, 7, mode::short_grid},
    };
    const auto cases = rejected ? std::span<const test_case>(invalid_cases)
                                : std::span<const test_case>(valid_cases);
    for (const auto& [workload, grid, test_mode] : cases) {
        auto data = k0_bench::problem(workload);
        auto& args = data.args;
        args.groups = (args.m + geometry.rows - 1) / geometry.rows *
            ((args.n + geometry.columns - 1) / geometry.columns) * args.batches;
        args.a = a_base;
        args.b = b_base;
        args.c = c_base;
        args.d = d_base;
        auto packet = k0_bench::stream_k::pack(args, {});
        // Hybrid slot aliases, with host Dynamic::computeSplit's whole-tile defaults.
        const auto iterations = std::max(1u, (args.k + 31) / 32);
        const auto splits = std::min(2u, iterations);
        stream_k::dynamic_words schedule{iterations, args.groups, stream_k::hybrid_dynamic, splits, iterations / splits, grid};
        if (test_mode == mode::mixed) {
            schedule.stream_tiles_and_mode |= 1;
            ++schedule.total_items;
        }
        if (test_mode == mode::all_partial) {
            schedule.stream_tiles_and_mode |= args.groups;
            schedule.total_items *= splits;
        }
        if (test_mode == mode::static_mode)
            schedule.stream_tiles_and_mode = 0;
        const auto xcc = test_mode == mode::invalid_xcc ? 4u << 10 : stream_k::gfx950_xcc_mapping;
        const auto flags_pointer = test_mode == mode::null_flags ? std::uint64_t{0} : flag_address;
        std::memcpy(packet.data() + offsetof(k0_bench::launch_args, wgm), &xcc, sizeof(xcc));
        std::memcpy(packet.data() + offsetof(k0_bench::launch_args, groups), &grid, sizeof(grid));
        std::memcpy(packet.data() + 64, &flags_pointer, sizeof(flags_pointer));
        std::memcpy(packet.data() + 72, &schedule, sizeof(schedule));
        std::memcpy(packet.data() + 104, &workspace_address, sizeof(workspace_address));
        const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
        constexpr float unused = 3.0f;
        constexpr auto words_per_queue = stream_k::gfx950_queue_stride / sizeof(std::uint32_t);
        std::array<std::uint32_t, (stream_k::gfx950_queue_count + 1) * words_per_queue> counters;
        counters.fill(std::bit_cast<std::uint32_t>(unused));
        for (unsigned queue = 0; queue < stream_k::gfx950_queue_count; ++queue)
            counters[queue * words_per_queue] = 0;
        const std::array workspace{unused, unused};
        const auto prepare = [&](const auto& upload) {
            upload(std::as_bytes(std::span(data.a)), args.a);
            upload(std::as_bytes(std::span(data.b)), args.b);
            upload(std::as_bytes(std::span(data.c)), args.c);
            upload(std::as_bytes(std::span(counters)), flag_address);
            upload(std::as_bytes(std::span(workspace)), workspace_address);
        };
        const auto verify = [&](const auto& read) {
            const auto& expected = rejected ? pristine : data.expected;
            for (std::size_t index = 0; index < expected.size(); ++index)
                if (const auto actual = read(args.d + index * sizeof(float)); actual != expected[index])
                    throw std::runtime_error(std::string(workload.name) + " changed D slot " +
                        std::to_string(index) + ": expected " + std::to_string(expected[index]) +
                        ", observed " + std::to_string(actual));
            for (std::size_t i = 0; i < counters.size(); ++i)
                if (std::bit_cast<std::uint32_t>(read(flag_address + i * sizeof(std::uint32_t))) != counters[i])
                    throw std::runtime_error(std::string(workload.name) + " changed counter or flag word " + std::to_string(i));
            for (std::size_t i = 0; i < workspace.size(); ++i)
                if (read(workspace_address + i * sizeof(float)) != workspace[i])
                    throw std::runtime_error(std::string(workload.name) + " unexpectedly wrote partial workspace");
        };
        simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
            prepare(upload);
            const unsigned repeats = rejected ? 1 : 2;
            for (unsigned i = 0; i < repeats; ++i) {
                upload(std::as_bytes(std::span(pristine)), args.d);
                dispatch({image, symbol, grid, geometry.threads, packet});
                verify(read);
            }
        }, ROCJITSU_CODE_TARGET_GFX950);
        std::cout << workload.name << ": " << workload.m * workload.n * workload.batches
                  << " output cells, padding, queue counters and workspace match"
                  << (rejected ? "\n" : " across two launches with the same queues\n");
    }
}

void check_gfx950_stream_k_pair(const char* profile, const char* image, const char* symbol,
                                       bool rejected, bool dynamic)
{
    constexpr auto geometry = k0_bench::stream_k::geometry;
    constexpr unsigned chunk = 64;
    constexpr unsigned elements = geometry.rows * geometry.columns;
    constexpr std::uint64_t workspace_address = 0x900000;
    constexpr auto flag_address = k0_bench::stream_k::flag_address;
    enum class fixture { integer, indexed, cancellation, dynamic, uneven, no_flags, no_workspace };
    constexpr std::array valid_cases{fixture::indexed, fixture::integer, fixture::cancellation};
    constexpr std::array invalid_cases{fixture::dynamic, fixture::uneven, fixture::no_flags, fixture::no_workspace};
    const auto cases = rejected ? std::span<const fixture>(invalid_cases) : std::span<const fixture>(valid_cases);
    for (const auto testcase : cases) {
        const bool indexed = testcase == fixture::indexed;
        const bool witness = testcase == fixture::cancellation;
        auto data = k0_bench::problem({"static-tree-pair", geometry.rows, geometry.columns, 2 * chunk,
            1, 0, 0, 0, 0, 2, 0.5f});
        auto& args = data.args;
        args.groups = 1;
        args.a = a_base;
        args.b = b_base;
        args.c = c_base;
        args.d = d_base;
        if (witness || indexed) {
            std::fill(data.a.begin(), data.a.end(), 0);
            std::fill(data.b.begin(), data.b.end(), 0);
            const auto half = [](float value) { return std::bit_cast<std::uint16_t>(static_cast<_Float16>(value)); };
            for (unsigned row = 0; row < args.m; ++row) {
                data.a[row * args.stride_a] = half(witness ? 65504 : 2);
                data.a[row * args.stride_a + chunk] = half(witness ? -65504 : static_cast<float>(row + 1));
                data.a[row * args.stride_a + chunk + 32] = half(1);
            }
            for (unsigned column = 0; column < args.n; ++column) {
                data.b[column] = half(witness ? 65504 : 1);
                data.b[chunk * args.stride_b + column] = half(witness ? 65504 : 1);
                data.b[(chunk + 32) * args.stride_b + column] = half(witness ? 1 : static_cast<float>(column * args.m));
            }
        }
        const auto from_half = [](std::uint16_t bits) { return static_cast<float>(std::bit_cast<_Float16>(bits)); };
        const auto dot = [&](unsigned row, unsigned column, unsigned begin, unsigned end, float sum = 0.0f) {
            for (unsigned k = begin; k < end; ++k)
                sum = std::fma(from_half(data.a[row * args.stride_a + k]),
                               from_half(data.b[k * args.stride_b + column]), sum);
            return sum;
        };
        std::array<std::vector<float>, 2> partials{std::vector<float>(elements), std::vector<float>(elements)};
        bool sensitive = false;
        for (unsigned column = 0; column < args.n; ++column)
            for (unsigned row = 0; row < args.m; ++row) {
                const auto start = dot(row, column, 0, chunk);
                const auto end = dot(row, column, chunk, 2 * chunk);
                partials[0][column * args.m + row] = start;
                partials[1][column * args.m + row] = end;
                const auto output = column * args.stride_d + row;
                const auto c = data.c[column * args.stride_c + row];
                data.expected[output] = args.alpha * (start + end) + args.beta * c;
                sensitive |= data.expected[output] != args.alpha * dot(row, column, 0, 2 * chunk) + args.beta * c;
            }
        if (witness && !sensitive)
            throw std::runtime_error("the cancellation fixture failed to distinguish grouped partial accumulation");
        auto packet = k0_bench::stream_k::pack(args, {});
        constexpr std::uint32_t grid = 2;
        namespace stream_k = tensilelite::stream_k;
        const auto flags_pointer = testcase == fixture::no_flags ? std::uint64_t{0} : flag_address;
        const auto workspace_pointer = testcase == fixture::no_workspace ? std::uint64_t{0} : workspace_address;
        std::memcpy(packet.data() + offsetof(k0_bench::launch_args, groups), &grid, sizeof(grid));
        std::memcpy(packet.data() + 64, &flags_pointer, sizeof(flags_pointer));
        std::memcpy(packet.data() + 104, &workspace_pointer, sizeof(workspace_pointer));
        if (dynamic) {
            stream_k::dynamic_words schedule{4, 2, stream_k::hybrid_dynamic | 1u, 2, 2, grid};
            if (testcase == fixture::dynamic)
                schedule.stream_tiles_and_mode &= ~stream_k::hybrid_dynamic;
            if (testcase == fixture::uneven)
                schedule.iterations_per_item = 1;
            constexpr auto mapping = stream_k::gfx950_xcc_mapping;
            std::memcpy(packet.data() + offsetof(k0_bench::launch_args, wgm), &mapping, sizeof(mapping));
            std::memcpy(packet.data() + 72, &schedule, sizeof(schedule));
        } else {
            stream_k::words schedule{4, 0x40000000u, 0, 2, grid, 1};
            if (testcase == fixture::dynamic)
                schedule.divisor_shift_and_modes |= stream_k::hybrid_dynamic;
            if (testcase == fixture::uneven)
                schedule.iterations_per_workgroup = 1;
            std::memcpy(packet.data() + 72, &schedule, sizeof(schedule));
        }
        const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
        const std::vector<float> empty_workspace(2 * elements, k0_bench::unwritten);
        constexpr auto queue_count = tensilelite::stream_k::gfx950_queue_count;
        constexpr auto words_per_line = tensilelite::stream_k::gfx950_queue_stride / sizeof(std::uint32_t);
        constexpr auto arrival_word = queue_count * words_per_line;
        std::vector<std::uint32_t> flags(2);
        if (dynamic) {
            flags.assign(arrival_word + words_per_line, 0x40400000);
            for (unsigned q = 0; q <= queue_count; ++q)
                flags[q * words_per_line] = 0;
        }
        replay(profile, image, symbol, packet, grid, geometry.threads, [&](const auto& upload) {
            upload(std::as_bytes(std::span(data.a)), args.a);
            upload(std::as_bytes(std::span(data.b)), args.b);
            upload(std::as_bytes(std::span(data.c)), args.c);
            upload(std::as_bytes(std::span(pristine)), args.d);
            upload(std::as_bytes(std::span(empty_workspace)), workspace_address);
            upload(std::as_bytes(std::span(flags)), flag_address);
        }, [&](const auto& read) {
            const auto& expected_output = rejected ? pristine : data.expected;
            for (unsigned index = 0; index < expected_output.size(); ++index)
                if (const auto actual = read(args.d + index * 4); actual != expected_output[index])
                    throw std::runtime_error("Stream-K pair D slot " + std::to_string(index) + ": expected "
                        + std::to_string(expected_output[index]) + ", observed " + std::to_string(actual));
            for (unsigned index = 0; index < elements; ++index) {
                const auto serial = index % geometry.threads;
                const auto ordinal = index / geometry.threads;
                const auto wave = serial / 64;
                const auto lane = serial % 64;
                const auto row = (wave % 2 + 2 * (ordinal % 5)) * 16 + lane % 16;
                const auto column = (wave / 2) * 16 + (lane / 16) * 4 + ordinal / 5;
                const auto cell = column * args.m + row;
                for (unsigned part = 0; part < 2; ++part) {
                    const auto expected = rejected || (!dynamic && part == 0)
                        ? k0_bench::unwritten : partials[part][cell];
                    const auto actual = read(workspace_address + (part * elements + index) * 4);
                    if (actual != expected)
                        throw std::runtime_error("partial " + std::to_string(part) + ", workspace slot " +
                            std::to_string(index) + ": expected " + std::to_string(expected) +
                            ", observed " + std::to_string(actual));
                }
            }
            for (std::size_t i = 0; i < flags.size(); ++i)
                if (std::bit_cast<std::uint32_t>(read(flag_address + i * 4)) != flags[i])
                    throw std::runtime_error("Stream-K counter or ready flag changed word " + std::to_string(i));
        }, ROCJITSU_CODE_TARGET_GFX950);
        if (!rejected)
            std::cout << (witness ? "cancellation witness" : indexed ? "workspace order witness" : "integer fixture")
                      << ": 5,120 D cells, partial workspace and reset counters match\n";
    }
    if (rejected)
        std::cout << "All four unsupported Stream-K pair packets preserved D, counters and workspace\n";
}

using tensilelite::kernel::contiguous_axis;
using tensilelite::kernel::operand_layout;

void check_gfx950_stream_k_parts(const char* profile, const char* image, const char* symbol,
                                bool rejected, bool mixed, unsigned partials, unsigned depth_u,
                                bool profile_aligned = false,
                                k0_bench::launch_geometry geometry = k0_bench::stream_k::geometry,
                                bool workspace_markers = false,
                                matrix_storage input = matrix_storage::f16,
                                matrix_storage output = matrix_storage::f32,
                                operand_layout operands = {},
                                bool misaligned_workspace = false, bool null_c = false,
                                float null_beta = 0.0f, bool mixed_contract_rejections = false)
{
    namespace stream_k = tensilelite::stream_k;
    const auto output_bytes = output == matrix_storage::f32 ? sizeof(float) : sizeof(std::uint16_t);
    constexpr std::array<float, 8> d_guard{-51, 14, 123, -2, -24, -32, 4, 19};
    const auto guard_bytes = output == matrix_storage::f32 ? 0 : d_guard.size() * output_bytes;
    const unsigned elements = geometry.rows * geometry.columns;
    const unsigned workspace_width = geometry.rows == 128 ? 4 : geometry.rows == 64 ? 2 : 1;
    const k0_bench::stream_k::workspace_layout workspace_layout{geometry, workspace_width};
    constexpr std::uint64_t workspace_allocation = 0x900000;
    const unsigned front_guard = partials == 4 ? 32 + misaligned_workspace : 0;
    const auto workspace_address = workspace_allocation + front_guard * sizeof(float);
    constexpr auto flags_address = k0_bench::stream_k::flag_address;
    enum class change { none, mixed_tiles, wrong_items, k_blocks, grid, workspace, three_parts, missing_mode };
    struct fixture {
        k0_bench::workload problem;
        unsigned grid;
        bool cancellation = false;
        change mutation = change::none;
        unsigned split_tiles = 0;
        std::optional<stream_k::dynamic_words> host_schedule = std::nullopt;
    };
    constexpr fixture valid_cases[]{
        {{"two-full-split-tiles", 320, 32, 128, 1, 0, 0, 0, 0, 2, 0.5f}, 4},
        {{"batched-split-tiles-and-queue-reuse", 321, 35, 128, 2, 0, 0, 0, 0, 2, 0.5f}, 9},
        {{"batched-edges-k-tail-cancellation", 321, 35, 127, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true},
        {{"short-second-part", 320, 32, 33, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"uneven-k-blocks-and-one-value-tail", 320, 32, 65, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"uneven-full-k-blocks", 320, 32, 96, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"uneven-batched-edge-tail", 321, 35, 95, 2, 0, 0, 0, 0, 2, 0.5f}, 9},
        {{"long-even-block-count", 320, 32, 191, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"long-uneven-batched-cancellation", 321, 35, 257, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true},
    };
    constexpr fixture invalid_cases[]{
        {{"mixed-tiles", 320, 32, 128}, 3, false, change::mixed_tiles},
        {{"incorrect-item-count", 320, 32, 128}, 3, false, change::wrong_items},
        {{"incorrect-block-count", 320, 32, 128}, 4, false, change::k_blocks},
        {{"missing-queue-workgroup", 320, 32, 128}, 3, false, change::grid},
        {{"missing-workspace", 320, 32, 128}, 4, false, change::workspace},
    };
    constexpr fixture mixed_cases[]{
        {{"one-whole-one-split-cancellation", 320, 32, 128, 1, 0, 0, 0, 0, 2, 0.5f}, 3, true, change::none, 1},
        {{"batched-mixed-queue-cancellation", 321, 35, 127, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true, change::none, 3},
        {{"mixed-uneven-parts-and-one-value-tail", 321, 35, 65, 2, 0, 0, 0, 0, -0.5f}, 9, false, change::none, 3},
    };
    constexpr fixture mixed_rejections[]{
        {{"mixed-all-split", 320, 32, 128}, 4, false, change::none, 2},
        {{"mixed-no-split", 320, 32, 128}, 2},
        {{"mixed-incorrect-item-count", 320, 32, 128}, 2, false, change::wrong_items, 1},
        {{"mixed-missing-workspace", 320, 32, 128}, 3, false, change::workspace, 1},
    };
    constexpr fixture three_part_cases[]{
        {{"three-parts-full-tile-order-witness", 320, 32, 224, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
        {{"three-parts-batched-one-value-tail", 321, 35, 129, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true},
        {{"three-parts-minimum-iterations", 320, 32, 65, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
    };
    constexpr fixture depth64_cases[]{
        {{"depth64-full-tile-order-witness", 320, 32, 448, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
        {{"depth64-batched-one-value-tail", 321, 35, 257, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true},
        {{"depth64-minimum-iterations", 320, 32, 129, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
        {{"depth64-edge-and-nonuniform-grid", 481, 67, 193, 1, 0, 0, 0, 0, 2, 0.5f}, 11, true},
    };
    constexpr fixture depth64_rejections[]{
        {{"depth64-mixed-tiles", 320, 32, 256}, 4, false, change::mixed_tiles},
        {{"depth64-incorrect-item-count", 320, 32, 256}, 5, false, change::wrong_items},
        {{"depth64-incorrect-block-count", 320, 32, 256}, 6, false, change::k_blocks},
        {{"depth64-missing-queue-workgroup", 320, 32, 256}, 5, false, change::grid},
        {{"depth64-missing-workspace", 320, 32, 256}, 6, false, change::workspace},
        {{"depth64-fewer-blocks-than-parts", 320, 32, 128}, 6},
    };
    constexpr fixture depth128_two_part_cases[]{
        {{"depth128-two-parts-one-value-tail", 320, 32, 129, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"depth128-two-parts-uneven-one-value-tail", 320, 32, 257, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"depth128-two-parts-31-value-tail", 320, 32, 159, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"depth128-two-parts-33-value-tail", 320, 32, 161, 1, 0, 0, 0, 0, -0.5f}, 4},
        {{"depth128-two-parts-cancellation", 321, 35, 385, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true},
    };
    constexpr fixture depth128_three_part_cases[]{
        {{"depth128-three-parts-order-witness", 320, 32, 896, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
        {{"depth128-three-parts-batched-one-value-tail", 321, 35, 513, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true},
        {{"depth128-three-parts-minimum-blocks", 320, 32, 257, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
        {{"depth128-three-parts-64-value-tail", 320, 32, 320, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
        {{"depth128-three-parts-127-value-tail", 320, 32, 383, 1, 0, 0, 0, 0, 2, 0.5f}, 6, true},
        {{"depth128-three-parts-uneven-edge", 481, 67, 385, 1, 0, 0, 0, 0, 2, 0.5f}, 11, true},
    };
    constexpr fixture depth128_four_part_cases[]{
        {{"depth128-four-parts-minimum-blocks", 320, 32, 385, 1, 0, 0, 0, 0, 2, 0.5f}, 8, true,
         change::none, 0, stream_k::dynamic_words{4, 8, 0x40000002, 4, 1, 8}},
        {{"depth128-four-parts-batched-one-value-tail", 321, 35, 513, 2, 0, 0, 0, 0, 2, 0.5f}, 11, true,
         change::none, 0, stream_k::dynamic_words{5, 48, 0x4000000c, 4, 1, 11}},
        {{"depth128-four-parts-order-witness", 320, 32, 1280, 1, 0, 0, 0, 0, 2, 0.5f}, 8, true,
         change::none, 0, stream_k::dynamic_words{10, 8, 0x40000002, 4, 2, 8}},
        {{"depth128-four-parts-uneven-edge", 481, 67, 897, 1, 0, 0, 0, 0, 2, 0.5f}, 11, true,
         change::none, 0, stream_k::dynamic_words{8, 48, 0x4000000c, 4, 2, 11}},
    };
    const auto depth128_grid = 2 * partials;
    const fixture depth128_rejections[]{
        {{"depth128-mixed-tiles", 320, 32, 513}, partials == 4 ? 5u : depth128_grid,
         false, change::mixed_tiles},
        {{"depth128-incorrect-item-count", 320, 32, 513}, depth128_grid, false, change::wrong_items},
        {{"depth128-staging-count-in-launch-packet", 320, 32, 513}, depth128_grid, false, change::k_blocks},
        {{"depth128-missing-queue-workgroup", 320, 32, 513}, depth128_grid - 1, false, change::grid},
        {{"depth128-missing-workspace", 320, 32, 513}, depth128_grid, false, change::workspace},
        {{"depth128-fewer-blocks-than-parts", 320, 32,
          partials == 4 ? 384u : partials == 3 ? 129u : 128u}, depth128_grid},
        {{"depth128-three-packet-in-four-part-kernel", 320, 32, 513}, 6, false, change::three_parts},
    };
    auto depth128_faults = std::span<const fixture>(depth128_rejections);
    if (partials != 4)
        depth128_faults = depth128_faults.first(depth128_faults.size() - 1);
    constexpr fixture aligned_profile[]{
        {{"row162-aligned-profile", 320, 32, 1280, 1, 0, 0, 0, 0, 2, 0.5f}, 8},
    };
    constexpr fixture marker_profile[]{
        {{"vector-workspace-markers", 193, 35, 512, 2, 0, 4, 0, 0, 2, 0.5f}, 11},
    };
    // One batch keeps the largest encoded BF16 coordinate below 256.
    constexpr fixture bf16_marker_profile[]{
        {{"bf16-vector-workspace-markers", 193, 35, 512, 1, 0, 4, 0, 0, 2, 0.5f}, 11},
    };
    constexpr fixture wide_marker_profile[]{
        {{"32x64-workspace-markers", 32, 128, 512, 1, 0, 4, 0, 0, 2, 0.5f}, 8},
    };
    const auto marker_cases = geometry.columns == 64 ? std::span<const fixture>(wide_marker_profile)
        : input == matrix_storage::bf16 ? std::span<const fixture>(bf16_marker_profile)
                                       : std::span<const fixture>(marker_profile);
    constexpr fixture four_part_mixed_cases[]{
        {{"mixed-four-part-batched-edges", 65, 35, 513, 2, 0, 0, 0, 0, 2, 0.5f}, 9, true,
         change::none, 5, stream_k::dynamic_words{5, 27, 0x40000005, 4, 1, 9}},
    };
    constexpr fixture four_part_mixed_markers[]{
        {{"mixed-four-part-workspace-markers", 193, 35, 512, 1, 0, 4, 0, 0, 2, 0.5f}, 11, false,
         change::none, 5, stream_k::dynamic_words{4, 29, 0x40000005, 4, 1, 11}},
    };
    constexpr fixture four_part_mixed_rejections[]{
        {{"mixed-four-part-wrong-item-count", 65, 35, 513, 2}, 9, false, change::wrong_items, 5},
        {{"mixed-four-part-wrong-block-count", 65, 35, 513, 2}, 9, false, change::k_blocks, 5},
        {{"mixed-four-part-missing-workspace", 65, 35, 513, 2}, 9, false, change::workspace, 5},
        {{"mixed-four-part-wrong-part-count", 65, 35, 513, 2}, 9, false, change::three_parts, 5},
        {{"mixed-four-part-missing-mode", 65, 35, 513, 2}, 9, false, change::missing_mode, 5},
        {{"mixed-four-part-all-whole", 65, 35, 513, 2}, 9, false, change::none, 0},
        {{"mixed-four-part-all-split", 65, 35, 513, 2}, 9, false, change::none, 12},
    };
    auto mixed_four_cases = std::span<const fixture>(four_part_mixed_cases);
    if (workspace_markers)
        mixed_four_cases = four_part_mixed_markers;
    else if (mixed_contract_rejections)
        mixed_four_cases = four_part_mixed_rejections;
    const auto cases = mixed && partials == 4 ? mixed_four_cases
        : workspace_markers ? marker_cases
        : profile_aligned ? std::span<const fixture>(aligned_profile)
        : mixed
        ? (rejected ? std::span<const fixture>(mixed_rejections) : std::span<const fixture>(mixed_cases))
        : depth_u == 64
        ? (rejected ? std::span<const fixture>(depth64_rejections) : std::span<const fixture>(depth64_cases))
        : depth_u == 128
        ? (rejected ? depth128_faults
            : partials == 4 ? std::span<const fixture>(depth128_four_part_cases)
            : partials == 3 ? std::span<const fixture>(depth128_three_part_cases)
                            : std::span<const fixture>(depth128_two_part_cases))
        : (rejected ? std::span<const fixture>(invalid_cases)
            : partials == 3 ? std::span<const fixture>(three_part_cases) : std::span<const fixture>(valid_cases));
    const auto equal = [partials](float actual, float expected) {
        return partials == 4 ? std::bit_cast<std::uint32_t>(actual) == std::bit_cast<std::uint32_t>(expected)
                             : actual == expected;
    };
    for (const auto& [workload, grid, cancellation, mutation, requested_split_tiles, host_schedule] : cases) {
        auto data = k0_bench::stream_k::make_operand_problem(workload, operands);
        auto& args = data.args;
        if (null_c)
            args.beta = null_beta;
        else if (output != matrix_storage::f32)
            args.beta = 0.5f;
        const auto iterations = (args.k + depth_u - 1) / depth_u;
        const auto block_range = [&](unsigned part) {
            const auto base_blocks = iterations / partials;
            const auto extra_blocks = iterations % partials;
            const auto begin = part * base_blocks + std::min(part, extra_blocks);
            const auto end = begin + base_blocks + (part < extra_blocks);
            return std::array{begin * depth_u, std::min(args.k, end * depth_u)};
        };
        const auto second_start = block_range(1)[0];
        const auto last_product = partials >= 3 ? block_range(2)[0]
            : second_start + (depth_u == 128 ? 32 : depth_u);
        const auto rows = (args.m + geometry.rows - 1) / geometry.rows;
        const auto columns = (args.n + geometry.columns - 1) / geometry.columns;
        const auto tiles = rows * columns * args.batches;
        const auto split_tiles = mixed ? requested_split_tiles : tiles;
        const auto whole_tiles = tiles - split_tiles;
        args.groups = tiles;
        args.a = a_base;
        args.b = b_base;
        args.c = null_c ? 0 : c_base;
        args.d = d_base + guard_bytes;
        const auto a_index = [&](unsigned batch, unsigned row, unsigned k) {
            return k0_bench::stream_k::a_index(args, operands, batch, row, k);
        };
        const auto b_index = [&](unsigned batch, unsigned col, unsigned k) {
            return k0_bench::stream_k::b_index(args, operands, batch, col, k);
        };
        const auto half = [](float x) { return std::bit_cast<std::uint16_t>(static_cast<_Float16>(x)); };
        if (workspace_markers) {
            const float scale = output == matrix_storage::f16 ? 0x1p-4f : 1.0f;
            // Two nonzero products encode row, column, batch and part in each exact FP32 sum.
            std::ranges::fill(data.a, 0);
            std::ranges::fill(data.b, 0);
            for (unsigned part = 0; part < partials; ++part) {
                const auto [begin, end] = block_range(part);
                if (end - begin < 2)
                    throw std::runtime_error("workspace markers require two K elements per part");
                for (unsigned batch = 0; batch < args.batches; ++batch) {
                    for (unsigned row = 0; row < args.m; ++row) {
                        data.a[a_index(batch, row, begin)] = half(static_cast<float>(row + 1));
                        data.a[a_index(batch, row, begin + 1)] = half(512);
                    }
                    for (unsigned col = 0; col < args.n; ++col) {
                        data.b[b_index(batch, col, begin)] = half(scale);
                        data.b[b_index(batch, col, begin + 1)] =
                            half(scale * (1 + col + 64 * (batch + args.batches * part)));
                    }
                }
            }
        }
        if (cancellation) {
            std::fill(data.a.begin(), data.a.end(), 0);
            std::fill(data.b.begin(), data.b.end(), 0);
            for (unsigned batch = 0; batch < args.batches; ++batch) {
                for (unsigned row = 0; row < args.m; ++row) {
                    if (partials == 4) {
                        constexpr auto high = 16384.f, unit = 1.f / high;
                        data.a[a_index(batch, row, 0)] = half(high);
                        data.a[a_index(batch, row, second_start)] = half(row % 2 == 0 ? -high : unit);
                        data.a[a_index(batch, row, last_product)] = half(row % 2 == 0 ? unit : -high);
                        data.a[a_index(batch, row, block_range(3)[0])] = half(3 * unit);
                    } else {
                        data.a[a_index(batch, row, 0)] = half(65504);
                        data.a[a_index(batch, row, second_start)] = half(-65504);
                        data.a[a_index(batch, row, last_product)] = half(1);
                    }
                }
                for (unsigned col = 0; col < args.n; ++col) {
                    if (partials == 4) {
                        for (unsigned part = 0; part < 4; ++part)
                            data.b[b_index(batch, col, block_range(part)[0])] = half(16384);
                    } else {
                        data.b[b_index(batch, col, 0)] = half(65504);
                        data.b[b_index(batch, col, second_start)] = half(65504);
                        data.b[b_index(batch, col, last_product)] = half(1);
                    }
                }
            }
        }
        if (input == matrix_storage::bf16)
            encode_bf16_inputs(data);
        const auto dot = [&](unsigned batch, unsigned row, unsigned col, unsigned begin, unsigned end) {
            float sum = 0;
            for (unsigned k = begin; k < end; ++k)
                sum = std::fma(decode_narrow(data.a[a_index(batch, row, k)], input),
                               decode_narrow(data.b[b_index(batch, col, k)], input), sum);
            return sum;
        };
        bool sensitive = false, sensitive_to_balanced = false;
        bool output_rounded = false;
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned col = 0; col < args.n; ++col)
                for (unsigned row = 0; row < args.m; ++row) {
                    auto& c = data.c[batch * args.batch_c + col * args.stride_c + row];
                    if (output == matrix_storage::f16)
                        c = row % 2 == 0 ? 0x1.004p0f : -0x1.004p0f;
                    else if (output == matrix_storage::bf16)
                        c = row % 2 == 0 ? 0x1.02p0f : -0x1.02p0f;
                    const auto tile = batch * rows * columns + col / geometry.columns * rows + row / geometry.rows;
                    const auto complete = dot(batch, row, col, 0, args.k);
                    auto sum = complete;
                    auto alternative = complete;
                    if (tile >= whole_tiles) {
                        std::array<float, 4> values{};
                        for (unsigned part = 0; part < partials; ++part) {
                            const auto [begin, end] = block_range(part);
                            values[part] = dot(batch, row, col, begin, end);
                        }
                        sum = values[0];
                        for (unsigned part = 1; part < partials; ++part)
                            sum += values[part];
                        if (partials >= 3) {
                            alternative = values[partials - 1];
                            for (unsigned part = partials - 1; part != 0; --part)
                                alternative = values[part - 1] + alternative;
                        }
                        if (partials == 4) {
                            const auto balanced = (values[0] + values[1]) + (values[2] + values[3]);
                            sensitive_to_balanced |=
                                args.alpha * sum + args.beta * c != args.alpha * balanced + args.beta * c;
                        }
                    }
                    const auto result = args.alpha * sum + args.beta * c;
                    data.expected[batch * args.batch_d + col * args.stride_d + row] = result;
                    output_rounded |= result != rounded_output(result, output);
                    sensitive |= result != args.alpha * alternative + args.beta * c;
                }
        if (cancellation && (!sensitive || (partials == 4 && !sensitive_to_balanced)))
            throw std::runtime_error("the multi-tile fixture failed to distinguish the expected FP32 accumulation order");
        if (!rejected && !null_c && output != matrix_storage::f32 && !output_rounded)
            throw std::runtime_error("the multi-tile fixture did not exercise narrow D rounding");
        stream_k::dynamic_words schedule{iterations, whole_tiles + split_tiles * partials,
            stream_k::hybrid_dynamic | split_tiles,
            partials, iterations / partials, grid};
        if (mutation == change::mixed_tiles) {
            --schedule.stream_tiles_and_mode;
            schedule.total_items -= partials - 1;
        }
        if (mutation == change::wrong_items)
            schedule.total_items = partials == 4 ? schedule.total_items + 1
                                                 : schedule.total_items - 1;
        if (mutation == change::k_blocks)
            schedule.iterations_per_tile = depth_u == 128 ? (args.k + 31) / 32 : iterations + 1;
        if (mutation == change::three_parts) {
            schedule.splits = 3;
            schedule.total_items = whole_tiles + 3 * split_tiles;
            schedule.iterations_per_item = iterations / 3;
        }
        if (mutation == change::missing_mode)
            schedule.stream_tiles_and_mode &= ~stream_k::hybrid_dynamic;
        const auto ws = mutation == change::workspace ? std::uint64_t{0} : workspace_address;
        using schedule_bits = std::array<std::uint32_t, 6>;
        if (host_schedule && (geometry == k0_bench::stream_k::geometry || (mixed && partials == 4)) &&
            std::bit_cast<schedule_bits>(schedule) != std::bit_cast<schedule_bits>(*host_schedule))
            throw std::runtime_error("four-part packet differs from the pinned host solver");
        const auto packet = k0_bench::stream_k::pack_dynamic(args, schedule, ws);
        const auto sentinel = rounded_output(k0_bench::unwritten, output);
        const std::vector<float> pristine(data.expected.size(), sentinel);
        const auto d_end = args.d + pristine.size() * output_bytes;
        const auto partial_elements = split_tiles * partials * elements;
        const std::vector<float> workspace(front_guard + partial_elements + 32, k0_bench::unwritten);
        constexpr auto queue_words = stream_k::gfx950_queue_stride / sizeof(std::uint32_t);
        constexpr auto arrival_word = stream_k::gfx950_queue_count * queue_words;
        const auto flag_slots = partials == 4 ? split_tiles * partials : split_tiles;
        std::vector<std::uint32_t> flags(arrival_word + flag_slots + 32, 0x40400000);
        for (unsigned queue = 0; queue < stream_k::gfx950_queue_count; ++queue)
            flags[queue * queue_words] = 0;
        std::fill_n(flags.begin() + arrival_word, split_tiles, 0u);
        replay(profile, image, symbol, packet, grid, geometry.threads, [&](const auto& upload) {
            upload(std::as_bytes(std::span(data.a)), args.a);
            upload(std::as_bytes(std::span(data.b)), args.b);
            if (!null_c)
                upload_output(upload, data.c, args.c, output);
            upload_output(upload, pristine, args.d, output);
            if (guard_bytes) {
                upload_output(upload, d_guard, d_base, output);
                upload_output(upload, d_guard, d_end, output);
            }
            upload(std::as_bytes(std::span(workspace)), workspace_allocation);
            upload(std::as_bytes(std::span(flags)), flags_address);
        }, [&](const auto& read) {
            const auto& expected = rejected ? pristine : data.expected;
            for (std::size_t index = 0; index < expected.size(); ++index)
                if (const auto observed = read_output(read, args.d + index * output_bytes, output);
                    !equal(observed, rounded_output(expected[index], output)))
                    throw std::runtime_error(std::string(workload.name) + " D slot " + std::to_string(index) +
                        ": expected " + std::to_string(expected[index]) + ", observed " + std::to_string(observed));
            if (guard_bytes)
                for (unsigned word = 0; word < d_guard.size(); ++word)
                    if (read_output(read, d_base + word * output_bytes, output) != d_guard[word] ||
                        read_output(read, d_end + word * output_bytes, output) != d_guard[word])
                        throw std::runtime_error("Stream-K changed a D guard");
            for (unsigned tile = whole_tiles; tile < tiles; ++tile) {
                const auto batch = tile / (rows * columns);
                const auto tile_row = tile % rows * geometry.rows;
                const auto tile_col = tile / rows % columns * geometry.columns;
                for (unsigned index = 0; index < elements; ++index) {
                    const auto [local_row, local_col] = workspace_layout.cell(index);
                    const auto row = tile_row + local_row;
                    const auto col = tile_col + local_col;
                    if (!rejected && (row >= args.m || col >= args.n))
                        continue;
                    for (unsigned part = 0; part < partials; ++part) {
                        const auto [begin, end] = block_range(part);
                        const auto expected_partial = rejected ? k0_bench::unwritten : dot(batch, row, col, begin, end);
                        const auto slot = ((tile - whole_tiles) * partials + part) * elements + index;
                        const auto observed = read(workspace_address + slot * sizeof(float));
                        if (!equal(observed, expected_partial))
                            throw std::runtime_error(std::string(workload.name) + " workspace slot " +
                                std::to_string(slot) + ": expected " + std::to_string(expected_partial) +
                                ", observed " + std::to_string(observed));
                    }
                }
            }
            for (unsigned i = 0; i < front_guard; ++i)
                if (read(workspace_allocation + i * sizeof(float)) != workspace[i])
                    throw std::runtime_error("workspace write touched the front guard");
            for (auto i = front_guard + partial_elements; i < workspace.size(); ++i)
                if (read(workspace_allocation + i * sizeof(float)) != workspace[i])
                    throw std::runtime_error("workspace write touched the tail guard");
            for (std::size_t i = 0; i < flags.size(); ++i)
                if (std::bit_cast<std::uint32_t>(read(flags_address + i * sizeof(std::uint32_t))) != flags[i])
                    throw std::runtime_error("unexpected queue or arrival flag at word " + std::to_string(i));
        }, ROCJITSU_CODE_TARGET_GFX950, profile_aligned);
        std::cout << workload.name << ": " << tiles << " tiles, " << grid << " workgroups, "
                  << args.m * args.n * args.batches << " output cells and partial slots checked\n";
    }
}

void check_gfx950_stream_k_device_catalog(const char* profile, const char* image,
                                         const char* symbol, std::string_view row,
                                         std::optional<k0_bench::stream_k::matrix_formats> b_alignment = std::nullopt,
                                         operand_layout alignment_operands = {},
                                         std::optional<std::size_t> alignment_case = std::nullopt)
{
    namespace fixtures = k0_bench::stream_k;
    namespace stream_k = tensilelite::stream_k;
    const auto* catalog = fixtures::find_catalog_profile(row);
    if (!catalog || (row != "158" && row != "161" && row != "162-bss" && row != "165" &&
                     row != "166-bss" && row != "169" && row != "174" &&
                     row != "180-32x64-hss-kn" && !catalog->workspace.native_wave_rows &&
                     !fixtures::find_bbs_mixed_comparison(row)))
        throw std::invalid_argument("expected a supported Stream-K device comparison profile");

    const auto tile = catalog->workspace.tile;
    const auto formats = b_alignment.value_or(catalog->formats);
    const bool test_b_alignment = b_alignment.has_value();
    const auto operands = test_b_alignment ? alignment_operands : catalog->operands;
    const bool repack_b = test_b_alignment && operands != operand_layout{};
    const bool k_contiguous_a = operands.a == contiguous_axis::reduction;
    const bool k_contiguous_b = operands.b == contiguous_axis::reduction;
    const auto output = formats.output == tensilelite::kernel::cd_format::f16 ? matrix_storage::f16
        : formats.output == tensilelite::kernel::cd_format::bf16 ? matrix_storage::bf16 : matrix_storage::f32;
    const auto output_bytes = output == matrix_storage::f32 ? sizeof(float) : sizeof(std::uint16_t);
    constexpr auto guard = fixtures::device_guard_words;
    constexpr std::uint64_t workspace_base = 0x900000;
    constexpr auto flags_address = fixtures::flag_address;
    constexpr auto flags_base = flags_address - guard * sizeof(std::uint32_t);
    constexpr auto queue_words = stream_k::gfx950_queue_stride / sizeof(std::uint32_t);
    constexpr auto arrival_word = stream_k::gfx950_queue_count * queue_words;
    constexpr std::uint64_t scale_address = 0xa00000, bias_address = 0xb00000;
    constexpr std::uint16_t b_guard = 0x6b3c;
    const auto equal = [](float a, float b) {
        return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
    };

    constexpr fixtures::verification_case b_alignment_cases[]{
        {{"row180-odd-B-pitch", 65, 67, 513, 2, 4, 1, 0, 0, 2, 0.5f},
         11, fixtures::fixture_data::periodic, fixtures::block_depth::k128, fixtures::fixture_epilogue::relu_fp32_bias},
        {{"row180-halfword-B-base", 65, 67, 513, 2, 4, 4, 0, 1, 2, 0.5f},
         11, fixtures::fixture_data::periodic, fixtures::block_depth::k128, fixtures::fixture_epilogue::relu_fp32_bias},
    };
    constexpr fixtures::verification_case b_alignment_mn_cases[]{
        {{"row163-odd-B-pitch", 321, 35, 513, 2, 0, 1, 0, 0, 2, 0.5f},
         11, fixtures::fixture_data::periodic, fixtures::block_depth::k128, fixtures::fixture_epilogue::relu_fp32_bias},
        {{"row163-halfword-B-base", 321, 35, 513, 2, 0, 0, 0, 1, 2, 0.5f},
         11, fixtures::fixture_data::periodic, fixtures::block_depth::k128, fixtures::fixture_epilogue::relu_fp32_bias},
    };
    auto cases = std::span<const fixtures::verification_case>(catalog->cases);
    if (test_b_alignment)
        cases = repack_b ? std::span<const fixtures::verification_case>(b_alignment_mn_cases)
                         : std::span<const fixtures::verification_case>(b_alignment_cases);
    if (alignment_case)
        cases = cases.subspan(*alignment_case, 1);
    for (auto test : cases) {
        if (repack_b && k_contiguous_b) {
            const auto names = k_contiguous_a
                ? std::array{"row194-kk-odd-B-pitch", "row194-kk-halfword-B-base"}
                : std::array{"row180-mk-odd-B-pitch", "row180-mk-halfword-B-base"};
            test.dimensions.name = names[test.dimensions.shift_b != 0];
        }
        const auto workspace_front = fixtures::workspace_front_guard(test);
        const auto workspace_address = workspace_base + workspace_front * sizeof(float);
        auto data = fixtures::make_problem(test, formats, operands);
        auto& args = data.args;
        if (repack_b) {
            const auto old_pitch = args.stride_b;
            const auto old_batch = args.batch_b;
            const auto expected_b_pitch = k_contiguous_b ? 520u : 40u;
            const auto expected_a_pitch = k_contiguous_a ? 520u : 328u;
            const auto expected_a_batch = k_contiguous_a ? 166928u : 168280u;
            if (old_pitch != expected_b_pitch || args.stride_a != expected_a_pitch || args.batch_a != expected_a_batch)
                throw std::runtime_error("Expected the existing 32x64 aligned A and B allocation");
            const auto old_b = std::move(data.b);
            const auto major = k_contiguous_b ? args.n : args.k;
            const auto minor = k_contiguous_b ? args.k : args.n;
            args.stride_b = old_pitch + test.dimensions.extra_stride_b;
            args.batch_b = k_contiguous_b ? 18256 : 21048;
            data.b.assign(args.batch_b * args.batches, b_guard);
            for (unsigned batch = 0; batch < args.batches; ++batch)
                for (unsigned line = 0; line < major; ++line)
                    std::copy_n(old_b.begin() + batch * old_batch + line * old_pitch, minor,
                                data.b.begin() + batch * args.batch_b + line * args.stride_b);
        }
        const auto shift_b = test_b_alignment ? test.dimensions.shift_b : 0;
        args.a = a_base;
        args.b = b_base + shift_b * sizeof(std::uint16_t);
        args.c = c_base;
        args.d = d_base + guard * output_bytes;
        const auto rows = (args.m + tile.rows - 1) / tile.rows;
        const auto columns = (args.n + tile.columns - 1) / tile.columns;
        const auto tiles = rows * columns * args.batches;
        const auto split_tiles = test.split_tail_tiles.value_or(tiles);
        const auto whole_tiles = tiles - split_tiles;
        const auto values = catalog->workspace.tile_values();
        const fixtures::split_reference split(data, catalog->parts, test, formats.inputs, operands);
        std::optional<k0_bench::epilogue_fixture> epilogue;
        if (test.epilogue != fixtures::fixture_epilogue::alpha_beta) {
            epilogue.emplace(fixtures::make_epilogue(data, split, test, scale_address, bias_address));
            k0_bench::store_epilogue(args, epilogue->args);
        }
        const auto packet = fixtures::pack_case(args, test, catalog->parts, tiles, flags_address, workspace_address);
        if (repack_b) {
            constexpr std::array<std::uint32_t, 6> expected{5, 88, 0x40000016, 4, 1, 11};
            const auto schedule = std::span<const std::byte>(packet).subspan(72, sizeof(expected));
            if (!std::ranges::equal(schedule, std::as_bytes(std::span(expected))))
                throw std::runtime_error("Alternate B-alignment fixture changed the original 88-item schedule");
        }
        constexpr unsigned b_guard_words = 16;
        constexpr auto b_allocation = b_base - b_guard_words * sizeof(std::uint16_t);
        std::vector<std::uint16_t> guarded_b;
        if (test_b_alignment) {
            const auto front = b_guard_words + shift_b;
            guarded_b.resize((front + data.b.size() + b_guard_words + 1) / 2 * 2, b_guard);
            std::copy(data.b.begin(), data.b.end(), guarded_b.begin() + front);
            std::cout << test.dimensions.name << " B pitch " << args.stride_b << " batch pitch " << args.batch_b
                      << " base offset " << args.b - b_base << std::endl;
        }
        const std::vector<float> d(data.expected.size() + 2 * guard, k0_bench::unwritten);
        const std::vector<float> workspace(split_tiles * catalog->parts * values + workspace_front + guard,
                                           k0_bench::unwritten);
        std::vector<std::uint32_t> flags(arrival_word + split_tiles * 4 + 2 * guard, 0x40400000);
        for (unsigned queue = 0; queue < stream_k::gfx950_queue_count; ++queue)
            flags[guard + queue * queue_words] = 0;
        std::fill_n(flags.begin() + guard + arrival_word, split_tiles, 0u);
        unsigned checked_partials = 0;
        replay(profile, image, symbol, packet, test.grid, tile.threads, [&](const auto& upload) {
            upload(std::as_bytes(std::span(data.a)), args.a);
            if (test_b_alignment)
                upload(std::as_bytes(std::span(guarded_b)), b_allocation);
            else
                upload(std::as_bytes(std::span(data.b)), args.b);
            upload_output(upload, data.c, args.c, output);
            upload_output(upload, d, d_base, output);
            upload(std::as_bytes(std::span(workspace)), workspace_base);
            upload(std::as_bytes(std::span(flags)), flags_base);
            if (epilogue)
                epilogue->upload_to(upload);
        }, [&](const auto& read) {
            if (test_b_alignment) {
                constexpr auto expected_guard = std::uint32_t{b_guard} | (std::uint32_t{b_guard} << 16);
                const auto tail = b_allocation + (guarded_b.size() - b_guard_words) * sizeof(std::uint16_t);
                for (unsigned i = 0; i < b_guard_words; i += 2) {
                    const auto offset = i * sizeof(std::uint16_t);
                    if (std::bit_cast<std::uint32_t>(read(b_allocation + offset)) != expected_guard ||
                        std::bit_cast<std::uint32_t>(read(tail + offset)) != expected_guard)
                        throw std::runtime_error("Stream-K changed a B allocation guard");
                }
            }
            for (std::size_t i = 0; i < d.size(); ++i) {
                const auto expected = i < guard || i >= d.size() - guard ? k0_bench::unwritten
                    : fixtures::expected_output(data, split, epilogue ? &*epilogue : nullptr,
                                                i - guard, tile, whole_tiles);
                if (!equal(read_output(read, d_base + i * output_bytes, output), rounded_output(expected, output)))
                    throw std::runtime_error(std::string(test.dimensions.name) + " D mismatch at slot " + std::to_string(i));
            }
            for (unsigned i = 0; i < workspace_front; ++i)
                if (!equal(read(workspace_base + i * sizeof(float)), k0_bench::unwritten))
                    throw std::runtime_error("Stream-K changed the workspace front guard");
            for (unsigned i = 0; i < guard; ++i)
                if (!equal(read(workspace_base + (workspace.size() - guard + i) * sizeof(float)), k0_bench::unwritten))
                    throw std::runtime_error("Stream-K changed the workspace tail guard");
            for (std::size_t i = 0; i < flags.size(); ++i)
                if (std::bit_cast<std::uint32_t>(read(flags_base + i * sizeof(std::uint32_t))) != flags[i])
                    throw std::runtime_error("Stream-K changed a queue or arrival flag");
            for (unsigned group = whole_tiles; group < tiles; ++group) {
                const auto batch = group / (rows * columns);
                const auto first_row = group % rows * tile.rows;
                const auto first_col = group / rows % columns * tile.columns;
                for (unsigned lane_slot = 0; lane_slot < values; ++lane_slot) {
                    const auto [tile_row, tile_col] = catalog->workspace.cell(lane_slot);
                    const auto row_index = first_row + tile_row;
                    const auto col_index = first_col + tile_col;
                    if (row_index >= args.m || col_index >= args.n) continue;
                    for (unsigned part = 0; part < catalog->parts; ++part) {
                        const auto slot = ((group - whole_tiles) * catalog->parts + part) * values + lane_slot;
                        ++checked_partials;
                        if (!equal(read(workspace_address + slot * sizeof(float)),
                                   split.partial(batch, part, row_index, col_index)))
                            throw std::runtime_error(std::string(test.dimensions.name)
                                + " workspace mismatch at slot " + std::to_string(slot));
                    }
                }
            }
        }, ROCJITSU_CODE_TARGET_GFX950);
        const auto cells = args.m * args.n * args.batches;
        std::cout << test.dimensions.name << ": " << cells << " D elements, " << checked_partials
                  << " FP32 partials and guards matched the HIP runner fixture\n";
    }
}

void check_gfx950_wide_tile(const char* profile, const char* image, const char* symbol,
                            unsigned threads, unsigned tile_rows = 32, unsigned tile_columns = 64)
{
    constexpr k0_bench::workload geometry_cases[]{
        {"exact-32x64", 32, 64, 96},
        {"multi-tile-aligned", 64, 128, 224, 1},
        {"batched-edge-and-beta", 33, 65, 97, 2, 1, 1, 0, 0, 2},
        {"column-fragment-boundary", 31, 17, 19, 2},
        {"last-column-fragment", 29, 49, 31, 2, 0, 0, 1, 1},
        {"aligned-rows-and-k-tail", 32, 64, 225, 2},
        {"both-fragment-edges", 65, 67, 129, 2, 0, 0, 0, 0, 1},
        {"staggered-pipeline", 64, 128, 224, 2},
        {"null-input-alpha-zero", 33, 65, 35, 2, 0, 0, 0, 0, 2, 0},
    };
    for (const auto& workload : geometry_cases)
        check_gemm(profile, image, symbol, workload,
                   {.high_addresses = true, .stagger = workload.name == "staggered-pipeline" ? 16u : 0u,
                    .gfx950_threads = threads, .gfx950_tile_rows = tile_rows,
                    .gfx950_tile_columns = tile_columns});
    const k0_bench::workload pointer_batches{"distinct-pointer-batches", 33, 65, 97, 2};
    check_gemm(profile, image, symbol, pointer_batches,
               {.pointer_array = true, .align_first_batch_operands = true, .gfx950_threads = threads, .gfx950_tile_rows = tile_rows,
                    .gfx950_tile_columns = tile_columns});
    if (!check_gemm(profile, image, symbol, pointer_batches,
                    {.pointer_array = true, .wrong_second_a = true, .gfx950_threads = threads,
                     .gfx950_tile_rows = tile_rows, .gfx950_tile_columns = tile_columns}))
        throw std::runtime_error("wrong second-batch A base did not fail the gfx950 batch oracle");
    std::cout << "wrong second-batch A base rejected by the gfx950 CPU GEMM comparison\n";
}

void check_operand_grid(const char* profile, const char* image, const char* symbol)
{
    // Cross both accumulator half-wave boundaries and the 32x32 workgroup tile edges.
    constexpr std::array extents{1u, 8u, 15u, 16u, 17u, 31u, 32u, 33u};
    struct storage_case { unsigned extra_a, extra_b, shift_a, shift_b; };
    constexpr storage_case storage[]{{0, 0, 0, 0}, {1, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    std::size_t dispatches = 0;
    for (unsigned k = 1; k <= 64; ++k)
        for (unsigned m : extents)
            for (unsigned n : extents)
                for (const auto [extra_a, extra_b, shift_a, shift_b] : storage) {
                    // All K residues occur both in a short reduction and after a full block.
                    const auto name = std::to_string(m) + "x" + std::to_string(n) + "x" +
                        std::to_string(k) + " stride+" + std::to_string(extra_a) + "/" +
                        std::to_string(extra_b) + " shift=" + std::to_string(shift_a) + "/" +
                        std::to_string(shift_b);
                    const k0_bench::workload spec{name, m, n, k, 1, extra_a, extra_b, shift_a, shift_b};
                    check_gemm(profile, image, symbol, spec, {.print_summary = false});
                    ++dispatches;
                }
    std::cout << dispatches << " gfx1250 operand-grid cases matched CPU GEMM and D padding\n";
}

k0_bench::problem fractional_problem(const k0_bench::workload& workload, std::mt19937& random)
{
    k0_bench::problem data(workload);
    const auto& args = data.args;
    std::vector<int> a(data.a.size()), b(data.b.size());
    const auto coefficient = [&] { return static_cast<int>((random() >> 7) % 63) - 31; };
    const auto fp16 = [](int numerator, float scale) {
        return std::bit_cast<std::uint16_t>(static_cast<_Float16>(numerator * scale));
    };
    for (unsigned batch = 0; batch < args.batches; ++batch) {
        for (unsigned row = 0; row < args.m; ++row)
            for (unsigned k = 0; k < args.k; ++k) {
                const auto slot = batch * args.batch_a + row * args.stride_a + k;
                a[slot] = coefficient();
                data.a[slot] = fp16(a[slot], 1.0f / 32);
            }
        for (unsigned k = 0; k < args.k; ++k)
            for (unsigned col = 0; col < args.n; ++col) {
                const auto slot = batch * args.batch_b + k * args.stride_b + col;
                b[slot] = coefficient();
                data.b[slot] = fp16(b[slot], 1.0f / 64);
            }
        for (unsigned col = 0; col < args.n; ++col)
            for (unsigned row = 0; row < args.m; ++row) {
                const auto d = batch * args.batch_d + col * args.stride_d + row;
                const auto c = batch * args.batch_c + col * args.stride_c + row;
                int dot = 0;
                for (unsigned k = 0; k < args.k; ++k)
                    dot += a[batch * args.batch_a + row * args.stride_a + k] *
                           b[batch * args.batch_b + k * args.stride_b + col];
                // The numerator fits in FP32 exactly for every K in the fixture.
                data.expected[d] = args.alpha * (dot / 2048.0f) + args.beta * data.c[c];
            }
    }
    return data;
}

using k0_bench::pack_operands;

operand_layout parse_operand_layout(std::string_view name)
{
    if (name == "default") return {};
    if (name == "a-free") return {contiguous_axis::free, contiguous_axis::free};
    if (name == "b-k") return {contiguous_axis::reduction, contiguous_axis::reduction};
    if (name == "a-free-b-k") return {contiguous_axis::free, contiguous_axis::reduction};
    throw std::invalid_argument("expected a-free, b-k or a-free-b-k");
}

std::array<unsigned, 2> k1_replay_tile(std::string_view shape, bool gfx942)
{
    if (gfx942 && shape == "64x16") return {64, 16};
    if (gfx942 && shape == "16x64") return {16, 64};
    return k1_bench::gfx1250_tiles[k1_bench::gfx1250_tile_index(shape)];
}

struct gfx1250_replay_launch {
    k0_bench::launch_geometry geometry;
    operand_layout operands{};
    std::uint32_t workgroup_word = 0;
    std::uint32_t stagger_word = 0;
};

constexpr gfx1250_replay_launch gfx1250_grid_row1(operand_layout operands) {
    return {{16, 16, 32}, operands, 8 | (1u << 16) | (96u << 22), 32 | (1u << 8)};
}

void check_gfx1250_catalog_row1(const char* profile, const char* image, const char* symbol,
                               const gfx1250_replay_launch& launch)
{
    constexpr k0_bench::workload workloads[]{
        {"16x16 aligned DepthU64", 16, 16, 64},
        {"batched M/N edges and K tail", 17, 19, 65, 2, 4, 4, 0, 0, 2},
        {"padded full and edge tiles", 33, 31, 130, 2, 4, 4, 0, 0, -0.5f, 0.25f},
        {"long reduction and WGM8 remainder", 17, 129, 257, 1, 4, 4, 0, 0, 1},
        {"zero beta and null C", 19, 17, 32, 2, 4, 4, 0, 0, 0},
        {"zero alpha and null inputs", 17, 19, 65, 1, 4, 4, 0, 0, 2, 0},
    };
    constexpr k0_bench::workload exact{"pinned GridBased exact 1x1x1 and compact pitches", 1, 1, 1};
    auto compact = k0_bench::problem(exact);
    compact.args.wgm = launch.workgroup_word;
    compact.args.stride_a = compact.args.stride_b = compact.args.stride_c = compact.args.stride_d = 1;
    compact.args.batch_a = compact.args.batch_b = compact.args.batch_c = compact.args.batch_d = 1;
    check_gemm(profile, image, symbol, exact, compact,
               {.stagger = launch.stagger_word, .gfx1250_geometry = launch.geometry});
    for (const auto& workload : workloads) {
        auto data = k0_bench::problem(workload);
        pack_operands(data, workload, launch.operands);
        data.args.wgm = launch.workgroup_word;
        check_gemm(profile, image, symbol, workload, data,
                   {.stagger = launch.stagger_word, .gfx1250_geometry = launch.geometry});
    }
}

constexpr gfx1250_replay_launch gfx1250_grid_row0(operand_layout operands) {
    namespace row = k0_bench::gfx1250_ordinary_row0;
    return {row::geometry, operands, row::workgroup_word, row::stagger_word};
}

void check_gfx1250_catalog_row0(const char* profile, const char* image, const char* symbol,
                               const gfx1250_replay_launch& launch, std::string_view selected,
                               bool observe_dma = false)
{
    namespace row = k0_bench::gfx1250_ordinary_row0;
    constexpr k0_bench::workload workloads[]{
        row::exact,
        row::full,
        {"long", 512, 256, 384, 1, 0, 0, 0, 0, 0.25f, 0.5f, 8, 16},
        row::partial_k,
        {"odd-a", 256, 128, 128, 1, 1, 0, 0, 0, 0.25f, 0.5f, 8, 16},
        {"shifted-b", 256, 128, 128, 1, 0, 0, 0, 1, 0.25f, 0.5f, 8, 16},
        row::edge,
        {"zero-alpha", 257, 129, 129, 2, 4, 4, 0, 0, 0.25f, 0.0f, 7, 15},
        {"zero-beta", 257, 129, 129, 2, 4, 4, 0, 0, 0.0f, 0.5f, 7, 15},
    };
    bool found = false;
    for (const auto& work : workloads) {
        if (selected != work.name)
            continue;
        found = true;
        auto data = k0_bench::problem(work);
        pack_operands(data, work, launch.operands);
        row::set_shape(data.args, work);
        check_gemm(profile, image, symbol, work, data,
                   {.high_addresses = true, .stagger = launch.stagger_word, .collect_metrics = true,
                    .gfx1250_geometry = launch.geometry,
                    .ordinary_tensor_dma = observe_dma ? std::optional{launch.operands} : std::nullopt});
    }
    if (!found)
        throw std::invalid_argument("unknown ordinary row-0 workload");
}

void reject_gfx1250_ordinary_tensor_launch(const char* profile, const char* image, const char* symbol) {
    const auto* bounds = std::getenv("TL_ROCJITSU_CHECK_BUFFERS");
    if (!bounds || std::string_view(bounds) != "1")
        throw std::runtime_error("ordinary Tensor DMA launch rejections require buffer bounds checks");
    const k0_bench::workload workload{"valid tensor shape", 256, 128, 128};
    auto packet = k0_bench::problem(workload).args;
    packet.a = a_base;
    packet.b = b_base;
    packet.c = c_base;
    packet.d = d_base;
    packet.groups = 1;
    packet.wgm = gfx1250_grid_row0({}).workgroup_word;
    packet.gsu |= gfx1250_grid_row0({}).stagger_word << 16;
    const auto reject = [&](const auto& malformed, unsigned groups) {
        // The ABI header is readable. Unmapped record and tensor addresses catch
        // an unexpected dispatch of any of these four routes.
        replay(profile, image, symbol, std::as_bytes(std::span(&malformed, 1)), groups, 128,
               [](const auto&) {}, [](const auto&) {});
    };
    auto gsu2 = packet;
    gsu2.gsu = (gsu2.gsu & ~0xfffu) | 2;
    gsu2.groups *= 2;
    reject(gsu2, gsu2.groups);
    for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        const auto group = k1_bench::grouped_launch(std::span(&packet, 1), route, {256, 128});
        reject(group.arguments(a_base), group.groups);
    }
    reject(k0_bench::pointer_array_packet(packet, {a_base, b_base, c_base, d_base}), packet.groups);
    std::cout << "ordinary Tensor DMA rejected GSU2 and packed, external, and pointer-array routes before accessing operands or output\n";
}

constexpr k0_bench::workload small_device_alpha_case{
    .name = "GridBased K/K DSA", .m = 19, .n = 17, .k = 7, .batches = 2,
    .extra_stride_a = 1, .extra_stride_b = 1, .beta = 0.125f
};

void check_gfx1250_grid_kk_device_alpha(const char* profile, const char* image, const char* symbol,
                                       bool reject,
                                       gfx1250_replay_launch geometry = gfx1250_grid_row1(parse_operand_layout("b-k")),
                                       k0_bench::workload workload = small_device_alpha_case) {
    constexpr std::uint64_t scalar_alpha_address = 0x800000;
    constexpr unsigned device_scalar_alpha_bit = 1u << 11;
    for (const auto scalar : {0.5f, -0.0f}) {
        workload.alpha = scalar;
        auto data = k0_bench::problem(workload);
        pack_operands(data, workload, geometry.operands);
        auto packet = data.args;
        // Deliberately disagree with the value pointed to by the alpha argument.
        packet.alpha = 2;
        const auto [rows, cols, threads] = geometry.geometry;
        packet.groups = ((packet.m + rows - 1) / rows) * ((packet.n + cols - 1) / cols) * packet.batches;
        packet.wgm = geometry.workgroup_word;
        packet.gsu |= device_scalar_alpha_bit | (geometry.stagger_word << 16);
        packet.a = a_base;
        packet.b = b_base;
        packet.c = c_base;
        packet.d = d_base;
        k0_bench::epilogue_arguments epilogue{};
        epilogue.scale = scalar_alpha_address;
        k0_bench::store_epilogue(packet, epilogue);
        const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
        if (reject) {
            auto null_scalar = packet;
            k0_bench::store_epilogue(null_scalar, {});
            auto unsupported_split = packet;
            ++unsupported_split.gsu;
            unsupported_split.groups *= 2;
            auto no_rows = packet;
            no_rows.m = 0;
            simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
                upload(std::as_bytes(std::span(pristine)), d_base);
                const auto check = [&](const auto& malformed, unsigned groups) {
                    dispatch({image, symbol, groups, threads, std::as_bytes(std::span(&malformed, 1))});
                    for (std::size_t i = 0; i < pristine.size(); ++i)
                        if (read(d_base + i * sizeof(float)) != pristine[i])
                            throw std::runtime_error("invalid device alpha packet changed D or padding");
                };
                check(null_scalar, null_scalar.groups);
                check(unsupported_split, unsupported_split.groups);
                for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                    const k1_bench::grouped_launch group(std::span(&packet, 1), route, {rows, cols});
                    auto args = group.arguments(a_base);
                    args.gsu = packet.gsu;
                    args.mapping = packet.wgm;
                    check(args, group.groups);
                }
                auto pointer_array = k0_bench::pointer_array_packet(packet, {a_base, b_base, c_base, d_base});
                check(pointer_array, pointer_array.groups);
                check(no_rows, no_rows.groups);
            }, ROCJITSU_CODE_TARGET_GFX1250, false, 4000000);
            std::cout << "GridBased K/K rejected six illegal scalar-alpha packets before reading unmapped inputs\n";
            return;
        }
        auto output = pristine;
        replay(profile, image, symbol, std::as_bytes(std::span(&packet, 1)), packet.groups,
               threads, [&](const auto& upload) {
            upload(std::as_bytes(std::span(data.a)), a_base);
            upload(std::as_bytes(std::span(data.b)), b_base);
            upload(std::as_bytes(std::span(data.c)), c_base);
            upload(std::as_bytes(std::span(pristine)), d_base);
            upload(std::as_bytes(std::span(&scalar, 1)), scalar_alpha_address);
        }, [&](const auto& read) {
            for (std::size_t i = 0; i < output.size(); ++i)
                output[i] = read(d_base + i * sizeof(float));
        });
        const auto mismatch = std::ranges::mismatch(output, data.expected);
        if (mismatch.in1 != output.end())
            throw std::runtime_error("GridBased K/K DSA mismatch at slot "
                + std::to_string(mismatch.in1 - output.begin()) + ": expected "
                + std::to_string(*mismatch.in2) + ", observed " + std::to_string(*mismatch.in1));
        const auto cells = workload.m * workload.n * workload.batches;
        std::cout << "GridBased K/K bit11 replaced inline alpha with " << scalar
                  << ", matched " << cells << " D cells, and preserved " << output.size() - cells << " padding slots\n";
    }
}

rj_code_target_id_t operand_replay_target(std::string_view name)
{
    if (name == "gfx90a") return ROCJITSU_CODE_TARGET_GFX90A;
    if (name == "gfx942") return ROCJITSU_CODE_TARGET_GFX942;
    if (name == "gfx950") return ROCJITSU_CODE_TARGET_GFX950;
    if (name == "gfx1100") return ROCJITSU_CODE_TARGET_GFX1100;
    if (name == "gfx1200") return ROCJITSU_CODE_TARGET_GFX1200;
    if (name == "gfx1201") return ROCJITSU_CODE_TARGET_GFX1201;
    if (name == "gfx1250") return ROCJITSU_CODE_TARGET_GFX1250;
    throw std::invalid_argument("expected gfx90a, gfx942, gfx950, gfx1100, gfx1200, gfx1201 or gfx1250");
}

void check_cdna_tail_grid(const char* profile, const char* image, const char* symbol,
                          k0_bench::launch_geometry geometry, rj_code_target_id_t target)
{
    const auto [rows, columns, threads] = geometry;
    const std::array shapes{std::array{rows, columns}, std::array{rows + 1, columns + 1},
                            std::array{16u, 17u}};
    struct operand_storage { unsigned extra_a, extra_b, shift_a, shift_b; };
    constexpr operand_storage storage[]{{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0},
                                         {0, 0, 1, 0}, {0, 0, 0, 1}};
    std::mt19937 random(950);
    const std::string arch = target == ROCJITSU_CODE_TARGET_GFX90A ? "gfx90a" : "gfx950";
    std::size_t dispatches = 0;
    for (unsigned k = 0; k <= 257; ++k) {
        for (const auto [m, n] : shapes) {
            for (const auto [extra_a, extra_b, shift_a, shift_b] : storage) {
                const auto name = arch + " tail " + std::to_string(m) + "x" + std::to_string(n) +
                    "x" + std::to_string(k) + " stride+" + std::to_string(extra_a) + "/" +
                    std::to_string(extra_b) + " shift=" + std::to_string(shift_a) + "/" +
                    std::to_string(shift_b);
                const k0_bench::workload workload{name, m, n, k, 2, extra_a, extra_b,
                                                 shift_a, shift_b, 1, -0.5f};
                check_gemm(profile, image, symbol, workload, fractional_problem(workload, random),
                           {.print_summary = false, .high_addresses = true, .gfx950_threads = threads,
                            .gfx950_tile_rows = rows, .gfx950_tile_columns = columns, .target = target});
                ++dispatches;
            }
        }
    }
    std::cout << dispatches << ' ' << arch << " K-tail cases matched CPU GEMM and D padding above 4 GiB\n";
}

void check_fractional_grid(const char* profile, const char* image, const char* symbol,
                           std::optional<k0_bench::launch_geometry> geometry)
{
    constexpr std::array extents{7u, 8u, 9u, 15u, 16u, 17u, 31u, 32u, 33u};
    const auto boundaries = [](unsigned tile) {
        return std::array{7u, 8u, 9u, 15u, 16u, 17u, tile - 1, tile, tile + 1};
    };
    const auto rows = geometry ? boundaries(geometry->rows) : extents;
    const auto columns = geometry ? boundaries(geometry->columns) : extents;
    constexpr std::array long_k{95u, 96u, 97u, 127u, 128u, 129u, 257u, 513u};
    std::size_t dispatches = 0;
    std::mt19937 random(1250);
    const auto check_k = [&](unsigned k) {
        for (unsigned m : rows)
            for (unsigned n : columns)
                for (unsigned layout = 0; layout < 2; ++layout) {
                    const auto name = "fractional " + std::to_string(m) + "x" + std::to_string(n) +
                                      "x" + std::to_string(k) + " layout " + std::to_string(layout);
                    const k0_bench::workload workload{name, m, n, k, 1 + layout,
                        layout, layout, layout, 0, float(layout), -0.5f};
                    const auto data = fractional_problem(workload, random);
                    check_gemm(profile, image, symbol, workload, data,
                               {.print_summary = false, .high_addresses = true, .gfx1250_geometry = geometry});
                    ++dispatches;
                }
    };
    for (unsigned k = 1; k <= 64; ++k)
        check_k(k);
    for (unsigned k : long_k)
        check_k(k);
    std::cout << dispatches << " seeded fractional gfx1250 cases above 4 GiB matched CPU GEMM and D padding\n";
}

void check_prefetch_grid(const char* profile, const char* image, const char* symbol)
{
    // Cross groups of two and three full blocks, then leave zero, one or two blocks to drain.
    constexpr unsigned reduction_sizes[]{0, 1, 31, 32, 33, 63, 64, 65, 95, 96, 97,
                                         127, 128, 129, 159, 160, 161, 192, 193, 224, 225, 257};
    constexpr unsigned shapes[][2]{{32, 32}, {33, 32}, {32, 33}, {33, 33}, {64, 64}, {16, 31}};
    struct storage_case { unsigned extra_a, extra_b, shift_a, shift_b; };
    constexpr storage_case storage[]{{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0},
                                     {0, 0, 1, 0}, {0, 0, 0, 1}};
    const auto padding_for_alignment = [](unsigned size) { return ((size + 3) / 4 % 2) * 4; };
    std::size_t dispatches = 0;
    std::mt19937 random(1251);
    for (unsigned k : reduction_sizes)
        for (const auto& [m, n] : shapes)
            for (const auto [extra_a, extra_b, shift_a, shift_b] : storage) {
                const auto name = "prefetch " + std::to_string(m) + "x" + std::to_string(n) + "x" +
                    std::to_string(k) + " stride+" + std::to_string(extra_a) + "/" +
                    std::to_string(extra_b) + " shift=" + std::to_string(shift_a) + "/" +
                    std::to_string(shift_b);
                const k0_bench::workload spec{name, m, n, k, 2,
                    padding_for_alignment(k) + extra_a, padding_for_alignment(n) + extra_b,
                    shift_a, shift_b, 1, -0.5f};
                const auto data = fractional_problem(spec, random);
                check_gemm(profile, image, symbol, spec, data,
                           {.print_summary = false, .high_addresses = true});
                ++dispatches;
            }
    std::cout << dispatches << " gfx1250 prefetch cases matched CPU GEMM and D padding\n";
}

void check_long_reduction(const char* profile, const char* image, const char* symbol,
                          k0_bench::launch_geometry geometry,
                          rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250)
{
    const auto rows = geometry.rows;
    const auto columns = geometry.columns;
    const k0_bench::workload workloads[]{
        {"aligned-long-k", rows, columns, 4096},
        {"shifted-long-k-tail-a", rows + 1, columns, 4097, 1, 0, 0, 1, 0, -0.5f},
        {"shifted-long-k-tail-b", rows, columns + 1, 4097, 1, 0, 0, 0, 1, -0.5f},
        {"odd-stride-long-k-tail", rows + 1, columns + 1, 4097, 1, 1, 1, 0, 0, -0.5f},
    };
    gemm_replay_options options{.high_addresses = true, .target = target};
    if (target == ROCJITSU_CODE_TARGET_GFX950) {
        options.gfx950_threads = geometry.threads;
        options.gfx950_tile_rows = rows;
        options.gfx950_tile_columns = columns;
        // A full 256-row tile at K=4097 needs more than 2 MiB for A.
        options.strided_spacing = 0x400000;
    } else {
        options.gfx1250_geometry = geometry;
    }
    std::mt19937 random(1254);
    for (const auto& workload : workloads)
        check_gemm(profile, image, symbol, workload, fractional_problem(workload, random), options);
}

void check_long_pointer_array(const char* profile, const char* image, const char* symbol,
                              k0_bench::launch_geometry geometry, rj_code_target_id_t target)
{
    gemm_replay_options options{.pointer_array = true, .high_addresses = true, .stagger = 16,
                               .align_first_batch_operands = true, .collect_metrics = true,
                               .target = target};
    if (target == ROCJITSU_CODE_TARGET_GFX950) {
        options.gfx950_threads = geometry.threads;
        options.gfx950_tile_rows = geometry.rows;
        options.gfx950_tile_columns = geometry.columns;
    } else {
        options.gfx1250_geometry = geometry;
    }
    const k0_bench::workload aligned{"pointer-array-aligned-and-misaligned-batches",
        geometry.rows, geometry.columns, 512, 2};
    const k0_bench::workload edge{"pointer-array-long-tail-with-beta",
        geometry.rows + 1, geometry.columns + 1, 513, 2, 1, 1, 0, 0, -0.5f};
    std::mt19937 random(6120);
    check_gemm(profile, image, symbol, aligned, fractional_problem(aligned, random), options);
    const auto data = fractional_problem(edge, random);
    check_gemm(profile, image, symbol, edge, data, options);
    options.wrong_second_a = true;
    if (!check_gemm(profile, image, symbol, edge, data, options))
        throw std::runtime_error("wrong second-batch A base did not fail the high-address oracle");
    std::cout << "Wrong second-batch A base detected above 4 GiB\n";
}

void check_k0_operand_layout(const char* profile, const char* image, const char* symbol,
                             k0_bench::launch_geometry geometry, rj_code_target_id_t target,
                             operand_layout layout, replay_precision precision = {})
{
    const auto [rows, columns, threads] = geometry;
    const k0_bench::workload workloads[]{
        {"layout-aligned", rows, columns, 128},
        {"layout-shifted-a-tail", rows + 1, columns, 257, 1, 0, 0, 1, 0, -0.5f},
        {"layout-shifted-b-and-odd-strides", rows, columns + 1, 129, 2, 1, 1, 0, 1, 1},
        {"layout-pointer-array", rows + 1, columns + 1, 97, 2, 1, 1, 0, 0, -0.5f},
        {"layout-zero-k", rows - 1, columns - 1, 0, 1, 0, 0, 0, 0, 2},
    };
    std::mt19937 random(1257);
    for (const auto& workload : workloads) {
        auto data = fractional_problem(workload, random);
        pack_operands(data, workload, layout);
        if (precision.bf16_inputs)
            encode_bf16_inputs(data);
        check_gemm(profile, image, symbol, workload, data,
                   {.pointer_array = workload.name == "layout-pointer-array",
                    .high_addresses = true, .gfx950_threads = threads,
                    .gfx950_tile_rows = rows, .gfx950_tile_columns = columns, .target = target,
                    .output = precision.output});
    }
}

void check_gfx90a_private_buffer(const char* profile, const char* image, const char* symbol)
{
    constexpr unsigned lanes = 64, result_words_per_lane = 8, scratch_value = 0x42;
    const std::array<std::uint32_t, lanes * result_words_per_lane> sentinel{};
    const std::uint64_t destination = d_base;
    replay(profile, image, symbol, std::as_bytes(std::span(&destination, 1)), 1, lanes,
        [&](const auto& upload) {
            upload(std::as_bytes(std::span(sentinel)), d_base);
        }, [&](const auto& read) {
            unsigned matching = 0;
            for (unsigned lane = 0; lane < lanes; ++lane) {
                const auto base = d_base + (lane * result_words_per_lane) * sizeof(std::uint32_t);
                const auto value = std::bit_cast<std::uint32_t>(read(base + 4 * sizeof(std::uint32_t)));
                matching += value == scratch_value + lane;
            }
            if (matching != lanes)
                throw std::runtime_error(std::to_string(matching) + " of 64 scratch round trips match");
            std::cout << "64 of 64 scratch round trips match\n";
        }, ROCJITSU_CODE_TARGET_GFX90A);
}

void check_gfx90a_mfma_32x32x8(const char* profile, const char* image, const char* symbol,
                              matrix_storage output, k0_bench::launch_geometry geometry)
{
    const auto [m, n, threads] = geometry;
    const k0_bench::workload workloads[]{
        {"gfx90a-mfma-32x32x8-aligned", m, n, 128},
        {"gfx90a-mfma-32x32x8-edge-tail-batch-beta", m + 8, n + 3, 129, 2, 0, 0, 0, 0, -0.5f},
    };
    std::mt19937 random(1257);
    for (const auto& workload : workloads) {
        auto data = fractional_problem(workload, random);
        pack_operands(data, workload, parse_operand_layout("a-free-b-k"));
        check_gemm(profile, image, symbol, workload, data,
                   {.gfx950_threads = threads, .gfx950_tile_rows = m,
                    .gfx950_tile_columns = n, .target = ROCJITSU_CODE_TARGET_GFX90A,
                    .output = output, .alpha_beta_packet = true});
    }
}

void stage_preshuffled_a(k0_bench::problem& data, bool ordinary) {
    const auto& dims = data.args;
    const auto padded_rows = (dims.m + 15) / 16 * 16;
    const auto padded_k = (dims.k + 31) / 32 * 32;
    const auto batch_elements = padded_rows * padded_k + 32;
    std::vector<std::uint16_t> staged(batch_elements * dims.batches, 0);
    for (unsigned batch = 0; batch < dims.batches; ++batch) {
        const auto at = [&](unsigned row, unsigned k) {
            return row < dims.m && k < dims.k
                ? data.a[batch * dims.batch_a + row * dims.stride_a + k] : std::uint16_t{};
        };
        auto dest = staged.begin() + batch * batch_elements;
        if (ordinary) {
            for (unsigned row = 0; row < padded_rows; ++row)
                for (unsigned k = 0; k < padded_k; ++k)
                    *dest++ = at(row, k);
            continue;
        }
        for (unsigned row_block = 0; row_block < padded_rows; row_block += 16)
            for (unsigned k_block = 0; k_block < padded_k; k_block += 32)
                for (unsigned k_slice = 0; k_slice < 32; k_slice += 8)
                    for (unsigned row = row_block; row < row_block + 16; ++row)
                        for (unsigned k = k_block + k_slice; k < k_block + k_slice + 8; ++k)
                            *dest++ = at(row, k);
    }
    data.a = std::move(staged);
    data.args.stride_a = padded_k;
    data.args.batch_a = batch_elements;
}

void check_preshuffled_a(const char* profile, const char* image, const char* symbol) {
    constexpr k0_bench::workload workloads[]{
        {"swizzled-aligned", 32, 16, 128},
        {"swizzled-four-tiles", 64, 32, 224},
        {"swizzled-padded-batch-and-k-tail", 33, 17, 129, 2, 0, 1, 0, 0, -0.5f},
        {"swizzled-short-k-tail", 31, 15, 17},
    };
    const gemm_replay_options options{.high_addresses=true, .gfx950_threads=128,
                                     .gfx950_tile_rows=32, .gfx950_tile_columns=16,
                                     .target=ROCJITSU_CODE_TARGET_GFX942};
    constexpr operand_layout bk{contiguous_axis::reduction, contiguous_axis::reduction};
    for (const auto& work : workloads) {
        k0_bench::problem data(work);
        pack_operands(data, work, bk);
        stage_preshuffled_a(data, false);
        check_gemm(profile, image, symbol, work, data, options);
    }

    const auto& negative = workloads[0];
    k0_bench::problem ordinary(negative);
    pack_operands(ordinary, negative, bk);
    stage_preshuffled_a(ordinary, true);
    try {
        check_gemm(profile, image, symbol, negative, ordinary, options);
    } catch (const std::runtime_error& failure) {
        if (std::string_view(failure.what()).find("GEMM or padding mismatch") == std::string_view::npos)
            throw;
        std::cout << "same-sized ordinary A failed the GEMM comparison\n";
        return;
    }
    throw std::runtime_error("ordinary A unexpectedly matched the swizzled output");
}

struct workgroup_mapping
{
    unsigned xcc;
    unsigned chunk;
};

std::vector<unsigned> mapped_tiles(unsigned rows, unsigned columns, int mapping)
{
    std::vector<unsigned> result(rows * columns);
    std::iota(result.begin(), result.end(), 0);
    if (mapping == 0)
        return result;

    const bool block_rows = mapping < 0;
    const auto width = static_cast<unsigned>(std::abs(mapping));
    const auto blocked = block_rows ? rows : columns;
    const auto other = block_rows ? columns : rows;
    const auto tile_id = [=](unsigned axis, unsigned cross) {
        return block_rows ? cross * rows + axis : axis * rows + cross;
    };
    for (unsigned first = 0; first < blocked; first += width) {
        const auto last = std::min(first + width, blocked);
        std::vector<unsigned> before;
        for (unsigned axis = first; axis < last; ++axis)
            for (unsigned cross = 0; cross < other; ++cross)
                before.push_back(tile_id(axis, cross));
        auto raw = before.begin();
        for (unsigned cross = 0; cross < other; ++cross)
            for (unsigned axis = first; axis < last; ++axis)
                result[*raw++] = tile_id(axis, cross);
    }
    return result;
}

std::vector<unsigned> interleaved_groups(unsigned groups, unsigned xcc, unsigned chunk)
{
    const unsigned chunk_size = chunk == 0 ? groups : chunk;
    std::vector<unsigned> order;
    for (unsigned begin = 0; begin < groups; begin += chunk_size) {
        const unsigned chunk_groups = std::min(chunk_size, groups - begin);
        const unsigned per_stripe = chunk_groups / xcc;
        for (unsigned position = 0; position < per_stripe; ++position)
            for (unsigned stripe = 0; stripe < xcc; ++stripe)
                order.push_back(begin + stripe * per_stripe + position);
        for (unsigned remaining = xcc * per_stripe; remaining < chunk_groups; ++remaining)
            order.push_back(begin + remaining);
    }
    return order;
}

std::size_t check_mapping_workload(const char* profile, const char* image, const char* symbol,
                                   const k0_bench::workload& workload, k0_bench::launch_geometry geometry,
                                   rj_code_target_id_t target)
{
    const auto rows = (workload.m + geometry.rows - 1) / geometry.rows;
    const auto columns = (workload.n + geometry.columns - 1) / geometry.columns;
    const auto groups_per_batch = rows * columns;
    const k0_bench::problem data(workload);
    auto packet = data.args;
    // Leave room for the larger CDNA tiles without overlapping the fixed launch buffers.
    const auto [a, b, c, d] = target == ROCJITSU_CODE_TARGET_GFX1250
        ? std::array{a_base, b_base, c_base, d_base}
        : std::array<std::uint64_t, 4>{0x101000000, 0x102000000, 0x103000000, 0x104000000};
    packet.a = a;
    packet.b = b;
    packet.c = c;
    packet.d = d;
    packet.groups = groups_per_batch * packet.batches;
    const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
    constexpr std::array mappings{workgroup_mapping{1, 0}, workgroup_mapping{2, 0},
        workgroup_mapping{4, 0}, workgroup_mapping{2, 4}, workgroup_mapping{4, 4},
        workgroup_mapping{4, 8}};
    std::size_t dispatches = 0;
    for (int mapping : {-3, -2, 0, 2, 3}) {
        const auto mapped = mapped_tiles(rows, columns, mapping);
        for (const auto [xcc, chunk] : mappings) {
            packet.wgm = static_cast<std::uint16_t>(mapping) | (xcc << 16) | (chunk << 22);
            const auto order = interleaved_groups(packet.groups, xcc, chunk);
            std::vector<bool> active(packet.groups, false);
            for (unsigned prefix = 1; prefix <= packet.groups; ++prefix) {
                const auto logical = order[prefix - 1];
                const auto batch = logical / groups_per_batch;
                const auto mapped_group = batch * groups_per_batch + mapped[logical % groups_per_batch];
                active[mapped_group] = true;
                auto expected = pristine;
                for (unsigned batch = 0; batch < packet.batches; ++batch)
                    for (unsigned column = 0; column < packet.n; ++column)
                        for (unsigned row = 0; row < packet.m; ++row) {
                            const auto group = batch * groups_per_batch + (column / geometry.columns) * rows + row / geometry.rows;
                            const auto slot = batch * packet.batch_d + column * packet.stride_d + row;
                            if (active[group])
                                expected[slot] = data.expected[slot];
                        }

                // Keep the full group count in kernarg while truncating the physical dispatch.
                replay(profile, image, symbol, std::as_bytes(std::span(&packet, 1)), prefix,
                       geometry.threads, [&](const auto& upload) {
                    upload(std::as_bytes(std::span(data.a)), a);
                    upload(std::as_bytes(std::span(data.b)), b);
                    upload(std::as_bytes(std::span(data.c)), c);
                    upload(std::as_bytes(std::span(pristine)), d);
                }, [&](const auto& read) {
                    for (std::size_t i = 0; i < expected.size(); ++i)
                        if (read(d + i * sizeof(float)) != expected[i])
                            throw std::runtime_error(std::string(workload.name) + " mapping " +
                                std::to_string(mapping) + ", XCC " + std::to_string(xcc) +
                                ", chunk " + std::to_string(chunk) + ", prefix " + std::to_string(prefix) +
                                ", unexpected D slot " + std::to_string(i));
                }, target);
                ++dispatches;
            }
        }
    }
    return dispatches;
}

void check_mapping(const char* profile, const char* image, const char* symbol,
                   k0_bench::launch_geometry geometry,
                   rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250)
{
    const auto rows = geometry.rows;
    const auto columns = geometry.columns;
    const k0_bench::workload workloads[]{
        {"2x2 tiles, two batches", 2 * rows - 17, 2 * columns - 3, 65, 2, 0, 0, 0, 0, 2},
        {"2x3 tiles, two batches", 2 * rows - 17, 3 * columns - 1, 65, 2, 0, 0, 0, 0, 2},
        {"3x2 tiles, one batch", 3 * rows - 1, 2 * columns - 17, 65, 1, 0, 0, 0, 0, 2},
    };
    std::size_t dispatches = 0;
    for (const auto& workload : workloads)
        dispatches += check_mapping_workload(profile, image, symbol, workload, geometry, target);
    const auto arch = target == ROCJITSU_CODE_TARGET_GFX1250 ? "gfx1250"
        : (target == ROCJITSU_CODE_TARGET_GFX950 ? "gfx950" : "gfx90a");
    std::cout << dispatches << " partial " << arch << " grids wrote exactly their mapped GEMM tiles\n";
}

template<class Arguments>
struct conversion_packet_for
{
    Arguments args;
    std::array<std::uint32_t, 3> block_count;
    std::array<std::uint16_t, 3> group_size;
    std::array<std::uint16_t, 3> remainder{};
    std::array<std::byte, 16> padding{};
    std::array<std::uint64_t, 3> global_offset{};
    std::uint16_t grid_dimensions = 1;
    std::array<std::byte, 190> unused{};
};

using conversion_packet = conversion_packet_for<tensilelite::codegen::K0ConversionArguments>;
using compact_conversion_packet = conversion_packet_for<tensilelite::codegen::K0CompactConversionArguments>;

static_assert(offsetof(conversion_packet, block_count) == 128);
static_assert(offsetof(conversion_packet, group_size) == 140);
static_assert(offsetof(conversion_packet, global_offset) == 168);
static_assert(offsetof(conversion_packet, grid_dimensions) == 192);
static_assert(sizeof(conversion_packet) == 384);
static_assert(offsetof(compact_conversion_packet, block_count) == 96);
static_assert(offsetof(compact_conversion_packet, group_size) == 108);
static_assert(offsetof(compact_conversion_packet, global_offset) == 136);
static_assert(offsetof(compact_conversion_packet, grid_dimensions) == 160);
static_assert(sizeof(compact_conversion_packet) == 352);

using k0_bench::epilogue_fixture;
using k0_bench::reference_activation;
using tensilelite::codegen::Activation;

struct split_input_format {
    operand_layout operands{};
    bool bf16 = false;
    unsigned depth = 32;
    matrix_storage cd = matrix_storage::f32;
    std::uint32_t workgroup_word = 0;
    std::uint32_t stagger_word = 0;
    bool compact = false;
    unsigned split_count = 2;
    bool round_robin = false;
};

enum class split_replay { complete, first_plane, xcc_prefix, wrong_count, wrong_workgroup_order, coalesced };

struct split_conversion_check {
    unsigned width = 0;
    std::optional<bool> half_bias;
    bool shifted_workspace = false;
    split_replay launch = split_replay::complete;
};

bool check_split_workspace(const char* profile, const char* image, const char* symbol,
                           const k0_bench::workload& workload, bool wrong_offset = false,
                           const char* conversion_image = nullptr,
                           std::optional<k0_bench::launch_geometry> geometry = std::nullopt,
                           rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250,
                           split_input_format input = {}, split_conversion_check conversion = {})
{
    constexpr std::uint64_t allocation = 0x700000;
    constexpr std::size_t guard_slots = 8;
    constexpr auto workspace = allocation + guard_slots * sizeof(float);
    const bool coalesced = workload.name.ends_with("-coalesced");
    k0_bench::problem data(workload);
    pack_operands(data, workload, input.operands);
    if (input.bf16)
        encode_bf16_inputs(data);
    const k0_bench::split_workspace_reference reference(data.args, coalesced, input.depth, input.split_count);
    using tensilelite::codegen::k0_output_format;
    const auto format = input.cd == matrix_storage::f16 ? k0_output_format::f16
        : input.cd == matrix_storage::bf16 ? k0_output_format::bf16 : k0_output_format::f32;

    auto args = data.args;
    args.a = a_base;
    args.b = b_base;
    args.c = c_base;
    args.d = d_base;
    args.wgm = input.workgroup_word;
    if (geometry)
        args.groups = ((args.m + geometry->rows - 1) / geometry->rows)
                      * ((args.n + geometry->columns - 1) / geometry->columns) * args.batches;
    const auto threads = geometry ? geometry->threads
        : target == ROCJITSU_CODE_TARGET_GFX1250 ? k0_bench::threads / 2 : k0_bench::threads;
    auto packet = k0_bench::split_workspace_packet(
        args, workspace + (wrong_offset ? sizeof(float) : 0), coalesced,
        input.split_count, input.round_robin, format);
    packet.gsu |= input.stagger_word << 16;
    const bool xcc_prefix = conversion.launch == split_replay::xcc_prefix;
    const auto dispatch_groups = xcc_prefix ? 2u : conversion.launch == split_replay::first_plane
        ? packet.groups / input.split_count : packet.groups;
    if (conversion.launch == split_replay::wrong_count)
        packet.gsu = (packet.gsu & ~0xfffu) | 2;
    if (conversion.launch == split_replay::wrong_workgroup_order)
        packet.gsu ^= 0x4000u;
    if (conversion.launch == split_replay::coalesced)
        packet.gsu |= 0x8000u;
    const std::vector<float> pristine(reference.values.size() + 2 * guard_slots, k0_bench::unwritten);
    auto observed = pristine;
    const auto final_cd_bytes = storage_bytes(input.cd);
    const auto padding = rounded_output(k0_bench::unwritten, input.cd);
    const std::vector<float> untouched(data.expected.size(), padding);
    auto expected = pristine;
    if (conversion.launch == split_replay::complete)
        std::ranges::copy(reference.values, expected.begin() + guard_slots);
    else if (conversion.launch == split_replay::first_plane)
        std::ranges::copy(std::span(reference.values).first(reference.plane), expected.begin() + guard_slots);
    else if (xcc_prefix) {
        if (!geometry || packet.groups != 16 || input.round_robin || input.split_count != 4 ||
            args.batches != 1 || args.m > geometry->rows || args.n <= 3 * geometry->columns)
            throw std::invalid_argument("The XCC prefix expects one M tile and four N tiles");
        // With sixteen groups and XCC8, physical groups 0 and 1 select splits 0 and 2 of N tile zero.
        for (const unsigned part : {0u, 2u}) {
            const auto offset = part * reference.plane;
            const auto first_tile = std::span(reference.values).subspan(offset, args.m * geometry->columns);
            std::ranges::copy(first_tile, expected.begin() + guard_slots + offset);
        }
    }
    auto converted = untouched;
    std::optional<epilogue_fixture> epilogue;
    if (input.compact && conversion.half_bias)
        throw std::invalid_argument("Compact split replay accepts only alpha and beta");
    if (conversion.half_bias.has_value())
        epilogue.emplace(data, Activation::Relu, *conversion.half_bias, 0x800000, 0x810000);

    const auto compact_packet = k0_bench::split_k::compact_packet(packet);
    const std::span<const std::byte> gemm_packet = input.compact
        ? std::span<const std::byte>(compact_packet) : std::as_bytes(std::span(&packet, 1));
    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        upload(std::as_bytes(std::span(data.a)), a_base);
        upload(std::as_bytes(std::span(data.b)), b_base);
        upload_output(upload, data.c, c_base, input.cd);
        upload_output(upload, untouched, d_base, input.cd);
        upload(std::as_bytes(std::span(pristine)), allocation);
        dispatch({.image = image, .symbol = symbol, .groups = dispatch_groups, .threads = threads,
                  .packet = gemm_packet, .expect_no_memory = conversion.launch != split_replay::complete &&
                      conversion.launch != split_replay::first_plane && !xcc_prefix});
        for (std::size_t i = 0; i < observed.size(); ++i)
            observed[i] = read(allocation + i * sizeof(float));
        for (std::size_t i = 0; i < untouched.size(); ++i)
            if (read_output(read, d_base + i * final_cd_bytes, input.cd) != untouched[i])
                throw std::runtime_error("split K0 wrote to the final D buffer");

        if (!conversion_image || observed != expected)
            return;

        namespace codegen = tensilelite::codegen;
        const auto output_request = k0_bench::split_workspace_output_request(args, workspace, format,
                                                                           input.split_count);
        const auto verify_converter_launch = [&](const auto& output) {
            if (conversion.width) {
                const auto elements = std::uint64_t{args.m} * args.n * args.batches;
                const auto work_per_group = 256 * conversion.width;
                if (output.symbol.back() != '0' + conversion.width ||
                    output.work_groups != (elements + work_per_group - 1) / work_per_group ||
                    output.work_group_size != 256)
                    throw std::runtime_error("split converter width and grid differ from host policy");
            }
        };
        const auto launch_conversion = [&](const auto& output, auto converted_args) {
            if (conversion.shifted_workspace)
                converted_args.args.workspace += sizeof(float);
            constexpr std::uint64_t conversion_base = 0x2000000;
            constexpr std::uint64_t conversion_args = packet_base + 0x1000;
            dispatch({conversion_image, output.symbol, output.work_groups, output.work_group_size,
                      std::as_bytes(std::span(&converted_args, 1)), conversion_base, conversion_args});
        };
        if (input.compact) {
            const auto output = codegen::describe_k0_compact_output_conversion(output_request);
            verify_converter_launch(output);
            launch_conversion(output, compact_conversion_packet{
                output.arguments, {output.work_groups, 1, 1}, {output.work_group_size, 1, 1}});
        } else {
            auto output = codegen::describe_k0_output_dispatch(output_request).after_gemm.value();
            verify_converter_launch(output);
            if (epilogue) {
                const auto& options = epilogue->args;
                epilogue->upload_to(upload);
                output.arguments.bias = options.bias;
                output.arguments.scale_alpha_vector = options.scale;
                output.arguments.stride_bias = options.bias_stride;
                output.arguments.activation_alpha = options.activation_alpha;
                output.arguments.activation_beta = options.activation_beta;
                output.arguments.activation_type = options.activation_type;
                if (*conversion.half_bias) {
                    output.symbol = k0_bench::split_k::half_bias_converter(input.split_count,
                                                                           conversion.width);
                }
            }
            launch_conversion(output, conversion_packet{
                output.arguments, {output.work_groups, 1, 1}, {output.work_group_size, 1, 1}});
        }
        for (std::size_t i = 0; i < converted.size(); ++i)
            converted[i] = read_output(read, d_base + i * final_cd_bytes, input.cd);
        for (std::size_t i = 0; i < observed.size(); ++i)
            if (read(allocation + i * sizeof(float)) != observed[i])
                throw std::runtime_error("conversion changed the workspace");
    }, target);

    const auto planes = std::span(observed).subspan(guard_slots, reference.values.size());
    if (wrong_offset)
        return observed != expected && observed[guard_slots] == k0_bench::unwritten &&
            observed[guard_slots + planes.size()] != k0_bench::unwritten;
    const auto mismatch = std::ranges::mismatch(observed, expected);
    if (mismatch.in1 != observed.end())
        throw std::runtime_error(std::string(workload.name) + " split plane or guard mismatch at slot "
                                 + std::to_string(mismatch.in1 - observed.begin()));
    if (conversion.launch != split_replay::complete) {
        std::cout << workload.name << " preserved every unselected workspace slot and all D guards\n";
        return true;
    }
    auto final_d = untouched;
    reference.finish(data, planes, final_d);
    const auto round_cd = [&](float value) { return rounded_output(value, input.cd); };
    std::ranges::transform(final_d, final_d.begin(), round_cd);
    std::ranges::transform(data.expected, data.expected.begin(), round_cd);
    if (final_d != data.expected)
        throw std::runtime_error(std::string(workload.name) + " CPU conversion did not reproduce CPU GEMM");
    if (conversion.shifted_workspace) {
        for (std::size_t i = 0; i < converted.size(); ++i)
            if (data.expected[i] == padding && converted[i] != padding)
                throw std::runtime_error("shifted converter changed a final D guard");
        return converted != data.expected;
    }
    if (epilogue)
        std::ranges::transform(epilogue->expected, epilogue->expected.begin(), round_cd);
    std::cout << workload.name << " matched " << planes.size()
              << " split-plane values, preserved workspace and D guards, and reproduced CPU GEMM\n";
    if (conversion_image) {
        const auto& expected_d = epilogue ? epilogue->expected : data.expected;
        const auto mismatch = std::ranges::mismatch(converted, expected_d);
        if (mismatch.in1 != converted.end())
            throw std::runtime_error(std::string(workload.name) + " writer conversion mismatch at D slot "
                                     + std::to_string(mismatch.in1 - converted.begin()) + ": expected "
                                     + std::to_string(*mismatch.in2) + ", observed "
                                     + std::to_string(*mismatch.in1));
        std::cout << workload.name << " original writer conversion matched all " << converted.size()
                  << " final D slots";
        if (conversion.width)
            std::cout << " with VW" << conversion.width;
        if (epilogue)
            std::cout << ", FP" << (*conversion.half_bias ? 16 : 32) << " bias, scale and ReLU";
        std::cout << '\n';
    }
    return true;
}

void check_fragment_split(const char* profile, const char* image, const char* symbol,
                          k0_bench::launch_geometry geometry, const char* converter,
                          rj_code_target_id_t target, split_input_format input = {})
{
    const k0_bench::workload workspaces[]{
        {"interleaved-wave-fragments", geometry.rows + 1, geometry.columns + 1, 225, 2, 4, 7, 0, 0, 2},
        {"wave-fragments-coalesced", geometry.rows + 1, geometry.columns + 1, 225, 2, 4, 7, 0, 0, 2},
        {"wave-fragments-empty-coalesced", geometry.rows - 1, geometry.columns + 1, 17, 2, 4, 7, 0, 0, 2},
        {"interleaved-wave-fragments-aligned", 2 * geometry.rows, geometry.columns, 224, 1, 0, 0, 0, 0, 2},
    };
    for (const auto& workload : workspaces)
        check_split_workspace(profile, image, symbol, workload, false, converter, geometry, target, input);
    if (!check_split_workspace(profile, image, symbol, workspaces[0], true, nullptr, geometry, target, input))
        throw std::runtime_error("shifted wave-fragment workspace was not rejected");
}

constexpr auto gfx942_hhs_split_geometry = k0_bench::split_k::gfx942_hhs_geometry;

constexpr split_input_format gfx942_hhs_split_input(bool compact)
{
    namespace split_k = k0_bench::split_k;
    return {split_k::gfx942_hhs_operands, false, split_k::gfx942_hhs_depth, matrix_storage::f16,
            split_k::gfx942_hhs_workgroup_word, split_k::gfx942_hhs_stagger_word, compact};
}

void check_gfx942_row327_split(const char* profile, const char* image, const char* symbol,
                                const char* converter)
{
    constexpr auto geometry = gfx942_hhs_split_geometry;
    constexpr auto target = ROCJITSU_CODE_TARGET_GFX942;
    constexpr auto input = gfx942_hhs_split_input(false);
    constexpr k0_bench::workload workloads[]{
        {"gfx942-row327-aligned", 96, 128, 256, 1, 0, 0, 0, 0, -0.5f, 0.25f},
        {"gfx942-row327-batched-edges-and-k-tail", 97, 129, 225, 2, 4, 4, 0, 0, -0.5f, 0.25f},
        {"gfx942-row327-empty-split", 95, 129, 17, 2, 4, 4, 0, 0, 2, 0.5f},
        {"gfx942-row327-multiblock-stagger", 96, 256, 1089, 1, 4, 4, 0, 0, 2, 0.5f},
    };
    constexpr std::array widths{4u, 1u, 1u, 4u};
    for (unsigned i = 0; i < std::size(workloads); ++i)
        check_split_workspace(profile, image, symbol, workloads[i], false, converter, geometry, target,
                              input, {.width = widths[i]});
    const auto& edge = workloads[1];
    if (!check_split_workspace(profile, image, symbol, edge, true, nullptr, geometry, target, input))
        throw std::runtime_error("gfx942 row 327 shifted GEMM workspace escaped the split-plane oracle");
    std::cout << "gfx942 row 327 shifted GEMM workspace detected\n";
    if (!check_split_workspace(profile, image, symbol, edge, false, converter, geometry, target,
                               input, {.width = 1, .shifted_workspace = true}))
        throw std::runtime_error("gfx942 row 327 shifted converter workspace escaped the final D oracle");
    std::cout << "gfx942 row 327 shifted converter workspace detected\n";

    constexpr k0_bench::workload vector2{"gfx942-row327-even-not-multiple-of-four",
        98, 129, 129, 2, 4, 4, 0, 0, -0.5f, 0.25f};
    const std::array epilogues{edge, vector2, workloads[0]};
    for (unsigned index = 0; index < epilogues.size(); ++index)
        for (bool half_bias : {false, true})
            check_split_workspace(profile, image, symbol, epilogues[index], false, converter,
                                  geometry, target, input, {.width = 1u << index, .half_bias = half_bias});
}

void check_gfx942_row119_split(const char* profile, const char* image, const char* symbol,
                                const char* converter)
{
    constexpr auto geometry = gfx942_hhs_split_geometry;
    constexpr auto target = ROCJITSU_CODE_TARGET_GFX942;
    constexpr auto input = gfx942_hhs_split_input(true);
    constexpr auto& cases = k0_bench::split_k::row119_cases;
    for (const auto& test : cases)
        check_split_workspace(profile, image, symbol, test.dimensions, false, converter, geometry, target,
                              input, {.width = static_cast<unsigned>(test.width)});
    const auto& edge = cases.front().dimensions;
    if (!check_split_workspace(profile, image, symbol, edge, true, nullptr, geometry, target, input))
        throw std::runtime_error("gfx942 row 119 shifted GEMM workspace escaped the split-plane oracle");
    std::cout << "gfx942 row 119 shifted GEMM workspace detected\n";
    if (!check_split_workspace(profile, image, symbol, edge, false, converter, geometry, target,
                               input, {.width = 1, .shifted_workspace = true}))
        throw std::runtime_error("gfx942 row 119 shifted converter workspace escaped the final D oracle");
    std::cout << "gfx942 row 119 shifted converter workspace detected\n";
}

void check_gfx942_four_split(const char* profile, const char* image, const char* symbol,
                             const char* converter, const k0_bench::split_k::narrow_split_profile& selected,
                             bool rejections = false)
{
    namespace split_k = k0_bench::split_k;
    const auto geometry = selected.geometry;
    constexpr auto target = ROCJITSU_CODE_TARGET_GFX942;
    const bool compact = selected.packet == split_k::epilogue_packet::compact;
    const bool bbs = selected.format == matrix_storage::bf16;
    const split_input_format input{
        selected.operands, bbs, selected.depth, selected.format,
        selected.workgroup_word, selected.stagger_word, compact,
        static_cast<unsigned>(selected.workspace.planes),
        selected.workspace.order == split_k::split_workgroup_order::round_robin,
    };
    if (rejections) {
        constexpr std::array invalid{
            std::pair{split_replay::wrong_count, "gfx942-four-wrong-count"},
            std::pair{split_replay::wrong_workgroup_order, "gfx942-four-wrong-workgroup-order"},
            std::pair{split_replay::coalesced, "gfx942-four-unverified-coalescing"},
        };
        for (const auto& [launch, name] : invalid)
            check_split_workspace(profile, image, symbol, {name, 126, 129, 289, 1}, false, nullptr,
                                  geometry, target, input, {.launch = launch});
        return;
    }
    for (std::size_t i = 0; i < selected.cases.size(); ++i) {
        const auto& test = selected.cases[i];
        check_split_workspace(profile, image, symbol, test.dimensions, false, converter, geometry, target,
                              input, {.width = static_cast<unsigned>(test.width)});
        if (!compact && i < 3)
            for (bool half_bias : {false, true})
                check_split_workspace(profile, image, symbol, test.dimensions, false, converter, geometry, target,
                                      input, {.width = static_cast<unsigned>(test.width), .half_bias = half_bias});
    }
    const auto& edge = selected.cases.front().dimensions;
    if (!check_split_workspace(profile, image, symbol, edge, true, nullptr, geometry, target, input) ||
        !check_split_workspace(profile, image, symbol, edge, false, converter, geometry, target,
                               input, {.width = 1, .shifted_workspace = true}))
        throw std::runtime_error("gfx942 four-plane workspace shift escaped the oracle");
    std::cout << "gfx942 four-plane shifted GEMM and converter workspace detected\n";

    if (bbs) {
        constexpr k0_bench::workload xcc_prefix{"gfx942-four-xcc8-prefix", 126, 385, 289, 1};
        check_split_workspace(profile, image, symbol, xcc_prefix, false, nullptr, geometry,
                              target, input, {.launch = split_replay::xcc_prefix});
    } else {
        constexpr k0_bench::workload first_plane{"gfx942-four-first-plane", 126, 129, 289, 1};
        check_split_workspace(profile, image, symbol, first_plane, false, nullptr, geometry,
                              target, input, {.launch = split_replay::first_plane});
    }
}

void check_epilogue(const char* profile, const char* image, const char* symbol,
                    Activation activation, bool half_bias, bool wrong_activation = false,
                    gfx1250_replay_launch launch = {{32, 32, k0_bench::threads / 2}},
                    std::optional<float> device_alpha = {})
{
    constexpr std::uint64_t scale_base = 0x800000;
    constexpr std::uint64_t bias_base = 0x810000;
    auto workload = k0_bench::optional_epilogue_workload;
    if (device_alpha)
        workload.alpha = 1.0f;
    auto data = k0_bench::problem(workload);
    pack_operands(data, workload, launch.operands);
    auto packet = data.args;
    const auto [rows, columns, threads] = launch.geometry;
    packet.groups = ((packet.m + rows - 1) / rows) * ((packet.n + columns - 1) / columns) * packet.batches;
    packet.wgm = launch.workgroup_word;
    packet.gsu |= launch.stagger_word << 16;
    packet.a = a_base;
    packet.b = b_base;
    packet.c = c_base;
    packet.d = d_base;
    if (device_alpha) {
        packet.gsu |= 1u << 11;
        packet.alpha = 2.0f;
    }
    const epilogue_fixture fixture(data, activation, half_bias, scale_base, bias_base, 0, device_alpha);
    auto options = fixture.args;
    if (wrong_activation)
        options.activation_type = static_cast<unsigned>(Activation::None);
    k0_bench::store_epilogue(packet, options);

    const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
    auto output = pristine;
    replay(profile, image, symbol, std::as_bytes(std::span(&packet, 1)), packet.groups,
           threads, [&](const auto& upload) {
        upload(std::as_bytes(std::span(data.a)), a_base);
        upload(std::as_bytes(std::span(data.b)), b_base);
        upload(std::as_bytes(std::span(data.c)), c_base);
        upload(std::as_bytes(std::span(pristine)), d_base);
        fixture.upload_to(upload);
    }, [&](const auto& read) {
        for (std::size_t i = 0; i < output.size(); ++i)
            output[i] = read(d_base + i * sizeof(float));
    });

    const bool approximate = activation == Activation::Gelu || activation == Activation::Sigmoid
                             || activation == Activation::Silu;
    const float tolerance = approximate ? 0.0002f : 0.0f;
    unsigned active_mismatches = 0;
    const auto& expected = fixture.expected;
    for (std::size_t i = 0; i < output.size(); ++i) {
        if (expected[i] == k0_bench::unwritten) {
            if (output[i] != expected[i])
                throw std::runtime_error("epilogue changed a D padding slot");
        } else if (!(std::abs(output[i] - expected[i]) <= tolerance)) {
            if (!wrong_activation)
                throw std::runtime_error("epilogue activation " +
                    std::to_string(static_cast<unsigned>(activation)) + " mismatch at slot " +
                    std::to_string(i) + ": expected " + std::to_string(expected[i]) +
                    ", observed " + std::to_string(output[i]));
            ++active_mismatches;
        }
    }
    if (wrong_activation) {
        if (active_mismatches == 0)
            throw std::runtime_error("disabled activation was not detected by the epilogue oracle");
        std::cout << "disabled activation rejected on " << active_mismatches << " output cells\n";
        return;
    }
    if (device_alpha)
        std::cout << "device alpha " << *device_alpha << ", ";
    std::cout << "activation " << static_cast<unsigned>(activation) << " with FP"
              << (half_bias ? 16 : 32) << " bias matched " << packet.m * packet.n * packet.batches
              << " CPU outputs and preserved D padding\n";
}

void check_gfx950_stream_k_epilogue(const char* profile, const char* image, const char* symbol,
                                   std::string_view schedule_name,
                                   k0_bench::launch_geometry geometry = k0_bench::stream_k::geometry,
                                   matrix_storage input = matrix_storage::f16,
                                   matrix_storage output = matrix_storage::f32, bool half_bias = false,
                                   operand_layout operands = {})
{
    namespace stream_k = tensilelite::stream_k;
    const auto output_bytes = output == matrix_storage::f32 ? sizeof(float) : sizeof(std::uint16_t);
    const auto sentinel = rounded_output(k0_bench::unwritten, output);
    const bool depth128 = schedule_name.ends_with("-depth128");
    const unsigned depth = depth128 ? 128 : 32;
    const unsigned parts = schedule_name == "split4-depth128" ? 4
        : schedule_name == "split3-depth128" ? 3 : 2;
    const unsigned k = depth128 ? (parts - 1) * depth + 1 : 65;
    const k0_bench::workload problem{"stream-k-epilogue", 321, 35, k, 2, 0, 0, 0, 0, -0.5f, 0.5f};
    const unsigned tiles = ((problem.m + geometry.rows - 1) / geometry.rows)
        * ((problem.n + geometry.columns - 1) / geometry.columns) * problem.batches;
    const unsigned iterations = (problem.k + depth - 1) / depth;
    constexpr unsigned grid = 9;
    constexpr std::uint64_t workspace_address = 0x900000;
    constexpr std::uint64_t scale_address = 0xa00000, bias_address = 0xb00000;
    constexpr auto flag_address = k0_bench::stream_k::flag_address;
    constexpr auto queue_words = stream_k::gfx950_queue_stride / sizeof(std::uint32_t);
    constexpr auto arrival_word = stream_k::gfx950_queue_count * queue_words;

    const unsigned split_tiles = schedule_name == "dynamic" ? 0
        : schedule_name == "mixed-split2" ? 3 : tiles;
    const stream_k::dynamic_words schedule{iterations, tiles + (parts - 1) * split_tiles,
        stream_k::hybrid_dynamic | split_tiles, parts, iterations / parts, grid};
    const unsigned workspace_values = split_tiles * parts * geometry.rows * geometry.columns;
    std::vector<std::uint32_t> flags(arrival_word + split_tiles + queue_words, 0x40400000);
    for (unsigned queue = 0; queue < stream_k::gfx950_queue_count; ++queue)
        flags[queue * queue_words] = 0;
    std::fill_n(flags.begin() + arrival_word, split_tiles, 0u);

    enum class test_case { all_active, null_operands, disabled_relu, f32_bias };
    const std::array normal_cases{test_case::all_active, test_case::null_operands, test_case::disabled_relu};
    const std::array bf16_cases{test_case::all_active, test_case::null_operands, test_case::disabled_relu,
                               test_case::f32_bias};
    const auto tests = output == matrix_storage::bf16 ? std::span<const test_case>(bf16_cases)
                                                      : std::span<const test_case>(normal_cases);
    for (auto test : tests) {
        auto workload = problem;
        if (test == test_case::null_operands)
            workload.alpha = 0;
        auto data = k0_bench::stream_k::make_operand_problem(workload, operands);
        if (input == matrix_storage::bf16)
            encode_bf16_inputs(data);
        auto& args = data.args;
        if (workload.alpha != 0) {
            args.a = a_base;
            args.b = b_base;
        }
        args.c = c_base;
        args.d = d_base;
        const auto activation = test == test_case::disabled_relu ? Activation::None : Activation::Relu;
        const auto bias = output == matrix_storage::bf16 && test != test_case::f32_bias
            ? matrix_storage::bf16 : half_bias ? matrix_storage::f16 : matrix_storage::f32;
        const epilogue_fixture epilogue(data, activation, bias, scale_address, bias_address);
        k0_bench::store_epilogue(args, epilogue.args);
        const auto packet = k0_bench::stream_k::pack_dynamic(args, schedule, workspace_address);
        const std::vector<float> pristine(data.expected.size(), sentinel);
        const std::vector<float> workspace(workspace_values + 32, k0_bench::unwritten);
        unsigned negative_cells = 0;
        replay(profile, image, symbol, packet, grid, geometry.threads, [&](const auto& upload) {
            if (workload.alpha != 0) {
                upload(std::as_bytes(std::span(data.a)), args.a);
                upload(std::as_bytes(std::span(data.b)), args.b);
            }
            upload_output(upload, data.c, args.c, output);
            upload_output(upload, pristine, args.d, output);
            upload(std::as_bytes(std::span(workspace)), workspace_address);
            upload(std::as_bytes(std::span(flags)), flag_address);
            epilogue.upload_to(upload);
        }, [&](const auto& read) {
            for (std::size_t i = 0; i < epilogue.expected.size(); ++i) {
                const float reference = rounded_output(epilogue.expected[i], output);
                const float actual = read_output(read, args.d + i * output_bytes, output);
                if (test == test_case::disabled_relu && reference != sentinel && reference < 0)
                    ++negative_cells;
                if (std::bit_cast<std::uint32_t>(actual) != std::bit_cast<std::uint32_t>(reference))
                    throw std::runtime_error(std::string(schedule_name) + " epilogue D slot " + std::to_string(i)
                        + " at alpha=" + std::to_string(workload.alpha)
                        + ": expected " + std::to_string(reference) + ", observed " + std::to_string(actual));
            }
            for (std::size_t i = workspace_values; i < workspace.size(); ++i)
                if (read(workspace_address + i * sizeof(float)) != workspace[i])
                    throw std::runtime_error(std::string(schedule_name) + " epilogue changed workspace guard");
            for (std::size_t i = 0; i < flags.size(); ++i)
                if (std::bit_cast<std::uint32_t>(read(flag_address + i * sizeof(std::uint32_t))) != flags[i])
                    throw std::runtime_error(std::string(schedule_name) + " epilogue changed flag " + std::to_string(i));
        }, ROCJITSU_CODE_TARGET_GFX950);

        if (test == test_case::disabled_relu) {
            if (!negative_cells)
                throw std::runtime_error(std::string(schedule_name) + " epilogue did not detect removed ReLU");
            std::cout << schedule_name << " epilogue detected removed ReLU on " << negative_cells << " D cells\n";
        } else {
            std::cout << schedule_name << " epilogue " << (workload.alpha == 0 ? "null A/B" : "all active")
                      << " matched " << problem.m * problem.n * problem.batches << " D cells and preserved "
                      << pristine.size() - problem.m * problem.n * problem.batches << " D padding slots\n";
        }
    }
}

void check_gfx942_depth128_hhs(const char* profile, const char* image, const char* symbol,
                               k0_bench::launch_geometry tile, unsigned packed_wgm, unsigned packed_gsu,
                               std::string_view check)
{
    constexpr auto storage = matrix_storage::f16;
    constexpr std::uint64_t scale_base = 0x800000, bias_base = 0x810000;
    const unsigned xcc = (packed_wgm >> 16) & 63;
    const auto mapping = static_cast<std::int16_t>(packed_wgm);
    const unsigned chunk = packed_wgm >> 22;
    if ((xcc != 1 && xcc != 8) || (packed_gsu & 4095) != 1)
        throw std::invalid_argument("gfx942 HHS DepthU128 replay requires split 1 and either one or eight XCC stripes");
    if (check != "full" && check != "wrong-activation" &&
        (xcc != 8 || (check != "prefix" && check != "wrong-xcc")))
        throw std::invalid_argument("expected full, wrong-activation, or an eight-XCC prefix or wrong-xcc check");
    const bool remove_activation = check == "wrong-activation";
    const bool remove_xcc = check == "wrong-xcc";

    const unsigned grid_axis = xcc == 1 ? 2u : 4u;
    const k0_bench::workload workload{"gfx942-hhs-depth128", tile.rows * grid_axis, tile.columns * grid_axis,
                                    xcc == 1 ? 1153u : 257u, 1, 0, 0, 0, 0, -0.5f, 0.25f};
    std::mt19937 random(942128);
    auto data = fractional_problem(workload, random);
    pack_operands(data, workload, parse_operand_layout("b-k"));
    auto packet = data.args;
    packet.a = a_base;
    packet.b = b_base;
    packet.c = c_base;
    packet.d = d_base;
    packet.groups = grid_axis * grid_axis;
    packet.wgm = remove_xcc ? (packed_wgm & ~(63u << 16)) | (1u << 16) : packed_wgm;
    packet.gsu = packed_gsu;
    const epilogue_fixture fixture(data, Activation::Relu, true, scale_base, bias_base);
    auto epilogue = fixture.args;
    if (remove_activation)
        epilogue.activation_type = static_cast<unsigned>(Activation::None);
    k0_bench::store_epilogue(packet, epilogue);

    const auto prefix = check == "prefix" || remove_xcc ? 5u : packet.groups;
    const auto striped = interleaved_groups(packet.groups, xcc, chunk);
    const auto mapped = mapped_tiles(grid_axis, grid_axis, mapping);
    std::vector<bool> active(packet.groups);
    for (unsigned i = 0; i < prefix; ++i)
        active[mapped[striped[i]]] = true;
    const std::vector<float> untouched(data.expected.size(), k0_bench::unwritten);
    auto expected = untouched;
    for (unsigned column = 0; column < packet.n; ++column)
        for (unsigned row = 0; row < packet.m; ++row)
            if (active[(column / tile.columns) * grid_axis + row / tile.rows]) {
                const auto slot = column * packet.stride_d + row;
                expected[slot] = fixture.expected[slot];
            }

    unsigned mismatches = 0;
    std::uint64_t digest = 14695981039346656037ull;
    replay(profile, image, symbol, std::as_bytes(std::span(&packet, 1)), prefix, tile.threads,
           [&](const auto& upload) {
               upload(std::as_bytes(std::span(data.a)), a_base);
               upload(std::as_bytes(std::span(data.b)), b_base);
               upload_output(upload, data.c, c_base, storage);
               upload_output(upload, untouched, d_base, storage);
               fixture.upload_to(upload);
           }, [&](const auto& read) {
               for (std::size_t i = 0; i < expected.size(); ++i) {
                   const auto actual = read_output(read, d_base + i * sizeof(std::uint16_t), storage);
                   const auto want = rounded_output(expected[i], storage);
                   if (actual != want) {
                       if (!remove_xcc && !(remove_activation && expected[i] != k0_bench::unwritten))
                           throw std::runtime_error("gfx942 HHS replay mismatch at D slot " + std::to_string(i) +
                               ", expected " + std::to_string(want) + ", observed " + std::to_string(actual));
                       ++mismatches;
                   }
                   digest = (digest ^ encode_narrow(actual, storage)) * 1099511628211ull;
               }
           }, ROCJITSU_CODE_TARGET_GFX942);
    if (remove_activation || remove_xcc) {
        if (!mismatches)
            throw std::runtime_error("the selected HHS negative control escaped the oracle");
        std::cout << check << " detected on " << mismatches << " output slots\n";
        return;
    }
    const auto cells = prefix * tile.rows * tile.columns;
    std::cout << check << " replay matched " << cells << " CPU values and preserved "
              << expected.size() - cells << " D slots, digest " << digest << "\n";
}

enum class grouped_case {
    gemm, wrong_second_a, mixed_epilogues, wrong_second_bias, wrong_packed_stride,
    unsupported_split, unsupported_ordinary, null_device_alpha, zero_device_alpha
};

struct grouped_mapping {
    unsigned prefix;
    int block;
    workgroup_mapping stripe;
};

struct grouped_replay_options {
    grouped_case mode = grouped_case::gemm;
    std::mt19937* fractional_rng = nullptr;
    bool high_addresses = false;
    bool print_summary = true;
    std::optional<grouped_mapping> mapping = std::nullopt;
    bool collect_metrics = false;
    std::array<unsigned, 2> tile = k1_bench::config.macro_tile;
    rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250;
    operand_layout operands{};
    matrix_storage output = matrix_storage::f32;
    bool bf16_inputs = false;
    std::uint32_t workgroup_word = 0;
    bool verify_record_workspace = false;
    k1_bench::operand_slack operand_padding{};
    bool verify_output_bytes = false;
    bool poison_compact_optional = true;
    k1_bench::argument_packet packet = k1_bench::argument_packet::full;
    matrix_storage narrow_bias = matrix_storage::f16;
    std::uint32_t stagger_word = 0;
    bool preserve_workgroup_word = false;
    std::optional<unsigned> threads;
    bool device_scalar_alpha = false;
    unsigned matrix_extent = 16;
    std::optional<bool> expect_tensor_b = std::nullopt;
    unsigned tensor_panel_rows = 32;
    bool tensor_pair = false;
    bool tensor_double_bank = false;
    bool clipped_k_panel = false;
    bool clipped_spatial_panel = false;
    tensilelite::kernel::fragment_grid wave_fragments{};
    std::size_t matrix_allocation_bytes = 0;
    bool expect_no_memory = false;
    bool shift_output_base = false;
    bool check_row0_output = false;
    bool keep_zero_device_operands = false;
};

struct grouped_counts { std::size_t cells, padding; };

grouped_counts check_grouped(const char* profile, const char* image, const char* symbol,
                   std::span<const k0_bench::workload> workloads, k1_bench::route route,
                   grouped_replay_options options = {})
{
    const std::uint64_t address_offset = options.high_addresses ? 0x100000000 : 0;
    const auto record_base = 0x900000 + address_offset;
    const bool large_allocations = options.matrix_extent == 32 || options.wave_fragments.columns > 1;
    const std::size_t regular_allocation = large_allocations ? 0x40000 : 0x20000;
    const std::size_t allocation_size = options.matrix_allocation_bytes ? options.matrix_allocation_bytes : regular_allocation;
    const std::size_t record_stride = allocation_size * 8;
    const auto address = [&](std::size_t record, unsigned matrix) {
        const auto& workload = workloads[record];
        const auto shift = matrix == 0 ? workload.shift_a : matrix == 1 ? workload.shift_b : 0;
        const auto shift_output = options.shift_output_base && ((record == 0 && matrix == 2) || (record == 1 && matrix == 3));
        return address_offset + 0x1000000 + record * record_stride + matrix * allocation_size
            + shift * sizeof(std::uint16_t) + (shift_output ? sizeof(float) : 0);
    };
    const auto mode = options.mode;
    const bool wrong_second_a = mode == grouped_case::wrong_second_a;
    const bool wrong_second_bias = mode == grouped_case::wrong_second_bias;
    const bool null_device_alpha = mode == grouped_case::null_device_alpha;
    const bool mixed_epilogues = mode == grouped_case::mixed_epilogues || wrong_second_bias;
    constexpr auto& activations = k1_bench::grouped_activations;
    std::vector<epilogue_fixture> outputs;
    std::vector<k0_bench::problem> data;
    std::vector<k0_bench::launch_args> inputs;
    for (const auto& workload : workloads) {
        const auto i = data.size();
        if (options.fractional_rng)
            data.push_back(fractional_problem(workload, *options.fractional_rng));
        else
            data.emplace_back(workload);
        pack_operands(data.back(), workload, options.operands);
        if (options.bf16_inputs)
            encode_bf16_inputs(data.back());
        auto packet = data.back().args;
        const bool reads_operands = packet.k &&
            (packet.alpha != 0 || (options.device_scalar_alpha && options.keep_zero_device_operands));
        packet.a = reads_operands ? address(i, 0) : 0;
        packet.b = reads_operands ? address(i, 1) : 0;
        packet.c = packet.beta != 0 ? address(i, 2) : 0;
        packet.d = address(i, 3);
        if (wrong_second_a && i == 1)
            packet.a += sizeof(std::uint16_t);
        if (mixed_epilogues) {
            const auto bias_format = i % 2 != 0 ? options.narrow_bias : matrix_storage::f32;
            outputs.emplace_back(data.back(), activations[i % activations.size()], bias_format,
                                 address(i, 4), address(i, 5), i);
            auto options = outputs.back().args;
            if (wrong_second_bias && i == 1)
                options.bias = 0;
            k0_bench::store_epilogue(packet, options);
        }
        if (options.poison_compact_optional && options.packet == k1_bench::argument_packet::compact &&
            route == k1_bench::route::external) {
            // A compact kernel must ignore optional pointers in the unchanged external record.
            auto unused_output = k0_bench::read_epilogue(packet);
            unused_output.scale = address(i, 4);
            unused_output.bias = address(i, 5);
            k0_bench::store_epilogue(packet, unused_output);
        }
        if (options.device_scalar_alpha) {
            auto arguments = k0_bench::read_epilogue(packet);
            arguments.scale = null_device_alpha ? 0 : address(i, 4);
            k0_bench::store_epilogue(packet, arguments);
            packet.alpha = 55.0f;
        }
        inputs.push_back(packet);
    }
    const auto record_packet = mode == grouped_case::wrong_packed_stride
        ? k1_bench::argument_packet::full : options.packet;
    const k1_bench::grouped_launch grouped(inputs, route, options.tile, record_packet);
    constexpr std::size_t record_guard_words = 4;
    constexpr std::size_t record_guard_bytes = record_guard_words * sizeof(std::uint32_t);
    const auto workspace_address = record_base - record_guard_bytes;
    std::vector<std::uint32_t> guarded_records;
    if (options.verify_record_workspace) {
        const auto payload_words = (grouped.records.size() + sizeof(std::uint32_t) - 1) / sizeof(std::uint32_t);
        guarded_records.assign(payload_words + 2 * record_guard_words, 0x51a732e9u);
        auto payload = std::as_writable_bytes(std::span(guarded_records)).subspan(record_guard_bytes);
        std::ranges::copy(grouped.records, payload.begin());
    }
    auto packet = grouped.arguments(record_base);
    const bool unsupported_split = mode == grouped_case::unsupported_split;
    const bool unsupported_ordinary = mode == grouped_case::unsupported_ordinary;
    if (unsupported_split)
        packet.gsu = 2;
    k0_bench::launch_args ordinary_packet{};
    if (unsupported_ordinary) {
        if (inputs.size() != 1 || options.packet != k1_bench::argument_packet::full)
            throw std::invalid_argument("an ordinary-route guard requires one full packet");
        ordinary_packet = inputs.front();
        ordinary_packet.groups = grouped.groups;
        ordinary_packet.wgm = options.workgroup_word;
    }
    packet.mapping = options.workgroup_word;
    packet.gsu |= options.stagger_word << 16;
    if (options.device_scalar_alpha)
        packet.gsu |= 1u << 11;
    auto physical_groups = grouped.groups;
    std::vector<std::vector<bool>> active_tiles;
    if (options.mapping) {
        const auto [prefix, block, stripe] = *options.mapping;
        physical_groups = prefix;
        if (!options.preserve_workgroup_word)
            packet.mapping = static_cast<std::uint16_t>(block) | (stripe.xcc << 16) | (stripe.chunk << 22);
        const auto order = interleaved_groups(grouped.groups, stripe.xcc, stripe.chunk);
        std::vector<bool> active_groups(grouped.groups, false);
        for (unsigned i = 0; i < prefix; ++i)
            active_groups[order[i]] = true;
        unsigned record_start = 0;
        for (const auto& input : inputs) {
            const auto tile = options.tile;
            const auto rows = (input.m + tile[0] - 1) / tile[0];
            const auto columns = (input.n + tile[1] - 1) / tile[1];
            const auto mapped = mapped_tiles(rows, columns, block);
            auto& active = active_tiles.emplace_back(rows * columns * input.batches, false);
            for (unsigned batch = 0; batch < input.batches; ++batch) {
                const auto batch_start = batch * rows * columns;
                for (unsigned group = 0; group < mapped.size(); ++group)
                    active[batch_start + mapped[group]] = active_groups[record_start + batch_start + group];
            }
            record_start += active.size();
        }
    }
    std::size_t cells = 0;
    std::size_t padding = 0;
    bool second_record_failed = false;
    const bool wave32 = options.target == ROCJITSU_CODE_TARGET_GFX1250 ||
        options.target == ROCJITSU_CODE_TARGET_GFX1100 || options.target == ROCJITSU_CODE_TARGET_GFX1200 ||
        options.target == ROCJITSU_CODE_TARGET_GFX1201;
    const auto waves = (options.tile[0] / (options.matrix_extent * options.wave_fragments.rows)) *
                       (options.tile[1] / (options.matrix_extent * options.wave_fragments.columns));
    const auto threads = wave32 ? k1_bench::config.max_workgroup_size / 2
                                : k1_bench::config.max_workgroup_size * waves;
    const auto launch_bytes = k1_bench::packet_bytes(options.packet);
    const auto kernarg = unsupported_ordinary ? std::as_bytes(std::span(&ordinary_packet, 1)).first(launch_bytes)
                                              : std::as_bytes(std::span(&packet, 1)).first(launch_bytes);
    tensor_panels tensor;
    tensor.rows = options.tensor_panel_rows;
    tensor.tile = options.tile;
    tensor.fragments = options.wave_fragments;
    tensor.pair = options.tensor_pair;
    tensor.double_bank = options.tensor_double_bank;
    tensor.a_contiguous_m = options.operands.a == contiguous_axis::free;
    tensor.b_contiguous_k = options.operands.b == contiguous_axis::reduction;
    if (options.check_row0_output) {
        if (inputs.size() != 1 || inputs.front().batches != 1 || options.output != matrix_storage::f32)
            throw std::invalid_argument("row0 output width check requires one FP32 record");
        const auto& input = inputs.front();
        const auto make_matrix = [&](std::uint64_t base, unsigned pitch) {
            return row0_output_capture::matrix{base, pitch, std::vector<unsigned char>(input.m * input.n)};
        };
        tensor.output = row0_output_capture{input.m, input.n,
            {make_matrix(input.c, input.stride_c), make_matrix(input.d, input.stride_d)},
            !(input.c % 16 || input.d % 16 || input.stride_c % 4 || input.stride_d % 4)};
    }
    std::size_t expected_panels = 0;
    std::size_t expected_overlap = 0;
    std::array<std::size_t, 8> expected_slices{};
    if (options.expect_tensor_b.value_or(false)) {
        const auto add_panel = [&](std::uint64_t address, unsigned stride, unsigned width, unsigned height,
                                   unsigned valid_width = 0, unsigned valid_height = 0) {
            valid_width = valid_width ? valid_width : width;
            valid_height = valid_height ? valid_height : height;
            tensor.expect(address, stride, width, height, valid_width, valid_height);
        };
        for (const auto& input : inputs) {
            const auto full_depth = tensor.large_tile() ? tensor.rows : 256u;
            if (!input.b || input.stride_b % 8 || (!options.clipped_k_panel && input.k % full_depth))
                continue;
            for (unsigned batch = 0; batch < input.batches; ++batch) {
                const auto a = input.a + 2ull * batch * input.batch_a;
                const auto b = input.b + 2ull * batch * input.batch_b;
                if (b % 16 || (tensor.pair && (a % 16 || input.stride_a % 8)))
                    continue;
                for (unsigned m = 0; m < input.m; m += tensor.tile[0])
                    for (unsigned n = 0; n < input.n; n += tensor.tile[1])
                        for (unsigned k = 0; k < input.k; k += tensor.rows) {
                            const auto valid_m = std::min(input.m - m, tensor.tile[0]);
                            const auto valid_n = std::min(input.n - n, tensor.tile[1]);
                            if (!options.clipped_spatial_panel && (valid_m != tensor.tile[0] || valid_n != tensor.tile[1]))
                                continue;
                            const auto valid_k = std::min(input.k - k, tensor.rows);
                            for (unsigned slice = 0; slice * 32 < valid_k; ++slice)
                                ++expected_slices[slice];
                            if (tensor.b_contiguous_k) {
                                const auto origin_b = b + 2ull * (std::uint64_t{n} * input.stride_b + k);
                                add_panel(origin_b, input.stride_b, tensor.rows, tensor.tile[1], valid_k, valid_n);
                            } else {
                                const auto origin_b = b + 2ull * (std::uint64_t{k} * input.stride_b + n);
                                add_panel(origin_b, input.stride_b, tensor.tile[1], tensor.rows, valid_n, valid_k);
                            }
                            if (tensor.pair) {
                                if (tensor.a_contiguous_m) {
                                    const auto origin_a = a + 2ull * (std::uint64_t{k} * input.stride_a + m);
                                    add_panel(origin_a, input.stride_a, tensor.tile[0], tensor.rows, valid_m, valid_k);
                                } else {
                                    const auto origin_a = a + 2ull * (std::uint64_t{m} * input.stride_a + k);
                                    add_panel(origin_a, input.stride_a, tensor.rows, tensor.tile[0], valid_k, valid_m);
                                }
                            }
                            ++expected_panels;
                            if (options.tensor_double_bank && k != 0)
                                ++expected_overlap;
                        }
            }
        }
    }
    replay(profile, image, symbol, kernarg, physical_groups,
           options.threads.value_or(threads), [&](const auto& upload) {
        if (guarded_records.empty())
            upload(std::span(grouped.records), record_base);
        else
            upload(std::as_bytes(std::span(guarded_records)), workspace_address);
        for (std::size_t i = 0; i < workloads.size(); ++i) {
            const auto put = [&](const auto& buffer, unsigned matrix) {
                const auto bytes = std::as_bytes(std::span(buffer));
                if (bytes.size() > allocation_size)
                    throw std::runtime_error("grouped fixture exceeds matrix allocation");
                const auto base = address(i, matrix);
                const auto [prefix, suffix] = options.operand_padding;
                if (prefix || suffix) {
                    // Keep the writer's edge reads within the same allocation.
                    std::vector<std::byte> padded(prefix + bytes.size() + suffix);
                    std::ranges::copy(bytes, padded.begin() + prefix);
                    upload(std::span(padded), base - prefix);
                } else {
                    upload(bytes, base);
                }
            };
            put(data[i].a, 0);
            put(data[i].b, 1);
            if (options.device_scalar_alpha && !null_device_alpha) {
                const std::array<float, 3> scalars{data[i].args.alpha, 37.0f, -14.0f};
                put(scalars, 4);
            }
            const auto put_output = [&](std::span<const float> values, unsigned matrix) {
                if (values.size() * storage_bytes(options.output) > allocation_size)
                    throw std::runtime_error("grouped output fixture exceeds matrix allocation");
                upload_output(upload, values, address(i, matrix), options.output);
            };
            put_output(data[i].c, 2);
            const std::vector<float> pristine(data[i].expected.size(), k0_bench::unwritten);
            put_output(pristine, 3);
            if (options.verify_output_bytes) {
                const auto guard = std::as_bytes(std::span(k1_bench::catalog_d_guard));
                const auto end = address(i, 3) + pristine.size() * storage_bytes(options.output);
                upload(guard, address(i, 3) - guard.size());
                upload(guard, end);
            }
            if (mixed_epilogues)
                outputs[i].upload_to(upload);
        }
    }, [&](const auto& read) {
        for (std::size_t i = 0; i < guarded_records.size(); ++i)
            if (std::bit_cast<std::uint32_t>(read(workspace_address + i * sizeof(std::uint32_t))) != guarded_records[i])
                throw std::runtime_error("grouped argument workspace changed at word " + std::to_string(i));
        for (std::size_t i = 0; i < workloads.size(); ++i) {
            if (options.verify_output_bytes) {
                const auto& guard = k1_bench::catalog_d_guard;
                const auto begin = address(i, 3) - k1_bench::catalog_d_guard_bytes;
                const auto end = address(i, 3) + data[i].expected.size() * storage_bytes(options.output);
                for (std::size_t word = 0; word < guard.size(); ++word)
                    if (std::bit_cast<std::uint32_t>(read(begin + word * sizeof(guard[0]))) != guard[word]
                        || std::bit_cast<std::uint32_t>(read(end + word * sizeof(guard[0]))) != guard[word])
                        throw std::runtime_error("K1 D allocation guard changed");
            }
            const bool exact_half = options.verify_output_bytes && options.output == matrix_storage::f16;
            for (std::size_t slot = 0; slot < data[i].expected.size(); ++slot) {
                float expected = mixed_epilogues ? outputs[i].expected[slot] : data[i].expected[slot];
                if (unsupported_split || unsupported_ordinary || null_device_alpha)
                    expected = k0_bench::unwritten;
                // Null operands and C make both products absent, including C's sign.
                if (mode == grouped_case::zero_device_alpha && expected != k0_bench::unwritten)
                    expected = 0.0f;
                if (options.mapping && expected != k0_bench::unwritten) {
                    const auto tile = options.tile;
                    const auto& input = inputs[i];
                    const auto rows = (input.m + tile[0] - 1) / tile[0];
                    const auto columns = (input.n + tile[1] - 1) / tile[1];
                    const auto batch = slot / input.batch_d;
                    const auto cell = slot % input.batch_d;
                    const auto row = cell % input.stride_d;
                    const auto column = cell / input.stride_d;
                    const auto group = (batch * columns + column / tile[1]) * rows + row / tile[0];
                    if (!active_tiles[i][group])
                        expected = k0_bench::unwritten;
                }
                const auto slot_address = address(i, 3) + slot * storage_bytes(options.output);
                const auto half_bits = exact_half ? read_narrow_output_bits(read, slot_address) : std::uint16_t{0};
                const float observed = exact_half ? decode_narrow(half_bits, options.output)
                                                  : read_output(read, slot_address, options.output);
                const bool is_padding = expected == k0_bench::unwritten;
                expected = rounded_output(expected, options.output);
                const bool differs = exact_half ? half_bits != encode_narrow(expected, options.output)
                    : options.verify_output_bytes
                    ? std::bit_cast<std::uint32_t>(observed) != std::bit_cast<std::uint32_t>(expected)
                    : observed != expected;
                if (differs) {
                    if ((!wrong_second_a && !wrong_second_bias) || i != 1 || is_padding)
                        throw std::runtime_error(std::string(workloads[i].name) +
                            " grouped GEMM or padding mismatch at record " + std::to_string(i) +
                            ", slot " + std::to_string(slot) + ": expected " +
                            std::to_string(expected) + ", observed " + std::to_string(observed));
                    second_record_failed = true;
                }
                is_padding ? ++padding : ++cells;
            }
        }
    }, options.target, options.collect_metrics, options.expect_tensor_b ? &tensor : nullptr,
       options.expect_no_memory);
    if (tensor.output) {
        const auto& [c, d] = tensor.output->operands;
        if (!tensor.valid || !std::ranges::all_of(c.seen, [](auto value) { return value == 1; })
            || !std::ranges::all_of(d.seen, [](auto value) { return value == 1; }))
            throw std::runtime_error("row0 C/D requests did not cover every FP32 cell at its required width");
        std::cout << "Verified C " << c.widths[1] << " vector / " << c.widths[0] << " scalar, D "
                  << d.widths[1] << " vector / " << d.widths[0] << " scalar FP32 cells\n";
    }
    if (options.expect_tensor_b) {
        if (tensor.large_tile()) {
            check_large_tensor_slices(tensor, expected_slices);
            std::cout << "Tensor DMA checked separate " << 2 * tensor.plane_elements(true)
                      << "-byte A and " << 2 * tensor.plane_elements(false) << "-byte B LDS planes"
                      << " with " << tensor.fragments.rows << 'x' << tensor.fragments.columns
                      << " fragments per wave\n";
        }
        if (!tensor.large_tile() && tensor.rows == 256 && !tensor.a_contiguous_m && !tensor.b_contiguous_k) {
            for (unsigned slice = 0; slice < expected_slices.size(); ++slice)
                if (tensor.slice_reads[slice] != 8 * expected_slices[slice])
                    throw std::runtime_error("each active B slice must supply two transposed reads per wave");
        }
        const auto expected_a_panels = tensor.pair ? expected_panels : 0;
        if (tensor.b_contiguous_k && !tensor.large_tile()) {
            for (unsigned slice = 0; slice < expected_slices.size(); ++slice) {
                const auto expected = 4 * expected_slices[slice];
                if (tensor.b_k_slice_reads[slice] != std::array{expected, expected})
                    throw std::runtime_error("each active K-contiguous B slice must supply both K fragments to every wave");
            }
        }
        if (tensor.pair && !tensor.large_tile()) {
            for (unsigned slice = 0; slice < expected_slices.size(); ++slice) {
                const auto expected = 4 * expected_slices[slice];
                if (tensor.a_slice_reads[slice] != std::array{expected, expected})
                    throw std::runtime_error("each active A slice must supply both K fragments to every wave");
            }
        }
        if (tensor.pair && !tensor.large_tile() && tensor.a_contiguous_m && !tensor.b_contiguous_k) {
            for (unsigned slice = 0; slice < expected_slices.size(); ++slice) {
                const auto expected = 4 * expected_slices[slice];
                if (tensor.b_transposed_slice_reads[slice] != std::array{expected, expected})
                    throw std::runtime_error("each active N-contiguous B slice must supply both K fragments to every wave");
            }
        }
        const auto total = expected_panels + expected_a_panels;
        if (!tensor.valid || tensor.issues != total || tensor.reads != total ||
            tensor.b_issues != expected_panels || tensor.a_issues != expected_a_panels
            || !std::ranges::all_of(tensor.expected, [](const auto& entry) { return entry.second.remaining == 0; }))
            throw std::runtime_error("wrong tensor panel footprint or publication count, expected " +
                std::to_string(total) + ", issued " + std::to_string(tensor.issues) +
                ", read " + std::to_string(tensor.reads) + ", valid=" + std::to_string(tensor.valid));
        std::cout << "Tensor DMA checked " << expected_panels << " exact B footprints";
        if (tensor.pair)
            std::cout << " and " << expected_a_panels << " exact A footprints";
        std::cout << " and compact LDS publications\n";
        if (options.clipped_k_panel)
            std::cout << tensor.clipped << " clipped panels across A/B issued " << tensor.global_elements
                      << " total in-range FP16 element reads and "
                      << (tensor.a_issues * tensor.plane_elements(true) + tensor.b_issues * tensor.plane_elements(false)
                          - tensor.global_elements)
                      << " zero-filled slots without global reads\n";
        if (tensor.double_bank) {
            std::size_t overlapping = 0;
            for (const auto& [_, schedule] : tensor.schedule) {
                if (schedule.issued != schedule.waited * 2)
                    throw std::runtime_error("a tensor bank was still in flight at retirement");
                if (schedule.waited != 0) {
                    if (!std::ranges::all_of(schedule.wave_publications, [&](auto n) { return n == schedule.waited; }))
                        throw std::runtime_error("a wave missed a tensor bank publication");
                    overlapping += schedule.waited - 1;
                }
            }
            if (overlapping != expected_overlap)
                throw std::runtime_error("wrong number of overlapped tensor bank publications");
            std::cout << overlapping << " ahead A+B pairs span eight producer WMMA instructions each\n";
        }
    }
    if (wrong_second_a || wrong_second_bias) {
        const char* mutated = wrong_second_a ? "shifted K1 A address" : "missing K1 bias";
        if (!second_record_failed)
            throw std::runtime_error(std::string(mutated) + " did not fail the second record");
        std::cout << mutated << " rejected in the second record only\n";
        return {cells, padding};
    }
    if (null_device_alpha) {
        std::cout << "null K1 device alpha preserved " << padding << " D slots and allocation guards\n";
        return {cells, padding};
    }
    if (unsupported_ordinary) {
        std::cout << "ordinary K1 launch preserved " << padding << " D slots and allocation guards\n";
        return {cells, padding};
    }
    if (options.print_summary)
        std::cout << (route == k1_bench::route::packed ? "packed" : "external") << " K1, "
                  << workloads.size() << (mixed_epilogues ? " mixed-epilogue records matched " : " records matched ")
                  << cells << " CPU GEMM values and preserved " << padding << " padding slots\n";
    return {cells, padding};
}

void check_gfx90a_grouped_launches(const char* profile, const char* image, const char* symbol,
                                   std::span<const k0_bench::workload> workloads,
                                   grouped_replay_options options, bool m_multiple_of_eight) {
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        check_grouped(profile, image, symbol, workloads, route, options);
        auto prefix = options;
        prefix.mapping = grouped_mapping{7, 8, {1, 0}};
        check_grouped(profile, image, symbol, workloads, route, prefix);
        auto fault = options;
        fault.mode = grouped_case::wrong_second_a;
        auto shifted_a_controls = std::array{k1_bench::sparse_workloads[31], k1_bench::sparse_workloads[63]};
        if (m_multiple_of_eight)
            shifted_a_controls[1].m = 24;
        check_grouped(profile, image, symbol, shifted_a_controls, route, fault);
        if (options.packet == k1_bench::argument_packet::full) {
            fault.mode = grouped_case::wrong_second_bias;
            check_grouped(profile, image, symbol, workloads.first(2), route, fault);
        }
    }
}

void check_grouped_bundle_fixtures(const char* profile, const char* image, const char* symbol,
                                   std::array<unsigned, 2> tile, rj_code_target_id_t target,
                                   operand_layout layout = {}, replay_precision precision = {})
{
    constexpr auto& sparse = k1_bench::sparse_workloads;
    const std::array controls{sparse[31], sparse[63]};
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        for (auto fixture : {std::span<const k0_bench::workload>(k1_bench::workloads),
                             std::span<const k0_bench::workload>(k1_bench::aligned_workloads),
                             std::span<const k0_bench::workload>(k1_bench::skewed_workloads),
                             std::span<const k0_bench::workload>(k1_bench::late_workloads)})
            check_grouped(profile, image, symbol, fixture, route,
                          {.high_addresses = true, .collect_metrics = true, .tile = tile, .target = target, .operands = layout,
                           .output = precision.output, .bf16_inputs = precision.bf16_inputs});
        std::mt19937 random(6121);
        check_grouped(profile, image, symbol, sparse, route,
                      {.mode = grouped_case::mixed_epilogues, .fractional_rng = &random,
                       .high_addresses = true, .collect_metrics = true, .tile = tile, .target = target, .operands = layout,
                           .output = precision.output, .bf16_inputs = precision.bf16_inputs});
        check_grouped(profile, image, symbol, sparse, route,
                      {.mode = grouped_case::mixed_epilogues, .fractional_rng = &random,
                       .high_addresses = true, .mapping = grouped_mapping{3, -3, {4, 8}},
                       .collect_metrics = true, .tile = tile, .target = target, .operands = layout,
                           .output = precision.output, .bf16_inputs = precision.bf16_inputs});
        check_grouped(profile, image, symbol, controls, route,
                      {.mode = grouped_case::wrong_second_a, .fractional_rng = &random,
                       .high_addresses = true, .collect_metrics = true, .tile = tile, .target = target, .operands = layout,
                           .output = precision.output, .bf16_inputs = precision.bf16_inputs});
        check_grouped(profile, image, symbol, controls, route,
                      {.mode = grouped_case::wrong_second_bias, .fractional_rng = &random,
                       .high_addresses = true, .collect_metrics = true, .tile = tile, .target = target, .operands = layout,
                           .output = precision.output, .bf16_inputs = precision.bf16_inputs});
    }
}

void check_compact_k1(const char* profile, const char* image, const char* symbol,
                      matrix_storage cd, operand_layout layout, rj_code_target_id_t target,
                      std::array<unsigned, 2> tile)
{
    grouped_replay_options options{.high_addresses = true, .tile = tile, .target = target,
        .operands = layout, .output = cd, .verify_record_workspace = true,
        .packet = k1_bench::argument_packet::compact};
    constexpr auto& sparse = k1_bench::sparse_workloads;
    const std::array control{sparse[31], sparse[63]};
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        for (auto fixture : k1_bench::compact_device_cases)
            check_grouped(profile, image, symbol, fixture, route, options);
        auto mapped = options;
        mapped.mapping = target == ROCJITSU_CODE_TARGET_GFX942
            ? grouped_mapping{7, 1, {1, 0}} : grouped_mapping{7, 8, {1, 110}};
        check_grouped(profile, image, symbol, k1_bench::skewed_workloads, route, mapped);
        auto shifted = options;
        shifted.mode = grouped_case::wrong_second_a;
        check_grouped(profile, image, symbol, control, route, shifted);
    }
    auto wrong_stride = options;
    wrong_stride.mode = grouped_case::wrong_packed_stride;
    try {
        check_grouped(profile, image, symbol, control, k1_bench::route::packed, wrong_stride);
    } catch (const std::runtime_error& error) {
        const std::string_view reason(error.what());
        if (reason.find("grouped GEMM or padding mismatch") == reason.npos &&
            reason.find("outside uploaded buffers") == reason.npos)
            throw;
        std::cout << "124-byte records failed the 88-byte packed launch check\n";
        return;
    }
    throw std::runtime_error("124-byte records unexpectedly passed the 88-byte packed launch check");
}

void check_compact_device(const char* profile, const char* image, const char* symbol,
                                const k1_bench::catalog_profile& selection, bool writer = false)
{
    const bool gfx942 = selection.architecture == tensilelite::kernel::target::gfx942;
    const grouped_replay_options options{
        .high_addresses = true, .tile = selection.tile,
        .target = gfx942 ? ROCJITSU_CODE_TARGET_GFX942 : ROCJITSU_CODE_TARGET_GFX90A,
        .operands = selection.operands,
        .output = selection.half_cd ? matrix_storage::f16 : matrix_storage::f32,
        .workgroup_word = selection.workgroup_word(gfx942 ? k1_bench::gfx942_mi300x_compute_units : 0),
        .verify_record_workspace = true,
        .operand_padding = writer ? selection.writer_slack : k1_bench::operand_slack{},
        .verify_output_bytes = true, .poison_compact_optional = false,
        .packet = selection.packet,
    };
    for (const auto route : {k1_bench::route::packed, k1_bench::route::external})
        for (const auto workloads : selection.cases)
            check_grouped(profile, image, symbol, workloads, route, options);
}

void check_gfx90a_free64(const char* profile, const char* image, const char* symbol,
                         k1_bench::catalog_profile selection, bool writer)
{
    const grouped_replay_options options{
        .mode = grouped_case::mixed_epilogues, .high_addresses = true,
        .tile = k1_bench::catalog_tile, .target = ROCJITSU_CODE_TARGET_GFX90A,
        .operands = selection.operands,
        .output = selection.half_cd ? matrix_storage::f16 : matrix_storage::f32,
        .verify_record_workspace = true,
        .operand_padding = writer ? selection.writer_slack : k1_bench::operand_slack{},
        .verify_output_bytes = true,
    };
    constexpr std::array controls{k1_bench::skewed_workloads[0], k1_bench::skewed_workloads[1]};
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        for (auto workloads : k1_bench::free64_cases)
            check_grouped(profile, image, symbol, workloads, route, options);
        auto control = options;
        control.mode = grouped_case::wrong_second_a;
        check_grouped(profile, image, symbol, controls, route, control);
        control.mode = grouped_case::wrong_second_bias;
        check_grouped(profile, image, symbol, controls, route, control);
    }
}

void check_gfx942_k1_catalog(const char* profile, const char* image, const char* symbol,
                            unsigned depth, grouped_replay_options configuration, bool unsupported_split = false)
{
    const auto [tile_m, tile_n] = configuration.tile;
    const std::array boundaries{
        k0_bench::workload{"K-zero", tile_m + 1, tile_n + 1, 0, 2, 1, 1, 0, 0, -0.5f},
        k0_bench::workload{"K-before-block", 17, 15, depth - 1},
        k0_bench::workload{"K-one-block", tile_m, tile_n, depth},
        k0_bench::workload{"K-after-block-batched-edges", tile_m + 1, tile_n + 3, depth + 1, 2, 1, 1, 1, 0, -0.5f},
        k0_bench::workload{"K-before-two-blocks", tile_m + 3, tile_n + 1, 2 * depth - 1},
        k0_bench::workload{"K-two-blocks", tile_m, tile_n, 2 * depth},
        k0_bench::workload{"K-after-two-blocks", tile_m - 1, tile_n + 1, 2 * depth + 1, 2, 0, 1, 0, 1, 1},
        k0_bench::workload{"zero-alpha", tile_m + 1, tile_n - 1, 2 * depth + 1, 1, 0, 0, 0, 0, 1, 0},
    };
    configuration.high_addresses = true;
    configuration.target = ROCJITSU_CODE_TARGET_GFX942;
    if (!configuration.preserve_workgroup_word)
        configuration.workgroup_word = 1u | (1u << 16);
    configuration.verify_record_workspace = true;
    configuration.verify_output_bytes = true;

    constexpr std::array controls{k1_bench::sparse_workloads[31], k1_bench::sparse_workloads[63]};
    for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        auto options = configuration;
        if (unsupported_split) {
            options.mode = grouped_case::unsupported_split;
            check_grouped(profile, image, symbol, boundaries, route, options);
            continue;
        }
        check_grouped(profile, image, symbol, boundaries, route, options);
        check_grouped(profile, image, symbol, k1_bench::sparse_workloads, route, options);
        options.mode = grouped_case::mixed_epilogues;
        check_grouped(profile, image, symbol, boundaries, route, options);
        options.mapping = grouped_mapping{7, 1, {1, 0}};
        check_grouped(profile, image, symbol, k1_bench::skewed_workloads, route, options);
        options.mapping.reset();
        options.mode = grouped_case::wrong_second_a;
        check_grouped(profile, image, symbol, controls, route, options);
        options.mode = grouped_case::wrong_second_bias;
        check_grouped(profile, image, symbol, controls, route, options);
    }
}

void check_gfx942_k1_fragments(const char* profile, const char* image, const char* symbol,
                               std::array<unsigned, 2> tile, unsigned depth, matrix_storage storage,
                               operand_layout operands = {}) {
    constexpr auto mapping = 1u | (1u << 16) | (k1_bench::gfx942_mi300x_compute_units << 22);
    static_assert(mapping == 0x4c010001u);
    const bool bf16 = storage == matrix_storage::bf16;
    check_gfx942_k1_catalog(profile, image, symbol, depth,
        {.tile = tile, .operands = operands, .output = storage, .bf16_inputs = bf16,
         .workgroup_word = mapping, .narrow_bias = bf16 ? matrix_storage::bf16 : matrix_storage::f16,
         .preserve_workgroup_word = true, .threads = 256});
}

void check_gfx90a_k1_hhs_workspace(const char* profile, const char* image, const char* symbol)
{
    for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        for (const bool prefix : {false, true}) {
            std::mt19937 random(902);
            grouped_replay_options options{.mode = grouped_case::mixed_epilogues, .fractional_rng = &random,
                .high_addresses = true, .tile = {32, 32}, .target = ROCJITSU_CODE_TARGET_GFX90A,
                .operands = parse_operand_layout("b-k"), .output = matrix_storage::f16,
                .verify_record_workspace = true};
            if (prefix)
                options.mapping = grouped_mapping{7, 8, {1, 110}};
            check_grouped(profile, image, symbol, k1_bench::skewed_workloads, route, options);
            std::cout << (prefix ? "prefix" : "full") << " dispatch preserved "
                      << (route == k1_bench::route::packed ? "packed" : "external")
                      << " argument records and both workspace guards\n";
        }
    }
}

void check_grouped_prefetch_grid(const char* profile, const char* image, const char* symbol,
                                  bool all_tails, std::array<unsigned, 2> tile,
                                  rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250)
{
    constexpr unsigned reduction_sizes[]{0, 1, 15, 16, 17, 31, 32, 33, 63, 64, 65, 95, 96, 97,
        127, 128, 129, 159, 160, 161, 191, 192, 193, 224, 225, 257, 513};
    const auto [rows, columns] = tile;
    const unsigned shapes[][2]{{rows, columns}, {rows + 1, columns},
                                {rows, columns + 1}, {rows + 1, columns + 1},
                                {32, 32}, {33, 19}, {19, 33}, {31, 16}};
    struct storage_case { unsigned extra_a, extra_b, shift_a, shift_b; };
    constexpr storage_case storage[]{{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0},
                                     {0, 0, 1, 0}, {0, 0, 0, 1}};
    // Cover every remainder after zero through six full 32-element blocks.
    std::array<unsigned, 7 * 32> tail_sizes;
    std::iota(tail_sizes.begin(), tail_sizes.end(), 0);
    const auto sizes = all_tails ? std::span<const unsigned>(tail_sizes) : std::span<const unsigned>(reduction_sizes);
    const auto grid_shapes = all_tails ? std::span{shapes}.first(4) : std::span{shapes}.first(std::size(shapes));
    const auto layouts = all_tails ? std::span{storage}.first(3) : std::span{storage}.first(std::size(storage));
    const auto padding_for_alignment = [](unsigned size) { return ((size + 3) / 4 % 2) * 4; };
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        std::mt19937 random(1252);
        grouped_counts total{};
        std::size_t launches = 0;
        for (unsigned k : sizes)
            for (const auto& [m, n] : grid_shapes)
                for (const auto [extra_a, extra_b, shift_a, shift_b] : layouts) {
                    const auto name = "grouped-prefetch " + std::to_string(m) + "x" + std::to_string(n) +
                        "x" + std::to_string(k) + " stride+" + std::to_string(extra_a) + "/" +
                        std::to_string(extra_b) + " shift=" + std::to_string(shift_a) + "/" + std::to_string(shift_b);
                    std::array<k0_bench::workload, 4> group{{
                        {name, m, n, k, 2, padding_for_alignment(k) + extra_a,
                         padding_for_alignment(n) + extra_b, shift_a, shift_b, 1, -0.5f},
                        {"aligned-masked-tail", 16, 16, 225, 1, 4},
                        {"null-operands-alpha-zero", 17, 9, 96, 1, 0, 0, 0, 0, 1, 0},
                        {"guarded-edge", 8, 17, 3},
                    }};
                    std::rotate(group.begin(), group.begin() + launches % group.size(), group.end());
                    const auto result = check_grouped(profile, image, symbol, group, route,
                        {.mode = grouped_case::mixed_epilogues, .fractional_rng = &random,
                         .high_addresses = true, .print_summary = false, .tile = tile, .target = target});
                    total.cells += result.cells;
                    total.padding += result.padding;
                    ++launches;
                }
        std::cout << (route == k1_bench::route::packed ? "packed" : "external")
                  << (all_tails ? " K1 all-tail grid: " : " K1 prefetch grid: ")
                  << launches << " launches, " << total.cells << " CPU GEMM values and "
                  << total.padding << " padding slots matched above 4 GiB\n";
    }
}

void check_grouped_long_reduction(const char* profile, const char* image, const char* symbol,
                                  std::array<unsigned, 2> tile,
                                  rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250)
{
    const auto [rows, columns] = tile;
    const k0_bench::workload workloads[]{
        {"aligned-long-k", rows, columns, 2016},
        {"long-k-tail", 15, 12, 4097, 1, 0, 0, 0, 0, -0.5f},
        {"shifted-long-k-tail-a", 15, 11, 4097, 1, 0, 0, 1, 0, -0.5f},
        {"shifted-long-k-tail-b", 11, 12, 4097, 1, 0, 0, 0, 1, -0.5f},
        {"odd-stride-long-k-tail", 11, 11, 4097, 1, 1, 1, 0, 0, -0.5f},
    };
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        std::mt19937 random(1255);
        check_grouped(profile, image, symbol, workloads, route,
                      {.mode = grouped_case::mixed_epilogues, .fractional_rng = &random,
                       .high_addresses = true, .tile = tile, .target = target});
    }
}

void check_grouped_record_boundaries(const char* profile, const char* image, const char* symbol,
                                  std::array<unsigned, 2> tile,
                                  rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250)
{
    constexpr unsigned record_counts[]{1, 2, 3, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128, 129};
    constexpr k0_bench::workload pattern[]{
        {"empty-m", 0, 17, 32},
        {"aligned-group", 16, 16, 96},
        {"empty-n", 17, 0, 33},
        {"multi-tile-edge", 17, 33, 65, 2, 0, 1, 0, 0, 1},
        {"aligned-full-and-tail", 16, 16, 97, 1, 4},
        {"null-operands-k-zero", 11, 9, 0, 1, 0, 0, 0, 0, 2},
    };
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        std::mt19937 random(1253);
        grouped_counts total{};
        for (unsigned count : record_counts) {
            std::vector<k0_bench::workload> records;
            for (unsigned i = 0; i < count; ++i)
                records.push_back(pattern[i % std::size(pattern)]);
            if (count == 1)
                records.front() = pattern[1];
            const auto result = check_grouped(profile, image, symbol, records, route,
                {.mode = grouped_case::mixed_epilogues, .fractional_rng = &random,
                         .high_addresses = true, .print_summary = false, .tile = tile, .target = target});
            total.cells += result.cells;
            total.padding += result.padding;
        }
        std::cout << (route == k1_bench::route::packed ? "packed" : "external") << " K1 record boundaries: "
                  << std::size(record_counts) << " launches, " << total.cells << " CPU GEMM values and "
                  << total.padding << " padding slots matched with up to 129 records\n";
    }
}

void check_grouped_mapping(const char* profile, const char* image, const char* symbol,
                                  std::array<unsigned, 2> tile,
                                  rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250)
{
    constexpr k0_bench::workload records[]{
        {"empty-first", 0, 17, 32},
        {"aligned-rectangle", 48, 32, 96},
        {"empty-between", 17, 0, 64},
        {"batched-edge-rectangle", 17, 33, 65, 2, 0, 1, 0, 0, 1},
        {"partial-k-beta", 19, 31, 97, 1, 4, 0, 0, 0, 2},
    };
    unsigned groups = 0;
    for (const auto& record : records)
        groups += k1_bench::workgroups(k0_bench::problem(record).args, tile);
    constexpr workgroup_mapping stripes[]{{1, 0}, {2, 0}, {4, 0}, {2, 4}, {4, 8}};
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        unsigned launches = 0;
        for (int block : {-3, -2, 0, 2, 3})
            for (auto stripe : stripes)
                for (unsigned prefix = 1; prefix <= groups; ++prefix) {
                    check_grouped(profile, image, symbol, records, route,
                        {.mode = grouped_case::mixed_epilogues, .high_addresses = true, .print_summary = false,
                         .mapping = grouped_mapping{prefix, block, stripe}, .tile = tile, .target = target});
                    ++launches;
                }
        std::cout << (route == k1_bench::route::packed ? "packed" : "external") << " K1 partial mapping: "
                  << launches << " launches wrote exactly the expected output tiles\n";
    }
}

void check_late_grouped_mapping(const char* profile, const char* image, const char* symbol,
                                  std::array<unsigned, 2> tile,
                                  rj_code_target_id_t target = ROCJITSU_CODE_TARGET_GFX1250)
{
    constexpr k0_bench::workload pattern[]{
        {"empty-late-record", 0, 15, 31},
        {"prefetched-late-record", 16, 16, 96},
        {"edge-late-record", 17, 19, 33, 2, 0, 0, 0, 0, 1},
        {"zero-k-late-record", 9, 17, 0, 1, 0, 0, 0, 0, 2},
    };
    std::array<unsigned, std::size(pattern)> groups_per_record{};
    for (std::size_t i = 0; i < std::size(pattern); ++i)
        groups_per_record[i] = k1_bench::workgroups(k0_bench::problem(pattern[i]).args, tile);
    for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        unsigned launches = 0;
        for (unsigned count : {17u, 33u, 65u, 129u}) {
            std::vector<k0_bench::workload> records;
            std::vector<unsigned> offsets{0};
            for (unsigned i = 0; i < count; ++i) {
                const auto fixture = i % std::size(pattern);
                records.push_back(pattern[fixture]);
                offsets.push_back(offsets.back() + groups_per_record[fixture]);
            }
            // Check just before, at and after records near a binary-search boundary.
            std::vector<unsigned> prefixes{offsets.back()};
            for (unsigned i : {2u, count / 2 - 1, count / 2, count - 2, count - 1})
                for (auto prefix : {offsets[i] - 1, offsets[i], offsets[i] + 1})
                    if (prefix > 0 && prefix <= offsets.back())
                        prefixes.push_back(prefix);
            std::ranges::sort(prefixes);
            prefixes.erase(std::ranges::unique(prefixes).begin(), prefixes.end());
            for (unsigned prefix : prefixes) {
                for (const auto mapping : {grouped_mapping{prefix, 0, {1, 0}},
                                           grouped_mapping{prefix, -3, {4, 8}}}) {
                    check_grouped(profile, image, symbol, records, route,
                        {.mode = grouped_case::mixed_epilogues, .high_addresses = true,
                         .print_summary = false, .mapping = mapping, .tile = tile, .target = target});
                    ++launches;
                }
            }
        }
        std::cout << (route == k1_bench::route::packed ? "packed" : "external") << " K1 late mapping: "
                  << launches << " launches wrote exactly the expected tiles with up to 129 records\n";
    }
}

constexpr std::array<unsigned, 2> row26_workspace_coordinates(unsigned slot)
{
    // The writer emits two groups of eight consecutive scalars per wave32 thread.
    const auto serial = (slot / 8) % 128;
    const auto wave = serial / 32, lane = serial % 32;
    return {16 * (wave % 2) + 8 * (lane / 16) + 32 * (slot / 1024) + slot % 8,
            16 * (wave / 2) + lane % 16};
}

constexpr std::array<unsigned, 2> row246_workspace_coordinates(unsigned slot)
{
    // The writer stores one accumulator component for all 128 threads at a time.
    const auto serial = slot % 128, component = slot / 128;
    const auto wave = serial / 32, lane = serial % 32;
    return {16 * (wave % 2) + lane % 16, 16 * (wave / 2) + 8 * (lane / 16) + component};
}

void check_gfx1250_static_row26(const char* profile, const char* image, const char* symbol, unsigned grid, bool reject_schedule, bool row246 = false)
{
    const unsigned m = row246 ? 32 : 64;
    constexpr unsigned n = 32, k = 256, threads = 128;
    const unsigned values = m * n;
    constexpr std::uint64_t ws = 0x900000, flags = 0x800000;
    constexpr std::uint32_t guard = 0x5a5aa5a5;
    constexpr float poison = -321.0f;
    constexpr auto format = matrix_storage::f16;
    k0_bench::launch_args packet{};
    packet.m = m;
    packet.n = n;
    packet.batches = 1;
    packet.k = k;
    packet.a = a_base;
    packet.b = b_base;
    packet.c = c_base;
    packet.d = d_base;
    packet.stride_a = row246 ? k : m;
    packet.stride_b = k;
    packet.stride_c = packet.stride_d = m;
    packet.batch_a = m * k;
    packet.batch_b = n * k;
    packet.batch_c = packet.batch_d = values;
    packet.alpha = 0.5f;
    packet.beta = 0.25f;
    // One nonzero A entry per row and per partial makes each slot's oracle exact.
    const auto left = [&](unsigned part, unsigned row) {
        return grid == 3 && part < 2 && row == 0 ? 4096.0f : 1.0f;
    };
    const auto right = [&](unsigned part, unsigned row, unsigned col) {
        if (grid == 3 && row == 0 && part < 2)
            return col == 0 ? (part == 0 ? 4096.0f : -4096.0f) : 0.0f;
        if (grid == 3 && row == 0 && col == 0)
            return 0.5f;
        switch (part) {
        case 0: return float(2 * row + col) / 32;
        case 1: return float(row + m * col + 1) / 128;
        default: return -float(row + m * col + 1) / 256;
        }
    };
    const auto marker = [&](unsigned part, unsigned row, unsigned col) {
        return left(part, row) * right(part, row, col);
    };
    std::vector<std::uint16_t> a(m * k), b(n * k);
    std::vector<float> cin(values), dout(values + 2, poison), workspace(grid * values + 2, poison);
    constexpr std::array first_k{0u, 128u, 192u};
    for (unsigned part = 0; part < grid; ++part) {
        for (unsigned row = 0; row < m; ++row) {
            const auto element = first_k[part] + row;
            a[row246 ? k * row + element : m * element + row] = encode_narrow(left(part, row), format);
            for (unsigned col = 0; col < n; ++col)
                b[k * col + element] = encode_narrow(right(part, row, col), format);
        }
    }
    for (unsigned col = 0; col < n; ++col)
        for (unsigned row = 0; row < m; ++row)
            cin[m * col + row] = float(row % 7 + col % 5) / 2;
    // The pinned host assigns four DepthU64 blocks over one tile. Grid 2 gives
    // [0,2), [2,4). Grid 3 gives [0,2), [2,3), [3,4) since rank zero gets the extra block.
    const auto steps = reject_schedule ? 3u : 4u / grid;
    const tensilelite::stream_k::words schedule{4, 0x40000000u, 0, steps, grid, 1};
    constexpr std::uint32_t identity_mapping = (1u << 10) | 1u;
    auto bytes = k0_bench::stream_k::pack_launch(packet, std::as_bytes(std::span(&schedule, 1)),
                                                 grid, identity_mapping, flags, ws);
    std::vector<std::uint32_t> flag_state(grid + 2, guard);
    std::fill_n(flag_state.begin(), grid, 0u);
    if (row246)
        flag_state[0] = guard;
    if (reject_schedule && std::getenv("TL_ROCJITSU_CHECK_BUFFERS") == nullptr)
        throw std::invalid_argument("The StaticGrid rejection fixture requires buffer bounds checking");
    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        // The candidate may read kernargs while rejecting a malformed schedule.
        // Leave operand, output, workspace and flag addresses unmapped in that case.
        if (!reject_schedule) {
            upload(std::as_bytes(std::span(a)), packet.a);
            upload(std::as_bytes(std::span(b)), packet.b);
            upload_output(upload, cin, packet.c, format);
            upload_output(upload, dout, packet.d, format);
            upload(std::as_bytes(std::span(workspace)), ws);
            upload(std::as_bytes(std::span(flag_state)), flags);
        }
        dispatch({image, symbol, grid, threads, bytes});
        if (reject_schedule)
            return;
        for (unsigned i = 0; i < values + 2; ++i) {
            const auto row = i % m, col = i / m;
            float want = poison;
            if (i < values) {
                float folded = marker(0, row, col);
                for (unsigned part = 1; part < grid; ++part)
                    folded += marker(part, row, col);
                want = rounded_output(packet.alpha * folded + packet.beta * cin[i], format);
                if (grid == 3 && i == 0 && want != 0.25f)
                    throw std::runtime_error("row26 ordered fold marker lost its FP16 witness");
            }
            const auto seen = read_output(read, packet.d + 2 * i, format);
            if (want != seen)
                throw std::runtime_error("row26 D mismatch slot " + std::to_string(i) + " expected " +
                                         std::to_string(want) + " got " + std::to_string(seen));
        }
        for (unsigned i = 0; i < workspace.size(); ++i) {
            float want = poison;
            if (values <= i && i < grid * values) {
                const auto [row, col] = row246 ? row246_workspace_coordinates(i % values)
                                               : row26_workspace_coordinates(i % values);
                want = marker(i / values, row, col);
            }
            const auto seen = read(ws + 4 * i);
            if (seen != want)
                throw std::runtime_error("row26 workspace slot " + std::to_string(i) + " expected " +
                                         std::to_string(want) + " got " + std::to_string(seen));
        }
        for (unsigned i = 0; i < flag_state.size(); ++i)
            if (std::bit_cast<std::uint32_t>(read(flags + 4 * i)) != flag_state[i])
                throw std::runtime_error("row26 flag reset or guard mismatch at slot " + std::to_string(i));
    });
    if (reject_schedule) {
        std::cout << "gfx1250 rejected the inconsistent StaticGrid word without matrix or flag access\n";
        return;
    }
    std::cout << (row246 ? "gfx1250 row246 fixed-grid" : "gfx1250 row26 fixed-grid") << grid << " matched " << values
              << " FP16 D cells with active beta and " << (grid - 1) * values
              << " exact FP32 workspace markers, untouched owner plane, reset flags and guards\n";
    if (grid == 3)
        std::cout << "Ordered peer fold produced FP16 0.25 at D(0,0), where replaying peer 2 first yields 0\n";
}

void check_gfx1250_static_cross_tile(const char* profile, const char* image, const char* symbol,
                                         unsigned m, unsigned n, unsigned k, unsigned grid,
                                         bool reject_schedule, bool row246)
{
    constexpr unsigned tile_columns = 32, padded_k = 256;
    constexpr unsigned threads = 128, k_step = 64;
    const unsigned tile_rows = row246 ? 32 : 64;
    const unsigned tile_values = tile_rows * tile_columns;
    constexpr std::uint64_t workspace_address = 0x900000, flag_address = 0x800000;
    constexpr std::uint32_t guard = 0x5a5aa5a5;
    constexpr float poison = -321.0f;
    constexpr auto format = matrix_storage::f16;
    k0_bench::launch_args packet{};
    packet.m = m;
    packet.n = n;
    packet.batches = 1;
    packet.k = k;
    packet.a = a_base;
    packet.b = b_base;
    packet.c = c_base;
    packet.d = d_base;
    const auto tiles = (m + tile_rows - 1) / tile_rows;
    const auto lda = tiles * tile_rows;
    packet.stride_a = row246 ? padded_k : lda;
    packet.stride_c = packet.stride_d = m;
    packet.stride_b = padded_k;
    packet.batch_a = lda * padded_k;
    packet.batch_b = tile_columns * padded_k;
    packet.batch_c = packet.batch_d = m * n;
    packet.alpha = 0.5f;
    packet.beta = 0.25f;
    constexpr std::array block_weights{0.25f, 0.5f, 1.0f, 0.75f};
    const auto tile_weight = [](unsigned tile) {
        constexpr std::array weights{1.0f, -2.0f, 3.0f};
        return weights[tile];
    };
    const auto marker = [tile_rows](unsigned row, unsigned col) { return float(row + tile_rows * col + 1) / 256; };
    std::vector<std::uint16_t> a(packet.batch_a), b(packet.batch_b);
    std::vector<float> cin(m * n), dout(m * n + 2, poison), workspace(grid * tile_values + 2, poison);
    for (unsigned block = 0; block < block_weights.size(); ++block) {
        for (unsigned row = 0; row < tile_rows; ++row) {
            const auto element = k_step * block + row;
            if (element >= k)
                continue;
            for (unsigned tile = 0; tile < tiles; ++tile) {
                const auto output_row = tile_rows * tile + row;
                if (output_row < m) {
                    const auto a_offset = row246 ? padded_k * output_row + element : lda * element + output_row;
                    a[a_offset] = encode_narrow(block_weights[block] * tile_weight(tile), format);
                }
            }
            for (unsigned col = 0; col < n; ++col)
                b[padded_k * col + element] = encode_narrow(marker(row, col), format);
        }
    }
    // Nonzero padding exposes reads outside logical M, N or K.
    if (row246) {
        std::fill(a.begin() + m * padded_k, a.end(), encode_narrow(2, format));
        for (unsigned row = 0; row < m; ++row)
            std::fill(a.begin() + row * padded_k + k, a.begin() + (row + 1) * padded_k, encode_narrow(2, format));
    } else {
        std::fill(a.begin() + lda * k, a.end(), encode_narrow(2, format));
    }
    for (unsigned col = 0; col < tile_columns; ++col) {
        if (col >= n)
            std::fill_n(b.begin() + padded_k * col, padded_k, encode_narrow(4, format));
        else
            std::fill(b.begin() + padded_k * col + k, b.begin() + padded_k * (col + 1), encode_narrow(3, format));
    }
    for (unsigned col = 0; col < n; ++col)
        for (unsigned row = 0; row < m; ++row)
            cin[m * col + row] = float((row + col) % 9) / 2;

    // The two-tile fixture cuts [0,3), [3,6), [6,8). The three-tile
    // fixture cuts [0,6), [6,12): rank zero owns tiles 0 and 1, and rank one
    // publishes tile 1's second half before owning tile 2 in full.
    const auto steps = reject_schedule ? 1u : 4 * tiles / grid;
    const tensilelite::stream_k::words schedule{4, 0x40000000u, 0, steps, grid, tiles};
    constexpr std::uint32_t identity_mapping = (1u << 10) | 1u;
    const auto bytes = k0_bench::stream_k::pack_launch(packet, std::as_bytes(std::span(&schedule, 1)),
                                                     grid, identity_mapping, flag_address, workspace_address);
    std::vector<std::uint32_t> flags(grid + 2, guard);
    std::fill_n(flags.begin(), grid, 0u);
    if (tiles == 3 || row246)
        flags[0] = guard;
    if (reject_schedule && std::getenv("TL_ROCJITSU_CHECK_BUFFERS") == nullptr)
        throw std::invalid_argument("The StaticGrid rejection fixture requires buffer bounds checking");
    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        if (!reject_schedule) {
            upload(std::as_bytes(std::span(a)), packet.a);
            upload(std::as_bytes(std::span(b)), packet.b);
            upload_output(upload, cin, packet.c, format);
            upload_output(upload, dout, packet.d, format);
            upload(std::as_bytes(std::span(workspace)), workspace_address);
            upload(std::as_bytes(std::span(flags)), flag_address);
        }
        dispatch({image, symbol, grid, threads, bytes});
        if (reject_schedule)
            return;
        for (unsigned index = 0; index < dout.size(); ++index) {
            const auto row = index % m, col = index / m;
            const auto whole = row % tile_rows + 3 * k_step < k ? 2.5f : 1.75f;
            const auto want = index < m * n
                ? rounded_output(packet.alpha * (whole * tile_weight(row / tile_rows) * marker(row % tile_rows, col))
                                     + packet.beta * cin[index], format)
                : poison;
            const auto seen = read_output(read, packet.d + 2 * index, format);
            if (seen != want)
                throw std::runtime_error("gfx1250 StaticGrid cross-tile D mismatch at " + std::to_string(index) +
                                         ": expected " + std::to_string(want) + ", got " + std::to_string(seen));
        }
        for (unsigned slot = 0; slot < workspace.size(); ++slot) {
            float want = poison;
            if (tile_values <= slot && slot < grid * tile_values) {
                const auto rank = slot / tile_values;
                const auto [row, col] = row246 ? row246_workspace_coordinates(slot % tile_values)
                                               : row26_workspace_coordinates(slot % tile_values);
                const auto final_block = row + 3 * k_step < k ? block_weights[3] : 0.0f;
                const auto contribution = rank == 1 && tiles == 2
                    ? final_block : tile_weight(1) * (block_weights[2] + final_block);
                want = col >= n || (rank == 2 && row + tile_rows >= m) ? 0.0f : contribution * marker(row, col);
            }
            const auto seen = read(workspace_address + 4 * slot);
            if (seen != want)
                throw std::runtime_error("gfx1250 StaticGrid cross-tile workspace mismatch at " + std::to_string(slot) +
                                         ": expected " + std::to_string(want) + ", got " + std::to_string(seen));
        }
        for (unsigned index = 0; index < flags.size(); ++index)
            if (std::bit_cast<std::uint32_t>(read(flag_address + 4 * index)) != flags[index])
                throw std::runtime_error("gfx1250 StaticGrid cross-tile flag reset or guard mismatch at " + std::to_string(index));
    });
    if (reject_schedule) {
        std::cout << "gfx1250 rejected the inconsistent StaticGrid schedule without data access\n";
        return;
    }
    std::cout << (row246 ? "gfx1250 row246" : "gfx1250 row26") << " cross-tile " << m << 'x' << n << 'x' << k
              << (tiles == 2 ? " rank1 published tile0 and owned tile1: "
                             : " ranks 0 and 1 completed whole tiles and rank1 published tile1: ") << m * n
              << " exact FP16 D cells, " << (grid - 1) * tile_values
              << " exact FP32 workspace slots, untouched owner plane, reset flags and guards\n";
}

enum class equality_peer_buffers { mapped, unmapped, null_synchronizer, reject_null_synchronizer };

void check_gfx1250_static_row246_equality(const char* profile, const char* image, const char* symbol,
                                          unsigned grid, bool bad_batch_stride,
                                          equality_peer_buffers peers)
{
    const bool omit_peer_buffers = peers != equality_peer_buffers::mapped;
    const bool reject_null_synchronizer = peers == equality_peer_buffers::reject_null_synchronizer;
    const bool null_synchronizer = reject_null_synchronizer || peers == equality_peer_buffers::null_synchronizer;
    constexpr unsigned m = 32, n = 32, k = 192, batches = 4096, threads = 128, k_step = 64;
    constexpr unsigned tile_values = m * n, batch_a = m * k, batch_b = n * k;
    constexpr std::uint64_t flags_address = 0x800000, workspace_address = 0x900000;
    constexpr std::uint32_t guard = 0x5a5aa5a5;
    constexpr float poison = -321.0f;
    constexpr auto format = matrix_storage::f16;
    const unsigned sk_tiles = std::min(grid + batches % grid, batches);
    if ((3 * sk_tiles) % grid)
        throw std::invalid_argument("The Equality fixture needs an evenly divided Stream-K interval");
    const unsigned iterations = 3 * sk_tiles / grid;
    const unsigned dp_tiles = batches - sk_tiles;
    const auto producer_start = [&](unsigned rank) { return rank * iterations; };
    const auto publishes = [&](unsigned rank) { return producer_start(rank) % 3 != 0; };
    k0_bench::launch_args packet{};
    packet.m = m;
    packet.n = n;
    packet.k = k;
    packet.batches = batches;
    packet.a = 0x10000000;
    packet.b = 0x18000000;
    packet.c = 0x20000000;
    packet.d = 0x24000000;
    packet.stride_a = packet.stride_b = k;
    packet.stride_c = packet.stride_d = m;
    packet.batch_a = batch_a + unsigned(bad_batch_stride);
    packet.batch_b = batch_b;
    packet.batch_c = packet.batch_d = tile_values;
    packet.alpha = 0.5f;
    packet.beta = 0.25f;

    if (std::getenv("TL_ROCJITSU_CHECK_BUFFERS") == nullptr)
        throw std::invalid_argument("The row246 Equality fixture requires buffer bounds checking");
    // Pinned host code computes magicNumberAlg2(3) and the StaticGrid tile split.
    const tensilelite::stream_k::words schedule{3, 0xaaaaaaabu, 1, iterations, grid, sk_tiles};
    constexpr std::uint32_t identity_mapping = (1u << 10) | 1u;
    const auto bytes = k0_bench::stream_k::pack_launch(packet, std::as_bytes(std::span(&schedule, 1)),
                                                      grid, identity_mapping, null_synchronizer ? 0 : flags_address,
                                                      omit_peer_buffers ? 0 : workspace_address);
    if (bad_batch_stride || reject_null_synchronizer) {
        simulate(profile, [&](const auto&, const auto&, const auto& dispatch) {
            dispatch({image, symbol, grid, threads, bytes});
        });
        std::cout << "row246 Equality rejected "
                  << (bad_batch_stride ? "the noncompact A batch stride" : "the null synchronizer")
                  << " without data access\n";
        return;
    }

    // Two base-64 digits distinguish every batch independently in A and B.
    // Only the first contribution carries A's digits and only the second carries B's.
    const auto digit = [](unsigned batch, unsigned parity) { return 1u + ((batch >> (6 * (parity & 1))) & 63u); };
    const auto a_weight = [&](unsigned batch, unsigned block, unsigned row) {
        return block == 0 ? 4 * digit(batch, row) : block == 1 ? 1 + row % 4 : 2 + row % 4;
    };
    const auto b_weight = [&](unsigned batch, unsigned block, unsigned col) {
        return block == 0 ? unsigned(col < 16) : block == 1 ? (col < 16 ? 0 : 4 * digit(batch, col)) : 3 + col % 4;
    };
    const auto c_value = [](unsigned batch, unsigned row, unsigned col) {
        return (batch ^ (batch >> 6) ^ row ^ col) & 3u;
    };
    const auto contribution = [&](unsigned batch, unsigned block, unsigned row, unsigned col) {
        return a_weight(batch, block, row) * b_weight(batch, block, col);
    };
    std::vector<std::uint16_t> a(batches * batch_a), b(batches * batch_b), c(batches * tile_values);
    std::vector<std::uint16_t> d(batches * tile_values + 4, encode_narrow(poison, format));
    for (unsigned batch = 0; batch < batches; ++batch) {
        for (unsigned block = 0; block < 3; ++block) {
            for (unsigned row = 0; row < m; ++row)
                a[batch * batch_a + k * row + block * k_step + row]
                    = encode_narrow(a_weight(batch, block, row), format);
            for (unsigned col = 0; col < n; ++col) {
                const auto value = encode_narrow(b_weight(batch, block, col), format);
                for (unsigned row = 0; row < m; ++row)
                    b[batch * batch_b + k * col + block * k_step + row] = value;
            }
        }
        for (unsigned col = 0; col < n; ++col)
            for (unsigned row = 0; row < m; ++row)
                c[batch * tile_values + m * col + row] = encode_narrow(c_value(batch, row, col), format);
    }
    std::vector<float> workspace(grid * tile_values + 4, poison);
    std::vector<std::uint32_t> flags(grid + 2, guard);
    unsigned producers = 0;
    for (unsigned rank = 0; rank < grid; ++rank) {
        if (publishes(rank)) {
            flags[rank] = 0;
            ++producers;
        }
    }
    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        upload(std::as_bytes(std::span(a)), packet.a);
        upload(std::as_bytes(std::span(b)), packet.b);
        upload(std::as_bytes(std::span(c)), packet.c);
        upload(std::as_bytes(std::span(d)), packet.d);
        if (!omit_peer_buffers) {
            upload(std::as_bytes(std::span(workspace)), workspace_address);
            upload(std::as_bytes(std::span(flags)), flags_address);
        }
        dispatch({image, symbol, grid, threads, bytes});
        std::size_t mismatches = 0;
        for (unsigned batch = 0; batch < batches; ++batch) {
            for (unsigned col = 0; col < n; ++col) {
                for (unsigned row = 0; row < m; ++row) {
                    const auto element = batch * tile_values + m * col + row;
                    const auto sum = contribution(batch, 0, row, col) + contribution(batch, 1, row, col)
                        + contribution(batch, 2, row, col);
                    const auto expected = rounded_output(packet.alpha * sum + packet.beta * c_value(batch, row, col), format);
                    const auto actual = read_output(read, packet.d + 2 * element, format);
                    if (actual != expected) {
                        if (mismatches < 8)
                            std::cerr << "row246 D batch " << batch << " row " << row << " col " << col
                                      << " expected " << expected << " got " << actual << '\n';
                        ++mismatches;
                    }
                }
            }
        }
        for (unsigned i = batches * tile_values; i < d.size(); ++i)
            if (read_output(read, packet.d + 2 * i, format) != poison)
                throw std::runtime_error("row246 output guard changed");
        for (unsigned slot = 0; !omit_peer_buffers && slot < workspace.size(); ++slot) {
            const unsigned rank = slot / tile_values;
            float expected = poison;
            if (rank < grid && publishes(rank)) {
                const unsigned flat_start = producer_start(rank);
                const unsigned batch = dp_tiles + flat_start / 3;
                const auto [row, col] = row246_workspace_coordinates(slot % tile_values);
                expected = 0;
                for (unsigned block = flat_start % 3; block < 3; ++block)
                    expected += contribution(batch, block, row, col);
            }
            const auto actual = read(workspace_address + 4 * slot);
            if (actual != expected)
                throw std::runtime_error("row246 Equality workspace slot " + std::to_string(slot) +
                                         " expected " + std::to_string(expected) + " got " + std::to_string(actual));
        }
        for (unsigned i = 0; !omit_peer_buffers && i < flags.size(); ++i)
            if (std::bit_cast<std::uint32_t>(read(flags_address + 4 * i)) != flags[i])
                throw std::runtime_error("row246 Equality flag " + std::to_string(i) + " failed its reset or guard check");
        if (mismatches)
            throw std::runtime_error("row246 Equality " + std::to_string(mismatches) + " mismatched FP16 D cells");
    }, ROCJITSU_CODE_TARGET_GFX1250, false, 60000000);
    std::cout << "row246 Equality fixed grid " << grid << " matched " << batches * tile_values
              << " exact FP16 cells across " << batches - sk_tiles << " DP and " << sk_tiles
              << " Stream-K batches, " << producers * tile_values << " exact written workspace slots"
              << (omit_peer_buffers ? ", workspace and flags unmapped, D guards intact\n" : ", flags and guards\n");
}

void check_gfx1250_row246_converter(const char* profile, const char* image, const char* symbol,
                                   bool reject_invalid, const k0_bench::gfx1250_row246::parallel_profile& fixture)
{
    const auto [m, n] = fixture.matrix;
    const auto plane = m * n;
    constexpr unsigned guards = 8;
    const auto splits = fixture.split_count();
    const bool seventeenth_plane = splits == 17;
    const auto workspace_guards = seventeenth_plane ? 0u : guards;
    const auto stride_c = m + 4, stride_d = m + 8;
    constexpr auto format = matrix_storage::f16;
    constexpr float poison = -321.0f;
    constexpr std::uint64_t allocation = 0x700000;
    const auto workspace = allocation + workspace_guards * sizeof(float);
    // The second addition loses one at 2^24. A reordered fold changes the output.
    constexpr std::array<float, 8> eight_terms{16777216.0f, 1.0f, -16777216.0f, 1.0f,
                                                        3.0f, -3.0f, 4.0f, -2.0f};
    const auto variation = [](unsigned slot) { return float(static_cast<int>(slot % 31) - 15) / 16; };
    const auto c_value = [](unsigned row, unsigned col) { return float((row ^ col) % 7) / 2; };
    // A fractional seventeenth value would be lost if folded before the cancellation in plane 16.
    constexpr std::array<float, 17> seventeen_terms{16777216.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -16777216.0f, 0.5f};
    const auto terms = seventeenth_plane ? std::span<const float>(seventeen_terms) : std::span<const float>(eight_terms);
    const auto last_plane_variation = [&](unsigned slot) {
        return variation(slot) * (seventeenth_plane ? 0.5f : 1.0f);
    };
    const bool omit_inputs = seventeenth_plane && reject_invalid;
    std::vector<float> initial_workspace(splits * plane + 2 * workspace_guards, poison);
    for (unsigned part = 0; part < splits; ++part)
        for (unsigned slot = 0; slot < plane; ++slot)
            initial_workspace[workspace_guards + part * plane + slot] = terms[part] +
                (part + 1 == splits ? last_plane_variation(slot) : 0);
    std::vector<std::uint16_t> c(n * stride_c, encode_narrow(poison, format));
    const std::vector<std::uint16_t> d(n * stride_d + guards, encode_narrow(poison, format));
    for (unsigned col = 0; col < n; ++col)
        for (unsigned row = 0; row < m; ++row)
            c[col * stride_c + row] = encode_narrow(c_value(row, col), format);

    for (const auto beta : {0.25f, -0.0f}) {
        const auto dispatch_plan = tensilelite::codegen::describe_k0_output_dispatch({
            .m = m, .n = n, .batches = 1, .split_count = splits,
            .d = {d_base, stride_d, stride_d * n},
            .c = beta == 0 ? tensilelite::codegen::K0MatrixOutput{}
                           : tensilelite::codegen::K0MatrixOutput{c_base, stride_c, stride_c * n},
            .workspace = workspace, .bias = 0, .scale_alpha_vector = 0, .bias_batch_stride = 0,
            .alpha = 0.5f, .beta = beta, .activation_alpha = 0, .activation_beta = 0,
            .activation_type = 0, .batch_offset_d = 0, .batch_offset_c = 0,
            .output_format = tensilelite::codegen::k0_output_format::f16});
        const auto& conversion = dispatch_plan.after_gemm.value();
        constexpr auto threads = tensilelite::codegen::K0OutputConversion::work_group_size;
        const auto groups = conversion.work_groups;
        if (conversion.symbol != fixture.converter || groups != fixture.converter_groups)
            throw std::runtime_error("row246 converter dispatch changed its pinned symbol or grid");
        simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
            if (!omit_inputs)
                upload(std::as_bytes(std::span(initial_workspace)), allocation);
            upload(std::as_bytes(std::span(d)), d_base);
            if (beta != 0 && !omit_inputs)
                upload(std::as_bytes(std::span(c)), c_base);
            const auto run = [&](const auto& args) {
                const conversion_packet packet{args, {groups, 1, 1}, {threads, 1, 1}};
                dispatch({image, symbol, groups, threads, std::as_bytes(std::span(&packet, 1)),
                          0x2000000, packet_base + 0x1000});
            };
            if (reject_invalid) {
                const auto reject = [&](auto mutate) {
                    auto input = conversion.arguments;
                    mutate(input);
                    run(input);
                };
                reject([splits](auto& input) { input.split_count = splits - 1; });
                if (seventeenth_plane)
                    reject([splits](auto& input) { input.split_count = splits + 1; });
                reject([](auto& input) { ++input.stride_w1; });
                reject([](auto& input) { ++input.stride_w2; });
                reject([m](auto& input) { input.stride_d1 = m - 1; });
                if (beta != 0)
                    reject([m](auto& input) { input.stride_c1 = m - 1; });
                reject([](auto& input) { input.batch_mode = 1; });
                reject([](auto& input) { input.activation_type = 1; });
            } else {
                run(conversion.arguments);
            }
            for (unsigned i = 0; i < d.size(); ++i) {
                const unsigned row = i % stride_d, col = i / stride_d;
                float expected = poison;
                if (!reject_invalid && row < m && col < n) {
                    const auto sum = (seventeenth_plane ? 0.5f : 3.0f) + last_plane_variation(col * m + row);
                    const auto scaled = 0.5f * sum;
                    expected = rounded_output(scaled + beta * c_value(row, col), format);
                }
                if (read_output(read, d_base + sizeof(std::uint16_t) * i, format) != expected)
                    throw std::runtime_error("gfx1250 converter output or padded guard mismatch at " + std::to_string(i));
            }
            for (unsigned i = 0; !omit_inputs && i < initial_workspace.size(); ++i)
                if (read(allocation + sizeof(float) * i) != initial_workspace[i])
                    throw std::runtime_error("gfx1250 converter changed an input workspace element");
        });
    }
    if (reject_invalid)
        std::cout << "gfx1250 converter rejected split count, workspace and matrix strides,"
                     " pointer-array mode and activation without writes\n";
    else
        std::cout << "gfx1250 converter matched " << 2 * plane
                  << " FP16 values with ordered cancellation, padded C/D, active beta and negative-zero beta with null C\n";
}

struct row246_parallel_check {
    unsigned active_groups = 0;
    float alpha = 0.5f;
    bool reject_invalid = false;
};

void check_gfx1250_row246_parallel(const char* profile, const char* image, const char* symbol,
                                  const char* converter, const k0_bench::gfx1250_row246::parallel_profile& launch,
                                  const row246_parallel_check& test)
{
    namespace row246 = k0_bench::gfx1250_row246;
    constexpr unsigned guards = 8;
    constexpr auto format = matrix_storage::f16;
    constexpr std::uint64_t allocation = 0x700000, workspace = allocation + guards * sizeof(float);
    const auto& schedule = launch.schedule;
    const auto k_elements = launch.k_elements();
    const auto parts = launch.split_count();
    const auto [rows, columns] = launch.matrix;
    const auto plane = rows * columns;
    const auto active_groups = test.active_groups ? test.active_groups : schedule.workgroups;
    const auto zero_alpha = test.alpha == 0.0f;
    constexpr unsigned tile_width = 32;
    const auto row_tiles = (rows + tile_width - 1) / tile_width;
    const auto rank = [&](unsigned slot) {
        const auto row = slot % rows, column = (slot % plane) / rows;
        const auto tile = row / tile_width + row_tiles * (column / tile_width);
        return tile * parts + slot / plane;
    };
    const row246::fixture fixture(launch);
    const auto final_d = d_base + guards * sizeof(std::uint16_t);
    auto output_args = row246::arguments(zero_alpha ? 0 : a_base, zero_alpha ? 0 : b_base,
                                         c_base, final_d, launch);
    output_args.alpha = test.alpha;
    const auto output = row246::output_dispatch(output_args, workspace, launch);
    const auto packet = row246::bind_workspace(output_args, output);
    const std::vector<std::uint16_t> d(plane + 2 * guards, encode_narrow(row246::poison, format));
    const std::vector<float> initial_workspace(parts * plane + 2 * guards, row246::poison);

    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        if (!zero_alpha) {
            upload(std::as_bytes(std::span(fixture.a)), a_base);
            upload(std::as_bytes(std::span(fixture.b)), b_base);
        }
        upload(std::as_bytes(std::span(fixture.c)), c_base);
        upload(std::as_bytes(std::span(d)), d_base);
        upload(std::as_bytes(std::span(initial_workspace)), allocation);
        const auto run_gemm = [&](const auto& input, const auto& words, std::uint64_t flags) {
            const auto bytes = row246::pack_gemm(input, workspace, words, flags);
            dispatch({image, symbol, active_groups, row246::threads, bytes});
        };
        if (test.reject_invalid) {
            auto wrong_schedule = schedule;
            wrong_schedule.stream_tiles = 1;
            auto wrong_buffer = packet;
            wrong_buffer.c = c_base;
            run_gemm(packet, schedule, 1);
            run_gemm(packet, wrong_schedule, 0);
            run_gemm(wrong_buffer, schedule, 0);
            auto wrong_m = packet;
            wrong_m.m = rows - 1;
            run_gemm(wrong_m, schedule, 0);
            auto wrong_n = packet;
            wrong_n.n = columns - 1;
            run_gemm(wrong_n, schedule, 0);
            if (launch.tail_k) {
                auto wrong_k = packet;
                wrong_k.k = launch.padded_operand_stride();
                run_gemm(wrong_k, schedule, 0);

                auto short_a = packet;
                short_a.stride_a = k_elements - 1;
                short_a.batch_a = rows * short_a.stride_a;
                run_gemm(short_a, schedule, 0);
                auto short_b = packet;
                short_b.stride_b = k_elements - 1;
                short_b.batch_b = columns * short_b.stride_b;
                run_gemm(short_b, schedule, 0);

                auto wrong_a_batch = packet;
                ++wrong_a_batch.batch_a;
                run_gemm(wrong_a_batch, schedule, 0);
                auto wrong_b_batch = packet;
                ++wrong_b_batch.batch_b;
                run_gemm(wrong_b_batch, schedule, 0);
            }
            using launch_args = decltype(output_args);
            for (const auto stride : {&launch_args::stride_a, &launch_args::stride_b,
                                      &launch_args::stride_c, &launch_args::stride_d}) {
                auto wrong_stride = packet;
                ++(wrong_stride.*stride);
                run_gemm(wrong_stride, schedule, 0);
            }
            if (rows % tile_width || columns % tile_width) {
                auto padded = packet;
                padded.m = row_tiles * tile_width;
                padded.n = (columns + tile_width - 1) / tile_width * tile_width;
                padded.batch_a = padded.m * k_elements;
                padded.batch_b = padded.n * k_elements;
                padded.stride_c = padded.stride_d = padded.m;
                padded.batch_c = padded.batch_d = padded.m * padded.n;
                run_gemm(padded, schedule, 0);
            }
            for (unsigned i = 0; i < initial_workspace.size(); ++i)
                if (read(allocation + sizeof(float) * i) != row246::poison)
                    throw std::runtime_error("row246 parallel rejection changed the workspace");
        } else {
            run_gemm(packet, schedule, 0);
        }
        const auto check_workspace = [&] {
            for (unsigned i = 0; i < initial_workspace.size(); ++i) {
                float expected = row246::poison;
                if (i >= guards && i < guards + fixture.workspace.size()) {
                    const auto slot = i - guards;
                    if (rank(slot) < active_groups && (!zero_alpha || slot < plane))
                        expected = zero_alpha ? 0.0f : fixture.workspace[slot];
                }
                const float actual = read(allocation + sizeof(float) * i);
                if (std::bit_cast<std::uint32_t>(actual) != std::bit_cast<std::uint32_t>(expected))
                    throw std::runtime_error("row246 parallel workspace slot " + std::to_string(i)
                                             + " expected " + std::to_string(expected) + " got " + std::to_string(actual));
            }
        };
        if (!test.reject_invalid)
            check_workspace();
        for (unsigned i = 0; i < d.size(); ++i)
            if (read_output(read, d_base + sizeof(std::uint16_t) * i, format) != row246::poison)
                throw std::runtime_error("row246 parallel GEMM changed the final D buffer");
        if (!converter || test.reject_invalid)
            return;

        const auto& conversion = *output.after_gemm;
        const auto& convert = conversion.arguments;
        constexpr auto converter_threads = tensilelite::codegen::K0OutputConversion::work_group_size;
        const auto converter_groups = conversion.work_groups;
        const conversion_packet launch{convert, {converter_groups, 1, 1}, {converter_threads, 1, 1}};
        dispatch({converter, conversion.symbol.data(), converter_groups, converter_threads,
                  std::as_bytes(std::span(&launch, 1)), 0x2000000, packet_base + 0x1000});
        check_workspace();
        for (unsigned i = 0; i < d.size(); ++i) {
            auto expected = row246::poison;
            if (i >= guards && i < guards + plane) {
                const auto slot = i - guards;
                expected = zero_alpha ? output_args.beta * k0_bench::decode_narrow(fixture.c[slot], row246::format)
                                      : k0_bench::decode_narrow(fixture.d[slot], row246::format);
            }
            const auto actual = read_output(read, d_base + sizeof(std::uint16_t) * i, format);
            if (actual != expected)
                throw std::runtime_error("row246 parallel converted D slot " + std::to_string(i)
                                         + " expected " + std::to_string(expected) + " got " + std::to_string(actual));
        }
    });
    if (launch.tail_k) {
        const auto [stride_a, stride_b] = launch.operand_strides();
        std::cout << "row246 K" << k_elements << " A stride " << stride_a << ", B stride " << stride_b << '\n';
    }
    if (test.reject_invalid) {
        std::cout << "row246 parallel rejected nonnull flags, wrong split count, invalid dimensions and strides"
                     " and mismatched workspace aliases without writes\n";
        return;
    }
    if (test.active_groups) {
        std::cout << "row246 raw grid prefix " << active_groups << " wrote only its expected tile/split cells\n";
    } else if (zero_alpha) {
        std::cout << "row246 " << rows << "x" << columns << " "
                  << (std::signbit(test.alpha) ? "negative" : "positive") << " zero alpha with null A/B: "
                  << plane << " positive zeros in plane 0, " << (parts - 1) * plane << " unchanged slots, "
                  << plane << " exact beta-only FP16 outputs, guards intact\n";
    } else {
        std::cout << "row246 parallel M" << rows << " N" << columns << " K" << k_elements << ": "
                  << fixture.workspace.size()
                  << " exact unscaled FP32 workspace elements, D untouched by GEMM, workspace and D guards intact\n";
        if (converter)
            std::cout << output.after_gemm->symbol << " converter: "
                      << plane << " exact FP16 D cells with active alpha and beta, unchanged workspace\n";
    }
}

void check_gfx1250_row30(const char* profile, const char* image, const char* symbol,
                         unsigned prefix, bool mapped_marker, bool reject) {
    namespace row = k0_bench::gfx1250_row30;
    constexpr auto grid = row::grid, threads = row::threads, guards = row::guards;
    constexpr std::uint64_t a_base = 0x10000000, b_base = 0x18000000;
    constexpr std::uint64_t c_base = 0x20000000, d_base = 0x28000000, flag = 0x800000;
    const auto fp16 = [](float x) { return k0_bench::encode_narrow(x, row::format); };
    if (prefix == 0 || prefix > grid)
        throw std::invalid_argument("row30 prefix must be between 1 and 256");
    constexpr std::array<std::uint32_t, 9> marker{row::flag_canary, 1, 2, 3, 4, 5, 6, 7, 8};
    const auto args = row::arguments(a_base, b_base, c_base, d_base + guards * sizeof(std::uint16_t));
    const auto packet = k0_bench::stream_k::pack_launch(args, std::as_bytes(std::span(&row::schedule, 1)),
                                                       grid, 0x401, flag, 0);
    const auto read_half = [](const auto& read, std::uint64_t address) {
        const auto word = std::bit_cast<std::uint32_t>(read(address & ~std::uint64_t{3}));
        return static_cast<std::uint16_t>(word >> (8 * (address & 3)));
    };
    if (reject) {
        constexpr std::array<std::pair<unsigned, std::uint32_t>, 23> bad_words{{
            {0, 0}, {4, 1}, {8, 1}, {12, 128},
            {16, 64}, {20, 32}, {24, 256}, {28, 63},
            {48, 64}, {52, 4096}, {56, 65}, {60, 2048}, {64, 0},
            {72, 2}, {76, 1}, {80, 0}, {84, 2}, {88, 128}, {92, 128},
            {128, 64}, {132, 1536}, {136, 64}, {140, 1536},
        }};
        const std::vector<std::uint16_t> d(2 * guards + 4, fp16(row::poison));
        simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
            upload(std::as_bytes(std::span(d)), d_base);
            for (const auto& [offset, value] : bad_words) {
                auto malformed = packet;
                std::memcpy(malformed.data() + offset, &value, sizeof(value));
                dispatch({image, symbol, 1, threads, malformed});
                for (std::size_t slot = 0; slot < d.size(); ++slot)
                    if (read_half(read, d_base + sizeof(std::uint16_t) * slot) != fp16(row::poison))
                        throw std::runtime_error("row30 malformed packet wrote D after changing byte offset " +
                                                 std::to_string(offset));
            }
        });
        std::cout << "row30 rejected " << bad_words.size()
                  << " malformed packets with inputs unmapped and D untouched\n";
        return;
    }

    const row::fixture data;
    const std::vector<std::uint16_t> d(row::matrix * row::batches + 2 * guards, fp16(row::poison));
    unsigned checked = 0;
    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        upload(std::as_bytes(std::span(data.a)), a_base);
        upload(std::as_bytes(std::span(data.b)), b_base);
        upload(std::as_bytes(std::span(data.c)), c_base);
        upload(std::as_bytes(std::span(d)), d_base);
        if (mapped_marker)
            upload(std::as_bytes(std::span(marker)), flag);
        dispatch({image, symbol, prefix, threads, packet});
        for (unsigned slot = 0; slot < d.size(); ++slot) {
            auto expected = fp16(row::poison);
            if (slot >= guards && slot < d.size() - guards) {
                const auto output = slot - guards;
                if (row::workgroup_for(output) < prefix) {
                    expected = row::expected_d(output);
                    ++checked;
                }
            }
            if (read_half(read, d_base + sizeof(std::uint16_t) * slot) != expected)
                throw std::runtime_error("row30 FP16 D or guard mismatch at slot " + std::to_string(slot));
        }
        if (mapped_marker)
            for (std::size_t index = 0; index < marker.size(); ++index)
                if (std::bit_cast<std::uint32_t>(read(flag + sizeof(std::uint32_t) * index)) != marker[index])
                    throw std::runtime_error("row30 touched a flags or guard word");
    }, ROCJITSU_CODE_TARGET_GFX1250, false, 60000000);
    std::cout << "row30 prefix " << prefix << " matched " << checked << " exact FP16 D, preserved "
              << d.size() - checked << " untouched D/guard slots, workspace absent, flags "
              << (mapped_marker ? "unchanged" : "unmapped") << '\n';
}

void check_gfx1250_row39(const char* profile, const char* image, const char* symbol,
                         k0_bench::gfx1250_row39::launch route, bool reject) {
    namespace row = k0_bench::gfx1250_row39;
    constexpr std::uint64_t workspace_base = 0x900000, flags_base = 0x800000;
    constexpr std::uint64_t input_a = 0x10000000, input_b = 0x18000000;
    constexpr std::uint64_t input_c = 0x20000000, output_d = 0x24000000;
    constexpr auto d_start = output_d + row::guards * sizeof(std::uint16_t);
    const auto args = row::arguments(input_a, input_b, input_c, d_start);
    const std::vector<std::uint16_t> d(row::batches * row::matrix + 2 * row::guards,
                                      k0_bench::encode_narrow(row::poison, row::format));
    simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
        upload(std::as_bytes(std::span(d)), output_d);
        const auto run = [&](const auto& packet_args) {
            const auto packet = route.packet(packet_args, flags_base, workspace_base);
            dispatch({image, symbol, route.grid, row::threads, packet});
        };
        const auto check_d = [&](bool expect_output) {
            for (unsigned slot = 0; slot < d.size(); ++slot) {
                const auto expected = expect_output ? row::expected_d(slot) : row::poison;
                if (read_output(read, output_d + sizeof(std::uint16_t) * slot, row::format) != expected)
                    throw std::runtime_error("row39 D cell " + std::to_string(slot) + " did not match the oracle");
            }
        };
        if (reject) {
            for (const auto field : {&k0_bench::launch_args::batch_a, &k0_bench::launch_args::batch_b,
                                     &k0_bench::launch_args::batch_c, &k0_bench::launch_args::batch_d}) {
                auto invalid = args;
                ++(invalid.*field);
                run(invalid);
            }
            auto invalid = args;
            invalid.batch_b = 32 * row::k;
            invalid.batch_c = invalid.batch_d = row::tile;
            run(invalid);
            invalid = args;
            invalid.n = 32;
            run(invalid);
            invalid = args;
            --invalid.batches;
            run(invalid);
            check_d(false);
            return;
        }
        const row::fixture data;
        upload(std::as_bytes(std::span(data.a)), input_a);
        upload(std::as_bytes(std::span(data.b)), input_b);
        upload(std::as_bytes(std::span(data.c)), input_c);
        const std::vector<float> workspace(route.grid * row::tile + row::guards, row::poison);
        std::vector<std::uint32_t> flags(route.grid + row::guards, row::flag_canary);
        std::fill_n(flags.begin(), route.grid, 0);
        if (route.reads_peers) {
            upload(std::as_bytes(std::span(workspace)), workspace_base);
            upload(std::as_bytes(std::span(flags)), flags_base);
        }
        run(args);
        check_d(true);
        if (route.reads_peers) {
            for (unsigned slot = 0; slot < workspace.size(); ++slot)
                if (read(workspace_base + sizeof(float) * slot) != row::expected_workspace(route, slot))
                    throw std::runtime_error("row39 FP32 workspace slot " + std::to_string(slot) + " did not match the oracle");
            for (unsigned slot = 0; slot < flags.size(); ++slot)
                if (std::bit_cast<std::uint32_t>(read(flags_base + sizeof(std::uint32_t) * slot)) != flags[slot])
                    throw std::runtime_error("row39 flag " + std::to_string(slot) + " was not reset or touched a guard");
        }
    }, ROCJITSU_CODE_TARGET_GFX1250, false, 60000000);
    std::cout << "row39 compact grid " << route.grid;
    if (reject)
        std::cout << " rejected invalid pitches, N and batch count with inputs unmapped and D untouched\n";
    else
        std::cout << " matched 196608 D cells and guards, "
                  << (route.reads_peers ? "116736 written FP32 peer slots and reset flags" : "unmapped peer buffers") << '\n';
}

#include "gfx1250-row641-scout.inc"

}

int main(int argc, char** argv)
{
    try {
        const std::string_view command(argc >= 5 ? argv[4] : "");
        if (const auto* experiment = k1_bench::find_gfx1250_row0_hhs(command)) {
            if (argc != 8)
                throw std::invalid_argument("expected one HHS row-0 route, image role and fixture");
            const std::string_view route_name(argv[5]), role(argv[6]), shape(argv[7]);
            const auto fixture = std::ranges::find(experiment->cases, shape, &k1_bench::register128_case::name);
            if ((route_name != "packed" && route_name != "external") ||
                (role != "native" && role != "llvm") || fixture == experiment->cases.end())
                throw std::invalid_argument("expected one HHS row-0 route, image role and fixture");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            const auto& kernel = experiment->kernel;
            const auto mapping = kernel.workgroup_word(experiment->replay_compute_units);
            const bool native = role == "native";
            check_grouped(argv[1], argv[2], argv[3], fixture->workloads, route, {
                .mode = fixture->mixed_epilogue ? grouped_case::mixed_epilogues : grouped_case::gemm,
                .high_addresses = true, .collect_metrics = true, .tile = kernel.tile,
                .operands = kernel.operands, .output = matrix_storage::f16, .workgroup_word = mapping,
                .verify_record_workspace = true,
                .operand_padding = native ? kernel.writer_slack : k1_bench::operand_slack{},
                .verify_output_bytes = true, .stagger_word = kernel.stagger_word, .threads = kernel.threads,
                .expect_tensor_b = !native ? std::optional<bool>{true} : std::nullopt,
                .tensor_panel_rows = 128, .tensor_pair = true, .clipped_k_panel = true, .clipped_spatial_panel = true,
                .wave_fragments = {8, 4}, .matrix_allocation_bytes = 0x80000,
            });
            return 0;
        }
        if (command == "--gfx1250-gridbased-row0" && (argc >= 6 && argc <= 8)) {
            const std::string_view route_name(argv[5]);
            const std::string_view shape(argc >= 7 ? argv[6] : "aligned");
            const std::string_view arm(argc == 8 ? argv[7] : "");
            const bool vector_arm = arm == "composed" || arm == "vector-only";
            const bool mn = shape.starts_with("mn-");
            const bool mk = shape.starts_with("mk-");
            const bool kk = shape.starts_with("kk-");
            const bool width_fixture = mn || mk || kk || shape == "full-cd" || shape == "aligned-n-edge-cd" || shape == "odd-cd";
            const bool footprint = width_fixture || shape == "aligned-n-edge" || (shape == "edge" && !arm.empty());
            if (footprint && !vector_arm && arm != "clipped" && arm != "stock" && arm != "native")
                throw std::invalid_argument("invalid row0 comparison arm");
            if (argc == 8 && !footprint)
                throw std::invalid_argument("row0 Tensor DMA arm requires a footprint fixture");
            const bool mixed = shape == "mixed" || shape == "mixed-cd";
            if (route_name != "packed" && route_name != "external")
                throw std::invalid_argument("expected packed or external grouped arguments");
            const auto& experiment = kk ? k1_bench::gfx1250_gridbased_row0_kk
                : mk ? k1_bench::gfx1250_gridbased_row0_mk
                : mn ? k1_bench::gfx1250_gridbased_row0_mn : k1_bench::gfx1250_gridbased_row0;
            std::span<const k0_bench::workload> workloads;
            bool device_alpha = false, keep_zero_device_operands = false;
            if (mn || mk || kk) {
                const auto selected = std::ranges::find(experiment.cases, shape, &k1_bench::register128_case::name);
                if (selected == experiment.cases.end())
                    throw std::invalid_argument("unknown typed row0 fixture");
                workloads = selected->workloads;
                device_alpha = selected->device_alpha;
                keep_zero_device_operands = selected->keep_zero_device_operands;
            } else if (shape == "full-cd")
                workloads = k1_bench::gfx1250_gridbased_row0_full_cd;
            else if (shape == "aligned-n-edge-cd")
                workloads = k1_bench::gfx1250_gridbased_row0_aligned_n_edge_cd;
            else if (shape == "aligned-n-edge" || shape == "odd-cd")
                workloads = k1_bench::gfx1250_gridbased_row0_odd_cd;
            else if (shape == "aligned-cd" || shape == "shifted-cd")
                workloads = k1_bench::gfx1250_gridbased_row0_aligned_cd;
            else if (shape == "mixed-cd")
                workloads = k1_bench::gfx1250_gridbased_row0_mixed_cd;
            else if (shape == "no-c")
                workloads = k1_bench::gfx1250_gridbased_row0_no_c;
            else if (shape == "aligned" || shape == "edge" || shape == "mixed")
                workloads = experiment.cases[mixed ? 2 : shape == "aligned" ? 0 : 1].workloads;
            else
                throw std::invalid_argument("expected aligned, edge, mixed, aligned-cd, shifted-cd, mixed-cd or no-c");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            const auto& kernel = experiment.kernel;
            const bool zero = kk && shape.ends_with("-zero");
            check_grouped(argv[1], argv[2], argv[3], workloads, route, {
                .mode = zero ? grouped_case::zero_device_alpha
                             : mixed ? grouped_case::mixed_epilogues : grouped_case::gemm,
                .high_addresses = footprint, .collect_metrics = true, .tile = kernel.tile,
                .operands = kernel.operands,
                .workgroup_word = kernel.workgroup_word(experiment.replay_compute_units),
                .verify_record_workspace = true,
                .operand_padding = kk && arm != "native" ? k1_bench::operand_slack{} : kernel.writer_slack,
                .verify_output_bytes = true, .stagger_word = kernel.stagger_word, .threads = kernel.threads,
                .device_scalar_alpha = device_alpha,
                .expect_tensor_b = !zero && footprint && arm != "native" ? std::optional<bool>{true} : std::nullopt,
                .tensor_panel_rows = 128, .tensor_pair = true,
                .clipped_k_panel = arm == "clipped" || arm == "composed",
                .clipped_spatial_panel = arm == "clipped" || arm == "composed",
                .wave_fragments = {8, 4}, .matrix_allocation_bytes = 0x80000,
                .shift_output_base = shape == "shifted-cd",
                .check_row0_output = !zero && vector_arm && (width_fixture || shape == "edge"),
                .keep_zero_device_operands = keep_zero_device_operands,
            });
            return 0;
        }
        if (command == "--gfx1250-tdm-clipped-k" && (argc == 7 || argc == 8)) {
            const std::string_view route_name(argv[5]), kind(argv[6]);
            const bool timed_only = argc == 8 && std::string_view(argv[7]) == "--timed-only";
            if ((argc == 8 && !timed_only) || (route_name != "packed" && route_name != "external") ||
                (kind != "real" && kind != "native" && kind != "scalar"))
                throw std::invalid_argument("expected packed or external and real, native or scalar");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            constexpr std::array fixtures{
                k1_bench::gfx1250_gridbased_clipped_k_workloads[0],
                k0_bench::workload{"two-active-tail-slices", 32, 32, 289, 1, 4, 0, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"short-without-head", 32, 32, 31, 1, 0, 0, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"odd-A-pitch", 32, 32, 257, 1, 0, 0, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"shifted-B-pointer", 32, 32, 257, 1, 4, 0, 0, 1, 0.25f, 0.5f},
                k0_bench::workload{"spatial-edge", 31, 29, 257, 1, 4, 0, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"null-operands", 32, 32, 257, 1, 4, 0, 0, 0, 0.0f, 0.0f},
            };
            constexpr auto profile = k1_bench::gfx1250_gridbased_grouped.kernel;
            const auto workloads = timed_only ? std::span<const k0_bench::workload>(k1_bench::gfx1250_gridbased_clipped_k_workloads)
                : std::span<const k0_bench::workload>(fixtures);
            check_grouped(argv[1], argv[2], argv[3], workloads, route, {
                .mode = timed_only ? grouped_case::gemm : grouped_case::mixed_epilogues,
                .high_addresses = true, .collect_metrics = true,
                .tile = profile.tile, .output = matrix_storage::f16,
                .workgroup_word = profile.workgroup_word(k1_bench::gfx1250_gridbased_compute_units),
                .verify_record_workspace = true,
                .operand_padding = kind == "native" ? profile.writer_slack : k1_bench::operand_slack{},
                .verify_output_bytes = true, .stagger_word = profile.stagger_word, .threads = profile.threads,
                .expect_tensor_b = kind == "real" ? std::optional<bool>{true} : std::nullopt,
                .tensor_panel_rows = 256, .tensor_pair = true, .clipped_k_panel = kind == "real",
            });
            return 0;
        }
        if (command == "--gfx1250-tdm-clipped-spatial" && (argc >= 9 && argc <= 11)) {
            const auto operands = parse_operand_layout(argc >= 10 ? argv[9] : "default");
            const std::string_view route_name(argv[5]), dimensions(argv[6]), kind(argv[7]), mixture(argv[8]);
            const bool fp32 = argc == 11 && std::string_view(argv[10]) == "f32";
            const bool b_k = operands.b == contiguous_axis::reduction;
            const bool device_alpha = mixture.starts_with("device-");
            const bool zero = mixture == "device-zero";
            const bool null = mixture == "device-null";
            const bool mixed = mixture == "mixed";
            if ((route_name != "packed" && route_name != "external") || (dimensions != "n" && dimensions != "mn") ||
                (kind != "spatial" && kind != "clipped-k" && kind != "stock" && kind != "native") ||
                (mixture != "exact" && !mixed && mixture != "device-alpha" && !zero && !null) ||
                (argc == 11 && !fp32) || (device_alpha && (!fp32 ||
                    operands != parse_operand_layout("b-k") || dimensions != "mn")) ||
                (null && kind == "native"))
                throw std::invalid_argument("invalid grouped clipped Tensor DMA fixture");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            const bool spatial = kind == "spatial";
            const auto& n_edge = b_k ? k1_bench::gfx1250_gridbased_spatial_kk_n_edge
                                    : k1_bench::gfx1250_gridbased_spatial_n_edge;
            const auto first = zero || null ? k1_bench::gfx1250_gridbased_host_alpha_mixed.back()
                : dimensions == "mn" ? k1_bench::gfx1250_gridbased_spatial_mn_corner.front() : n_edge.front();
            const std::array fixtures{
                first,
                k0_bench::workload{"edge-odd-b", 32, 33, 256, 1, 0, 3, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"edge-shifted-a", 32, 33, 256, 1, 0, b_k ? 0u : 4u, 1, 0, 0.25f, 0.5f},
                k0_bench::workload{"edge-null-abc", 33, 33, 257, 1, 4, 4, 0, 0, 0.0f, 0.0f},
            };
            const auto inputs = std::span<const k0_bench::workload>(fixtures).first(mixed ? fixtures.size() : 1);
            constexpr auto profile = k1_bench::gfx1250_gridbased_grouped.kernel;
            check_grouped(argv[1], argv[2], argv[3], inputs, route, {
                .mode = null ? grouped_case::null_device_alpha : zero ? grouped_case::zero_device_alpha
                    : mixed ? grouped_case::mixed_epilogues : grouped_case::gemm,
                .high_addresses = true, .collect_metrics = true, .tile = profile.tile,
                .operands = operands, .output = fp32 ? matrix_storage::f32 : matrix_storage::f16,
                .workgroup_word = profile.workgroup_word(k1_bench::gfx1250_gridbased_compute_units),
                .verify_record_workspace = true,
                .operand_padding = kind == "native" ? profile.writer_slack : k1_bench::operand_slack{},
                .verify_output_bytes = true, .stagger_word = profile.stagger_word, .threads = profile.threads,
                .device_scalar_alpha = device_alpha,
                .expect_tensor_b = kind == "native" ? std::nullopt : std::optional<bool>{true},
                .tensor_panel_rows = 256, .tensor_pair = true,
                .clipped_k_panel = spatial || kind == "clipped-k", .clipped_spatial_panel = spatial,
            });
            return 0;
        }
        const bool half_throughput = command == "--gfx1250-gridbased-hhs-throughput";
        if ((command == "--gfx1250-gridbased-throughput" || half_throughput) && (argc == 6 || argc == 7 || argc == 8)) {
            const std::string_view route_name(argv[5]);
            const std::string_view variant(argc >= 7 ? argv[6] : "");
            const bool double_bank = variant == "tensor-pair-double";
            const bool panels = variant == "tensor-pair" || double_bank;
            const auto operands = argc == 8 ? std::string_view(argv[7]) : panels ? "default" : variant;
            const bool a_contiguous_m = operands == "a-free" || operands == "a-free-b-k";
            const bool alternate = operands == "b-k" || a_contiguous_m;
            if ((route_name != "packed" && route_name != "external") ||
                (argc == 7 && !panels && !alternate) || (argc == 8 && (!panels || !alternate)) ||
                (double_bank && (half_throughput || a_contiguous_m)))
                throw std::invalid_argument("expected packed or external grouped arguments");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            constexpr auto profile = k1_bench::gfx1250_gridbased_throughput.kernel;
            check_grouped(argv[1], argv[2], argv[3], k1_bench::gfx1250_gridbased_throughput_workloads, route, {
                .collect_metrics = true, .tile = profile.tile,
                .operands = parse_operand_layout(alternate ? operands : "default"),
                .output = half_throughput ? matrix_storage::f16 : matrix_storage::f32,
                .workgroup_word = profile.workgroup_word(k1_bench::gfx1250_gridbased_compute_units),
                .verify_record_workspace = true, .operand_padding = profile.writer_slack,
                .verify_output_bytes = true, .stagger_word = profile.stagger_word, .threads = profile.threads,
                .expect_tensor_b = panels ? std::optional<bool>{true} : std::nullopt,
                .tensor_panel_rows = panels ? 256u : 32u, .tensor_pair = panels, .tensor_double_bank = double_bank,
                .matrix_allocation_bytes = 0x100000,
            });
            return 0;
        }
        if (command == "--gfx1250-gridbased-depth-holdouts" && argc == 7) {
            const std::string_view route_name(argv[5]), fixture(argv[6]);
            if ((route_name != "packed" && route_name != "external") ||
                (fixture != "k-tail" && fixture != "unaligned-a" && fixture != "unaligned-b" && fixture != "far-tiles"))
                throw std::invalid_argument("expected a grouped route and a depth-block holdout");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            constexpr std::array tail{
                k0_bench::workload{"complete-matrix-steps-in-depth-tail", 32, 32, 352, 1, 0, 0, 0, 0, 0.5f, 0.25f},
                k0_bench::workload{"partial-matrix-step-in-depth-tail", 32, 32, 353, 1, 7, 0, 0, 0, 0.25f, 0.5f},
            };
            constexpr std::array odd_a{
                k0_bench::workload{"odd-A-stride-full-depth", 32, 32, 1024, 1, 1, 0, 0, 0, 0.5f, 0.25f},
            };
            constexpr std::array odd_b{
                k0_bench::workload{"odd-B-stride-full-depth", 32, 32, 1024, 1, 0, 1, 0, 0, 0.5f, 0.25f},
            };
            constexpr std::array far_tiles{
                k0_bench::workload{"two-by-two-full-tiles", 64, 64, 512, 1, 0, 0, 0, 0, 0.5f, 0.25f},
            };
            const auto workloads = fixture == "far-tiles" ? std::span<const k0_bench::workload>(far_tiles) :
                fixture == "k-tail" ? std::span<const k0_bench::workload>(tail) :
                fixture == "unaligned-a" ? std::span<const k0_bench::workload>(odd_a) :
                                           std::span<const k0_bench::workload>(odd_b);
            constexpr auto profile = k1_bench::gfx1250_gridbased_grouped.kernel;
            check_grouped(argv[1], argv[2], argv[3], workloads, route, {
                .collect_metrics = true, .tile = profile.tile,
                .workgroup_word = profile.workgroup_word(k1_bench::gfx1250_gridbased_compute_units),
                .verify_record_workspace = true, .operand_padding = profile.writer_slack,
                .verify_output_bytes = true, .stagger_word = profile.stagger_word, .threads = profile.threads,
            });
            return 0;
        }
        if (command == "--gfx1250-gridbased-grouped" && (argc == 8 || argc == 9)) {
            const std::string_view format(argv[6]), route_name(argv[7]);
            if ((format != "f16" && format != "f32") || (route_name != "external" && route_name != "packed"))
                throw std::invalid_argument("expected f16 or f32 and packed or external grouped arguments");
            const auto output = format == "f16" ? matrix_storage::f16 : matrix_storage::f32;
            const auto route = route_name == "external" ? k1_bench::route::external : k1_bench::route::packed;
            const auto& profile = k1_bench::gfx1250_gridbased_grouped.kernel;
            const std::array extended{
                k1_bench::gfx1250_gridbased_exact[0], k1_bench::gfx1250_gridbased_exact[1],
                k1_bench::gfx1250_gridbased_edge[0],
            };
            const std::string_view variant(argc == 9 ? argv[8] : "exact");
            const bool double_bank = variant == "tensor-pair-double" || variant == "tensor-pair-double-high"
                || variant == "tensor-pair-double-device";
            const bool tensor_pair = variant == "tensor-pair" || variant == "tensor-pair-high"
                || variant == "tensor-pair-device" || variant == "tensor-pair-mixed" || double_bank;
            const bool tensor_mixed = variant == "tensor-pair-mixed" || variant == "tensor-pair-native-mixed";
            const std::string_view layout(argv[5]);
            const bool a_contiguous_m = layout == "a-free" || layout == "a-free-b-k";
            const bool device_mixed = (variant == "hhs-device-mixed" && output == matrix_storage::f16)
                || (variant == "m-contiguous-device-mixed" && a_contiguous_m && output == matrix_storage::f32);
            const bool tensor_pair_fixture = variant.starts_with("tensor-pair");
            const bool tensor_depth = variant == "tensor-depth" || variant == "tensor-high-depth" ||
                variant == "tensor-pair-b" || tensor_pair;
            const bool tensor_high = variant == "tensor-high-b" || variant == "tensor-high-depth" ||
                variant == "tensor-pair-high" || variant == "tensor-pair-double-high";
            const bool tensor_exact = variant == "tensor-b" || tensor_depth || tensor_high;
            const bool tensor_native = variant == "tensor-native" || variant == "tensor-pair-native"
                || variant == "tensor-pair-native-device" || variant == "tensor-pair-native-mixed";
            const bool tensor = tensor_exact || tensor_native || variant == "tensor-control" || variant == "tensor-pair-control";
            const std::array tensor_fixtures{
                k0_bench::workload{"multiple M/N/K origins", 64, 64, 512, 1, tensor_pair_fixture ? 8u : 0u, 8, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"strided batches", 32, 64, 256, 3, 0, 8, 0, 0, 0.5f, 0.25f},
                k0_bench::workload{"K tail", 32, 32, 257, 1, 0, 0, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"N edge alongside full tile", 32, 33, 256, 1, 0, 4, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"M edge without full tile", 31, 32, 256, 1, 0, 0, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"odd B stride", 32, 32, 256, 1, 0, 1, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"shifted B pointer", 32, 32, 256, 1, 0, 0, 0, 1, 0.25f, 0.5f},
                k0_bench::workload{"zero alpha", 32, 32, 256, 1, 0, 0, 0, 0, 0.25f, 0},
                k0_bench::workload{"odd A stride", 32, 32, 256, 1, 1, 0, 0, 0, 0.25f, 0.5f},
                k0_bench::workload{"shifted A pointer", 32, 32, 256, 1, 0, 0, 1, 0, 0.25f, 0.5f},
            };
            const bool profile_deep = variant == "profile-deep", profile_edge = variant == "profile-edge";
            const bool rejected = variant == "reject" || variant == "profile-reject";
            if (variant != "exact" && variant != "extended" && !rejected && variant != "device" &&
                variant != "mixed" && !profile_deep && !profile_edge && !tensor && !device_mixed)
                throw std::invalid_argument("unknown gfx1250 GridBased grouped fixture");
            const bool hhs_pair = output == matrix_storage::f16 && (variant == "tensor-pair"
                || variant == "tensor-pair-high" || variant == "tensor-pair-mixed"
                || variant == "tensor-pair-native" || variant == "tensor-pair-native-mixed");
            if (tensor && ((output != matrix_storage::f32 && !hhs_pair) ||
                (a_contiguous_m && (double_bank || variant.ends_with("-device"))) ||
                (layout != "default" && !((layout == "b-k" || a_contiguous_m) && (tensor_pair || tensor_native)))))
                throw std::invalid_argument("Tensor DMA fixture requires a supported grouped layout and stage");
            std::span<const k0_bench::workload> fixture;
            if (tensor)
                fixture = tensor_pair_fixture ? std::span<const k0_bench::workload>{tensor_fixtures}
                                              : std::span<const k0_bench::workload>{tensor_fixtures}.first(8);
            else if (device_mixed)
                fixture = k1_bench::gfx1250_gridbased_host_alpha_mixed;
            else if (profile_deep)
                fixture = k1_bench::gfx1250_gridbased_deep;
            else if (profile_edge)
                fixture = k1_bench::gfx1250_gridbased_edge;
            else if (rejected || variant == "exact")
                fixture = k1_bench::gfx1250_gridbased_exact;
            else
                fixture = extended;
            std::mt19937 fractional(1673);
            check_grouped(argv[1], argv[2], argv[3], fixture, route, {
                .mode = rejected ? grouped_case::unsupported_split :
                    variant == "mixed" || tensor_mixed || device_mixed
                        ? grouped_case::mixed_epilogues : grouped_case::gemm,
                .fractional_rng = tensor_mixed ? &fractional : nullptr,
                .high_addresses = tensor_high,
                .collect_metrics = profile_deep || profile_edge || variant == "profile-reject" || tensor || device_mixed,
                .tile = profile.tile, .operands = parse_operand_layout(argv[5]), .output = output,
                .workgroup_word = profile.workgroup_word(k1_bench::gfx1250_gridbased_compute_units),
                .verify_record_workspace = true, .operand_padding = profile.writer_slack,
                .verify_output_bytes = true, .stagger_word = profile.stagger_word,
                .threads = profile.threads, .device_scalar_alpha = variant == "device" || variant.ends_with("-device"),
                .expect_tensor_b = tensor && !tensor_native
                    ? std::optional<bool>{tensor_exact} : std::nullopt,
                .tensor_panel_rows = tensor_depth ? 256u : 32u,
                .tensor_pair = tensor_pair,
                .tensor_double_bank = double_bank,
            });
            return 0;
        }
        if ((command == "--row641" || command == "--row641-reject") && argc >= 8) {
            const std::string_view pitch_a(argv[6]), pitch_b(argv[7]);
            const auto tree = std::string_view(argv[5]) == "tree";
            scout_row641(argv[1], argv[2], argv[3], argc == 9 ? argv[8] : nullptr, tree ? 5u : std::stoul(argv[5]),
                         tree, pitch_a == "padded", pitch_b == "padded", command == "--row641-reject");
            return 0;
        }
        if ((command == "--row641-converter" || command == "--row641-converter-reject") && argc == 5) {
            scout_row641_converter(argv[1], argv[2], argv[3], command == "--row641-converter-reject");
            return 0;
        }
        if (command == "--gfx1250-row30-grid256-compact" && (argc == 6 || argc == 7)) {
            const auto prefix = std::string_view(argv[5]);
            unsigned groups = 0;
            const auto [end, error] = std::from_chars(prefix.data(), prefix.data() + prefix.size(), groups);
            const bool map_flags = argc == 7 && std::string_view(argv[6]) == "--map-flags";
            if (error != std::errc{} || end != prefix.data() + prefix.size() || (argc == 7 && !map_flags))
                throw std::invalid_argument("row30 replay expects a numeric prefix and optional --map-flags");
            check_gfx1250_row30(argv[1], argv[2], argv[3], groups, map_flags, false);
            return 0;
        }
        if (command == "--gfx1250-row30-grid256-compact-reject" && argc == 5) {
            check_gfx1250_row30(argv[1], argv[2], argv[3], 1, false, true);
            return 0;
        }
        if (argc == 5) {
            namespace row = k0_bench::gfx1250_row39;
            const bool reject = command.ends_with("-reject");
            const auto mode = reject ? command.substr(0, command.size() - 7) : command;
            if (mode == "--gfx1250-row39-grid85-compact" || mode == "--gfx1250-row39-grid128-compact") {
                const auto route = mode == "--gfx1250-row39-grid85-compact" ? row::tree : row::whole;
                check_gfx1250_row39(argv[1], argv[2], argv[3], route, reject);
                return 0;
            }
        }

        if (argc == 5) {
            const bool reject = command.ends_with("-reject");
            const auto mode = reject ? command.substr(0, command.size() - 7) : command;
            if (mode.ends_with("-converter")) {
                const auto* launch = k0_bench::gfx1250_row246::find_parallel_profile(mode.substr(0, mode.size() - 10));
                if (launch && (launch->split_count() == 8 || launch->split_count() == 17)) {
                    check_gfx1250_row246_converter(argv[1], argv[2], argv[3], reject, *launch);
                    return 0;
                }
            }
        }
        if (argc == 5 || argc == 6) {
            namespace row246 = k0_bench::gfx1250_row246;
            const bool reject = command.ends_with("-reject");
            const bool zero = command.ends_with("-zero-alpha");
            const bool prefixes = command.ends_with("-prefixes");
            const auto suffix = reject ? 7u : zero ? 11u : prefixes ? 9u : 0u;
            const auto name = command.substr(0, command.size() - suffix);
            row246_parallel_check test;
            const auto* launch = row246::find_parallel_profile(name);
            if (launch && (zero ? argc == 6 : !(reject || prefixes) || argc == 5)) {
                const auto run = [&](const auto& options) {
                    auto shape = *launch;
                    for (const auto dense : row246::operand_stride_cases(*launch)) {
                        shape.dense_operands = dense;
                        check_gfx1250_row246_parallel(argv[1], argv[2], argv[3], argc == 6 ? argv[5] : nullptr,
                                                     shape, options);
                    }
                };
                test.reject_invalid = reject;
                if (zero) {
                    for (float alpha : {0.0f, -0.0f}) {
                        test.alpha = alpha;
                        run(test);
                    }
                } else if (prefixes && (launch->tail_k || launch->schedule.workgroups > launch->split_count())) {
                    const auto stride = launch->tail_k ? 1 : launch->split_count();
                    for (unsigned groups = 1; groups <= launch->schedule.workgroups; groups += stride) {
                        test.active_groups = groups;
                        run(test);
                    }
                } else if (!prefixes) {
                    run(test);
                } else {
                    throw std::invalid_argument("row246 prefixes require multiple tiles or an uneven K split");
                }
                return 0;
            }
        }
        struct row246_equality_replay {
            std::string_view mode;
            unsigned grid;
            equality_peer_buffers buffers = equality_peer_buffers::mapped;
            bool invalid_a_stride = false;
        };
        constexpr std::array equality_profiles{
            row246_equality_replay{"--gfx1250-row246-equality-grid3", 3},
            row246_equality_replay{"--gfx1250-row246-equality-default-96", 96},
            row246_equality_replay{"--gfx1250-row246-equality-default-96-reject", 96, equality_peer_buffers::mapped, true},
            row246_equality_replay{"--gfx1250-row246-equality-no-workspace", 4096, equality_peer_buffers::unmapped},
            row246_equality_replay{"--gfx1250-row246-equality-no-workspace-null-synchronizer", 4096,
                                   equality_peer_buffers::null_synchronizer},
            row246_equality_replay{"--gfx1250-row246-equality-no-workspace-reject-null-synchronizer", 4096,
                                   equality_peer_buffers::reject_null_synchronizer},
            row246_equality_replay{"--gfx1250-row246-equality-grid2", 2},
            row246_equality_replay{"--gfx1250-row246-equality-grid2-unmapped", 2, equality_peer_buffers::unmapped},
            row246_equality_replay{"--gfx1250-row246-equality-grid2-null-synchronizer", 2, equality_peer_buffers::null_synchronizer},
            row246_equality_replay{"--gfx1250-row246-equality-grid2-reject-null-synchronizer", 2,
                                   equality_peer_buffers::reject_null_synchronizer},
            row246_equality_replay{"--gfx1250-row246-equality-reject", 3, equality_peer_buffers::mapped, true},
        };
        if (argc == 5) {
            const auto fixture = std::ranges::find(equality_profiles, command, &row246_equality_replay::mode);
            if (fixture != equality_profiles.end()) {
                check_gfx1250_static_row246_equality(argv[1], argv[2], argv[3], fixture->grid,
                                                     fixture->invalid_a_stride, fixture->buffers);
                return 0;
            }
        }
        struct static_cross_tile_replay {
            std::string_view mode;
            unsigned m, n, k;
            bool rejects = false;
            unsigned grid = 3;
            bool row246 = false;
        };
        constexpr std::array cross_tile_profiles{
            static_cross_tile_replay{"--gfx1250-static-row26-cross-tile", 128, 32, 256},
            static_cross_tile_replay{"--gfx1250-static-row26-cross-tile-edge", 97, 32, 256},
            static_cross_tile_replay{"--gfx1250-static-row26-cross-tile-reject", 128, 32, 256, true},
            static_cross_tile_replay{"--gfx1250-static-row26-cross-tile-k-tail", 128, 32, 209},
            static_cross_tile_replay{"--gfx1250-static-row26-cross-tile-n-tail", 128, 29, 256},
            static_cross_tile_replay{"--gfx1250-static-row26-cross-tile-kn-tail", 128, 29, 209},
            static_cross_tile_replay{"--gfx1250-static-row26-cross-tile-kn-tail-reject", 128, 29, 209, true},
            static_cross_tile_replay{"--gfx1250-static-row26-mixed-whole", 192, 32, 256, false, 2},
            static_cross_tile_replay{"--gfx1250-static-row26-mixed-whole-reject", 192, 32, 256, true, 2},
            static_cross_tile_replay{"--gfx1250-static-row246-cross-tile", 64, 32, 256, false, 3, true},
            static_cross_tile_replay{"--gfx1250-static-row246-cross-tile-edge", 49, 32, 256, false, 3, true},
            static_cross_tile_replay{"--gfx1250-static-row246-cross-tile-reject", 49, 32, 256, true, 3, true},
            static_cross_tile_replay{"--gfx1250-static-row246-cross-tile-k-tail", 64, 32, 209, false, 3, true},
            static_cross_tile_replay{"--gfx1250-static-row246-cross-tile-n-tail", 64, 29, 256, false, 3, true},
            static_cross_tile_replay{"--gfx1250-static-row246-cross-tile-kn-tail", 64, 29, 209, false, 3, true},
            static_cross_tile_replay{"--gfx1250-static-row246-cross-tile-kn-tail-reject", 64, 29, 209, true, 3, true},
            static_cross_tile_replay{"--gfx1250-static-row246-mixed-whole", 96, 32, 256, false, 2, true},
            static_cross_tile_replay{"--gfx1250-static-row246-mixed-whole-reject", 96, 32, 256, true, 2, true},
        };
        if (argc == 5) {
            const auto fixture = std::ranges::find(cross_tile_profiles, command, &static_cross_tile_replay::mode);
            if (fixture != cross_tile_profiles.end()) {
                check_gfx1250_static_cross_tile(argv[1], argv[2], argv[3], fixture->m, fixture->n, fixture->k,
                                                     fixture->grid, fixture->rejects, fixture->row246);
                return 0;
            }
        }
        if (argc == 5 && (command == "--gfx1250-static-row246" || command == "--gfx1250-static-row246-reject")) {
            check_gfx1250_static_row26(argv[1], argv[2], argv[3], 2, command.ends_with("-reject"), true);
            return 0;
        }
        if (argc == 5 && (command == "--gfx1250-static-row26" || command == "--gfx1250-static-row26-reject" ||
                          command == "--gfx1250-static-row26-three" || command == "--gfx1250-static-row26-three-reject")) {
            const auto grid = command.find("-three") != std::string_view::npos ? 3u : 2u;
            check_gfx1250_static_row26(argv[1], argv[2], argv[3], grid, command.ends_with("-reject"));
            return 0;
        }
        if ((argc == 6 || argc == 7 || argc == 8) &&
            (command == "--gfx90a-k1-compact" || command == "--gfx942-k1-compact")) {
            const bool gfx942 = command == "--gfx942-k1-compact";
            const std::string_view cd(argv[5]);
            if (cd != "f16" && cd != "f32")
                throw std::invalid_argument("Compact K1 expects f16 or f32 C/D");
            const std::string_view layout = argc >= 7 ? argv[6] : gfx942 ? "a-free-b-k" : "b-k";
            const std::string_view shape = argc == 8 ? argv[7] : "32x32";
            const bool supported = shape == "32x32" ||
                (gfx942 && (shape == "32x16" || shape == "16x16" || shape == "64x16" || shape == "16x64"));
            if (!supported)
                throw std::invalid_argument("Unsupported compact K1 macro tile for target");
            const auto tile = k1_replay_tile(shape, gfx942);
            if ((gfx942 && layout != "a-free-b-k") ||
                (layout != "b-k" && layout != "a-free" && layout != "a-free-b-k"))
                throw std::invalid_argument("Unsupported compact K1 operand layout for target");
            check_compact_k1(argv[1], argv[2], argv[3], parse_precision("f16", cd).output,
                             parse_operand_layout(layout), gfx942 ? ROCJITSU_CODE_TARGET_GFX942 : ROCJITSU_CODE_TARGET_GFX90A,
                             tile);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--gfx90a-k1-hhs-workspace") {
            check_gfx90a_k1_hhs_workspace(argv[1], argv[2], argv[3]);
            return 0;
        }

        if (argc == 10 && std::string_view(argv[4]) == "--gfx942-hhs-depth128") {
            const auto rows = static_cast<unsigned>(std::stoul(argv[5]));
            const auto columns = static_cast<unsigned>(std::stoul(argv[6]));
            const auto request = tensilelite::app::k0_gfx942_mfma16_request(rows, columns, 128);
            if (!request || !tensilelite::app::is_gfx942_hhs_depth128_solution(request->solution_index))
                throw std::invalid_argument("expected a named HHS DepthU128 tile");
            check_gfx942_depth128_hhs(argv[1], argv[2], argv[3],
                {rows, columns, request->options->max_workgroup_size},
                static_cast<unsigned>(std::stoul(argv[7])), static_cast<unsigned>(std::stoul(argv[8])), argv[9]);
            return 0;
        }

        const auto k1_tile = [](std::string_view shape) {
            return k1_bench::gfx1250_tiles[k1_bench::gfx1250_tile_index(shape)];
        };
        if (argc == 7 && std::string_view(argv[4]) == "--gfx90a-k1-route-profile") {
            const std::string_view route_name(argv[5]), fixture(argv[6]);
            if (route_name != "packed" && route_name != "external")
                throw std::invalid_argument("expected packed or external K1 route");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            std::span<const k0_bench::workload> records;
            auto reordered = k1_bench::ordered_skewed_workloads(
                fixture.starts_with("skewed-") ? fixture.substr(7) : "original");
            if (fixture == "standard") {
                records = k1_bench::workloads;
            } else if (fixture == "skewed" || fixture == "skewed-largest-first" ||
                       fixture == "skewed-smallest-first") {
                records = reordered;
            } else {
                throw std::invalid_argument("expected standard, skewed, skewed-largest-first, or skewed-smallest-first");
            }
            check_grouped(argv[1], argv[2], argv[3], records, route,
                          {.high_addresses = true, .collect_metrics = true,
                           .target = ROCJITSU_CODE_TARGET_GFX90A});
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--gfx90a-k1-route-grid") {
            constexpr auto tile = k1_bench::config.macro_tile;
            constexpr auto target = ROCJITSU_CODE_TARGET_GFX90A;
            check_grouped_record_boundaries(argv[1], argv[2], argv[3], tile, target);
            check_grouped_mapping(argv[1], argv[2], argv[3], tile, target);
            check_late_grouped_mapping(argv[1], argv[2], argv[3], tile, target);
            return 0;
        }
        const auto mode = argc >= 5 ? std::string_view(argv[4]) : std::string_view{};
        if (argc >= 5 && argc <= 8 && mode == "--gfx950-stream-k-b-alignment") {
            const std::string_view precision = argc >= 6 ? argv[5] : "hss";
            k0_bench::stream_k::matrix_formats formats{};
            if (precision == "hhs")
                formats.output = tensilelite::kernel::cd_format::f16;
            else if (precision == "bss")
                formats.inputs = tensilelite::codegen::k0_output_format::bf16;
            else if (precision != "hss")
                throw std::invalid_argument("expected hss, hhs or bss B-alignment replay");
            operand_layout operands{};
            std::optional<std::size_t> alignment_case;
            if (argc >= 7) {
                const std::string_view axes = argv[6];
                if ((precision != "hss" && precision != "bss") ||
                    (axes != "mn" && axes != "mk" && axes != "kk"))
                    throw std::invalid_argument("Expected hss or bss with mn, mk or kk for alternate B-alignment replay");
                if (axes != "kk")
                    operands.a = contiguous_axis::free;
                if (axes != "mn")
                    operands.b = contiguous_axis::reduction;
                if (argc == 8) {
                    const std::string_view name = argv[7];
                    if (name != "odd-pitch" && name != "shifted-base")
                        throw std::invalid_argument("Expected odd-pitch or shifted-base");
                    alignment_case = name == "odd-pitch" ? 0 : 1;
                }
            }
            check_gfx950_stream_k_device_catalog(argv[1], argv[2], argv[3], "180-32x64-hss-kn",
                                                formats, operands, alignment_case);
            return 0;
        }
        if (argc == 6 && mode == "--gfx950-stream-k-device-catalog") {
            check_gfx950_stream_k_device_catalog(argv[1], argv[2], argv[3], argv[5]);
            return 0;
        }
        const auto stream_k_geometry = [](std::string_view tile) {
            auto geometry = k0_bench::stream_k::geometry;
            if (tile == "32x64") {
                geometry.rows = 32;
                geometry.columns = 64;
            } else if (tile == "32") geometry.rows = 32;
            else if (tile == "64") geometry.rows = 64;
            else if (tile == "96") geometry.rows = 96;
            else if (tile == "128") geometry.rows = 128;
            else throw std::invalid_argument("expected 32, 64, 96 or 128 Stream-K rows, or a 32x64 tile");
            return geometry;
        };
        if ((argc == 6 && mode == "--gfx950-stream-k-bbs-row181") ||
            (argc == 7 && mode == "--gfx950-stream-k-bbs-layout")) {
            const std::string_view axes = argc == 6 ? "kn" : argv[5];
            const std::string_view check = argv[argc - 1];
            if (axes != "kn" && axes != "kk" && axes != "mk" && axes != "mn")
                throw std::invalid_argument("expected BBS operand layout kn, kk, mk or mn");
            const operand_layout operands{axes[0] == 'm' ? contiguous_axis::free : contiguous_axis::reduction,
                                          axes[1] == 'k' ? contiguous_axis::reduction : contiguous_axis::free};
            const auto geometry = stream_k_geometry("32");
            constexpr auto storage = matrix_storage::bf16;
            if (check == "epilogue")
                check_gfx950_stream_k_epilogue(argv[1], argv[2], argv[3], "split4-depth128",
                    geometry, storage, storage, false, operands);
            else if (check == "parts" || check == "markers" || check == "mixed" || check == "mixed-reject" ||
                     check == "mixed-markers" || check == "mixed-null-c" || check == "mixed-malformed" ||
                     check == "null-c" || check == "negative-zero-null-c" || check == "negative")
                check_gfx950_stream_k_parts(argv[1], argv[2], argv[3],
                    check == "negative" || check == "mixed-reject" || check == "mixed-malformed",
                    check.starts_with("mixed"), 4, 128, false, geometry, check.ends_with("markers"), storage, storage,
                    operands, false, check.ends_with("null-c"), check == "negative-zero-null-c" ? -0.0f : 0.0f,
                    check == "mixed-malformed");
            else
                throw std::invalid_argument("expected parts, markers, mixed, mixed-markers, mixed-null-c, "
                                            "mixed-reject, mixed-malformed, null-c, negative-zero-null-c, negative or epilogue");
            return 0;
        }
        const bool layout_n32 = argc == 9 && mode == "--gfx950-stream-k-n32-layout";
        const bool layout_n64 = argc == 8 && mode == "--gfx950-stream-k-32x64-layout";
        if (layout_n32 || layout_n64) {
            const std::string_view tile = layout_n32 ? argv[5] : "32x64";
            const std::string_view precision = argv[argc - 3], axes = argv[argc - 2], check = argv[argc - 1];
            if ((layout_n32 && tile != "32" && tile != "96") || (precision != "hss" && precision != "bss") ||
                (axes != "kn" && axes != "kk" && axes != "mn" && axes != "mk") ||
                (check != "parts" && check != "markers" && check != "epilogue" && check != "rejections" &&
                 (!layout_n32 || (check != "mixed" && check != "mixed-markers"))))
                throw std::invalid_argument(layout_n32
                    ? "expected --gfx950-stream-k-n32-layout 32|96 hss|bss kn|kk|mn|mk "
                      "parts|markers|epilogue|rejections|mixed|mixed-markers"
                    : "expected --gfx950-stream-k-32x64-layout hss|bss kn|kk|mn|mk parts|markers|epilogue|rejections");
            const auto geometry = stream_k_geometry(tile);
            const auto storage = precision == "bss" ? matrix_storage::bf16 : matrix_storage::f16;
            const operand_layout operands{axes[0] == 'm' ? contiguous_axis::free : contiguous_axis::reduction,
                                          axes[1] == 'k' ? contiguous_axis::reduction : contiguous_axis::free};
            if (check == "epilogue") {
                check_gfx950_stream_k_epilogue(argv[1], argv[2], argv[3], "split4-depth128", geometry,
                                               storage, matrix_storage::f32, false, operands);
            } else {
                check_gfx950_stream_k_parts(argv[1], argv[2], argv[3], check == "rejections", check.starts_with("mixed"),
                                            4, 128, false, geometry, check.ends_with("markers"),
                                            storage, matrix_storage::f32, operands, false);
            }
            return 0;
        }
        if ((argc == 6 || argc == 7) && mode == "--gfx950-stream-k-epilogue") {
            std::string_view schedule = argv[5];
            const bool a_free = schedule == "split4-depth128-a-free-b-k";
            const bool b_k = a_free || schedule == "split4-depth128-b-k";
            const operand_layout operands{a_free ? contiguous_axis::free : contiguous_axis::reduction,
                                          b_k ? contiguous_axis::reduction : contiguous_axis::free};
            if (b_k)
                schedule = "split4-depth128";
            const bool hhs = schedule == "split4-depth128-hhs" || schedule == "split4-depth128-hhs-fp16-bias";
            const bool half_bias = schedule == "split4-depth128-hhs-fp16-bias";
            if (hhs)
                schedule = "split4-depth128";
            const bool bf16 = schedule == "split4-depth128-bf16";
            if (bf16)
                schedule.remove_suffix(std::string_view("-bf16").size());
            if (schedule != "dynamic" && schedule != "split2" && schedule != "mixed-split2" &&
                schedule != "split2-depth128" && schedule != "split3-depth128" &&
                schedule != "split4-depth128")
                throw std::invalid_argument("unknown Stream-K epilogue profile");
            if (argc == 7 && schedule != "split4-depth128")
                throw std::invalid_argument("Stream-K tile rows require split4-depth128");
            const auto geometry = argc == 7 ? stream_k_geometry(argv[6]) : k0_bench::stream_k::geometry;
            check_gfx950_stream_k_epilogue(argv[1], argv[2], argv[3], schedule, geometry,
                bf16 ? matrix_storage::bf16 : matrix_storage::f16,
                hhs ? matrix_storage::f16 : matrix_storage::f32, half_bias, operands);
            return 0;
        }
        const bool hhs_workspace_markers = mode == "--gfx950-stream-k-split4-depth128-hhs-workspace-markers";
        const bool bf16_workspace_markers = mode == "--gfx950-stream-k-split4-depth128-bf16-workspace-markers";
        const bool workspace_markers = mode == "--gfx950-stream-k-split4-depth128-workspace-markers" ||
            hhs_workspace_markers || bf16_workspace_markers;
        const bool bf16_misaligned = mode == "--gfx950-stream-k-split4-depth128-bf16-misaligned-workspace";
        const bool bf16 = bf16_misaligned || bf16_workspace_markers ||
            mode == "--gfx950-stream-k-split4-depth128-bf16" || mode == "--gfx950-stream-k-split4-depth128-bf16-rejections";
        const bool hhs_misaligned = mode == "--gfx950-stream-k-split4-depth128-hhs-misaligned-workspace";
        const bool misaligned_workspace = hhs_misaligned || bf16_misaligned;
        const bool hhs_null_c = mode == "--gfx950-stream-k-split4-depth128-hhs-null-c";
        const bool hhs = hhs_misaligned || hhs_workspace_markers || hhs_null_c ||
            mode == "--gfx950-stream-k-split4-depth128-hhs" ||
            mode == "--gfx950-stream-k-split4-depth128-hhs-rejections";
        const bool a_free = mode == "--gfx950-stream-k-split4-depth128-a-free-b-k" ||
            mode == "--gfx950-stream-k-split4-depth128-a-free-b-k-rejections";
        const bool b_k = a_free || mode == "--gfx950-stream-k-split4-depth128-b-k" ||
            mode == "--gfx950-stream-k-split4-depth128-b-k-rejections";
        const operand_layout operands{a_free ? contiguous_axis::free : contiguous_axis::reduction,
                                      b_k ? contiguous_axis::reduction : contiguous_axis::free};
        const bool four_part_shape = hhs || bf16 || b_k || workspace_markers || mode == "--gfx950-stream-k-split4-depth128" ||
            mode == "--gfx950-stream-k-split4-depth128-rejections";
        if ((argc == 5 || (argc == 6 && four_part_shape)) &&
                        (mode == "--gfx950-stream-k-split2" || mode == "--gfx950-stream-k-split2-rejections" ||
                         mode == "--gfx950-stream-k-mixed-split2" || mode == "--gfx950-stream-k-mixed-split2-rejections" ||
                         mode == "--gfx950-stream-k-split3" || mode == "--gfx950-stream-k-split3-rejections" ||
                         mode == "--gfx950-stream-k-split3-depth64" ||
                         mode == "--gfx950-stream-k-split3-depth64-rejections" ||
                         mode == "--gfx950-stream-k-split2-depth128" ||
                         mode == "--gfx950-stream-k-split2-depth128-rejections" ||
                         mode == "--gfx950-stream-k-split3-depth128" ||
                         mode == "--gfx950-stream-k-split3-depth128-rejections" ||
                         mode == "--gfx950-stream-k-split4-depth128-profile" || four_part_shape)) {
            const unsigned parts = mode.starts_with("--gfx950-stream-k-split4") ? 4
                : mode.starts_with("--gfx950-stream-k-split3") ? 3 : 2;
            const unsigned depth = mode.find("-depth128") != mode.npos ? 128
                : mode.find("-depth64") != mode.npos ? 64 : 32;
            const auto geometry = argc == 6 ? stream_k_geometry(argv[5]) : k0_bench::stream_k::geometry;
            check_gfx950_stream_k_parts(argv[1], argv[2], argv[3], mode.ends_with("-rejections"),
                mode.starts_with("--gfx950-stream-k-mixed"), parts, depth, mode.ends_with("-profile"),
                geometry, workspace_markers, bf16 ? matrix_storage::bf16 : matrix_storage::f16,
                hhs ? matrix_storage::f16 : matrix_storage::f32, operands, misaligned_workspace, hhs_null_c);
            return 0;
        }
        if (argc == 5 && (mode == "--gfx950-stream-k-dynamic" ||
                         mode == "--gfx950-stream-k-dynamic-rejections")) {
            check_gfx950_stream_k_dynamic(argv[1], argv[2], argv[3], mode.ends_with("-rejections"));
            return 0;
        }
        if (argc == 5 && (mode == "--gfx950-stream-k-tree-pair" ||
                         mode == "--gfx950-stream-k-tree-pair-rejections" ||
                         mode == "--gfx950-stream-k-dynamic-pair" ||
                         mode == "--gfx950-stream-k-dynamic-pair-rejections")) {
            check_gfx950_stream_k_pair(argv[1], argv[2], argv[3], mode.ends_with("-rejections"),
                mode.starts_with("--gfx950-stream-k-dynamic-pair"));
            return 0;
        }
        if (argc == 5 && (mode == "--gfx950-stream-k-static" || mode == "--gfx950-stream-k-persistent" ||
                         mode == "--gfx950-stream-k-persistent-rejections")) {
            check_gfx950_stream_k(argv[1], argv[2], argv[3], mode);
            return 0;
        }
        if (argc == 5 && (mode == "--gfx90a-k1-tail-grid" || mode == "--gfx950-k1-tail-grid")) {
            const auto target = mode == "--gfx950-k1-tail-grid"
                ? ROCJITSU_CODE_TARGET_GFX950 : ROCJITSU_CODE_TARGET_GFX90A;
            check_grouped_prefetch_grid(argv[1], argv[2], argv[3], true, k1_bench::config.macro_tile, target);
            return 0;
        }
        if (argc == 6 && std::string_view(argv[4]) == "--k1-cdna") {
            const std::string_view architecture(argv[5]);
            if (architecture != "gfx90a" && architecture != "gfx950")
                throw std::invalid_argument("--k1-cdna requires gfx90a or gfx950");
            const auto target = architecture == "gfx90a"
                ? ROCJITSU_CODE_TARGET_GFX90A : ROCJITSU_CODE_TARGET_GFX950;
            for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                for (auto cases : {std::span<const k0_bench::workload>(k1_bench::workloads),
                                   std::span<const k0_bench::workload>(k1_bench::aligned_workloads),
                                   std::span<const k0_bench::workload>(k1_bench::skewed_workloads),
                                   std::span<const k0_bench::workload>(k1_bench::late_workloads)}) {
                    check_grouped(argv[1], argv[2], argv[3], cases, route,
                        {.mode = grouped_case::mixed_epilogues, .high_addresses = true,
                         .collect_metrics = true, .target = target});
                }
            }
            return 0;
        }
        const bool k1_rows = argc == 5 && std::string_view(argv[4]) == "--k1-32x16";
        if (k1_rows || (argc == 6 && std::string_view(argv[4]) == "--k1-wave-fragments")) {
            for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                for (auto cases : {std::span<const k0_bench::workload>(k1_bench::aligned_workloads),
                                   std::span<const k0_bench::workload>(k1_bench::skewed_workloads),
                                   std::span<const k0_bench::workload>(k1_bench::late_workloads)}) {
                    check_grouped(argv[1], argv[2], argv[3], cases, route,
                        {.mode = grouped_case::mixed_epilogues, .high_addresses = true, .tile = k1_tile(k1_rows ? "32x16" : argv[5])});
                }
            }
            return 0;
        }
        if ((argc == 7 || argc == 8) && std::string_view(argv[4]) == "--k1-instruction-profile") {
            const auto tile = k1_tile(argc == 8 ? argv[7] : "16x16");
            const std::string_view route_name(argv[5]), workload_name(argv[6]);
            if ((route_name != "packed" && route_name != "external")
                || (workload_name != "aligned" && workload_name != "holdout" && workload_name != "late-records"))
                throw std::invalid_argument("expected packed|external and aligned|holdout|late-records");
            const auto route = route_name == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            if (workload_name == "late-records") {
                check_grouped(argv[1], argv[2], argv[3], k1_bench::late_workloads, route,
                              {.high_addresses = true, .collect_metrics = true, .tile = tile});
                return 0;
            }
            const std::span<const k0_bench::workload> cases = workload_name == "aligned"
                ? std::span<const k0_bench::workload>(k1_bench::aligned_workloads)
                : std::span<const k0_bench::workload>(k1_bench::skewed_workloads);
            check_grouped(argv[1], argv[2], argv[3], cases, route,
                          {.high_addresses = true, .collect_metrics = true, .tile = tile});
            return 0;
        }
        const auto gfx1250_geometry = [](std::string_view shape) -> k0_bench::launch_geometry {
            if (shape == "32" || shape == "32x32") return {32, 32, 128};
            if (shape == "64" || shape == "64x32") return {64, 32, 128};
            if (shape == "32x64") return {32, 64, 128};
            if (shape == "64x64") return {64, 64, 128};
            throw std::invalid_argument("unknown gfx1250 tile");
        };
        if (argc == 6 && mode == "--gfx1250-k0-long-pointer-array") {
            check_long_pointer_array(argv[1], argv[2], argv[3], gfx1250_geometry(argv[5]),
                                     ROCJITSU_CODE_TARGET_GFX1250);
            return 0;
        }
        if (argc == 8 && mode == "--gfx950-k0-long-pointer-array") {
            const k0_bench::launch_geometry geometry{static_cast<unsigned>(std::stoul(argv[6])),
                                                     static_cast<unsigned>(std::stoul(argv[7])),
                                                     static_cast<unsigned>(std::stoul(argv[5]))};
            if (!k0_bench::valid_gfx950_geometry(geometry))
                throw std::invalid_argument("unsupported gfx950 pointer-array tile");
            check_long_pointer_array(argv[1], argv[2], argv[3], geometry, ROCJITSU_CODE_TARGET_GFX950);
            return 0;
        }
        if (argc == 5 && mode == "--gfx942-preshuffled-a") {
            check_preshuffled_a(argv[1], argv[2], argv[3]);
            return 0;
        }
        const bool grouped_fp8_row35 = mode == "--gfx942-k1-fp8-row35-native";
        const bool grouped_fp8_wide = mode == "--gfx942-k1-fp8-64x16-native";
        const bool grouped_fp8_mn = mode == "--gfx942-k1-fp8-16x16-am-bn-native";
        const bool grouped_fp8_16x64 = mode == "--gfx942-k1-fp8-16x64-native";
        const bool grouped_fp8_configurable_depth = grouped_fp8_wide || grouped_fp8_mn || grouped_fp8_16x64;
        if ((argc == 7 || argc == 8 || (grouped_fp8_configurable_depth && argc == 9)) &&
            (grouped_fp8_row35 || grouped_fp8_configurable_depth)) {
            const std::string_view sample = argv[5], route = argv[6], side = argc >= 8 ? argv[7] : "b";
            const std::string_view requested_depth = argc == 9 ? argv[8] : (grouped_fp8_mn ? "32" : "64");
            const auto output = sample == "epilogue-tail" ? grouped_fp8_output::mixed :
                sample == "epilogue-late-fault" ? grouped_fp8_output::late_activation_fault : grouped_fp8_output::plain;
            const bool supports_optional_epilogue = grouped_fp8_row35 || grouped_fp8_mn;
            const bool optional_epilogue = output != grouped_fp8_output::plain && supports_optional_epilogue;
            const bool valid_depth = requested_depth == "32" || requested_depth == "64" ||
                                     (requested_depth == "128" && !grouped_fp8_16x64);
            const auto depth_usage = grouped_fp8_16x64 ? " [32|64]" :
                                     grouped_fp8_configurable_depth ? " [32|64|128]" : "";
            if ((sample != "aligned" && sample != "tail" && !optional_epilogue) ||
                (route != "packed" && route != "external") || (side != "a" && side != "b") ||
                !valid_depth)
                throw std::invalid_argument("expected " + std::string(mode) +
                    (supports_optional_epilogue ? " aligned|tail|epilogue-tail|epilogue-late-fault" : " aligned|tail") +
                    " packed|external [a|b]" + depth_usage);
            const auto grouped_route = route == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            const unsigned reduction_depth = requested_depth == "32" ? 32 : requested_depth == "64" ? 64 : 128;
            auto geometry = fp8_32x16;
            if (grouped_fp8_wide)
                geometry = {fp8_64x16.launch, reduction_depth};
            if (grouped_fp8_mn) {
                geometry = k1_bench::fp8_16x16_mn;
                geometry.depth = reduction_depth;
            }
            if (grouped_fp8_16x64)
                geometry = {{16, 64, 256}, reduction_depth};
            const auto [rows, columns, threads] = geometry.launch;
            const auto depth = geometry.depth;
            const auto dimensions = grouped_fp8_row35
                ? k1_bench::fp8_row35_cases[sample == "aligned" ? 0 : 1] :
                sample == "aligned" ? std::array{rows, columns, depth, 1u}
                                    : std::array{rows+8, columns+3, depth*2+1, 2u};
            const auto [m, n, k, batches] = dimensions;
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], side == "a", m, n, k, batches,
                fp8_control::correct, {.scalar_scales=true, .a=k1_bench::fp8_row35_scales[0],
                    .b=k1_bench::fp8_row35_scales[1], .grouped_output=output},
                geometry, grouped_route);
            return 0;
        }
        if (argc == 6 && mode == "--gfx942-scaled-fp8") {
            const std::string_view side = argv[5];
            if (side != "a" && side != "b")
                throw std::invalid_argument("expected FP8 operand a or b");
            const bool fp8_a = side == "a";
            check_scaled_mixed_fp8(argv[1], argv[2], argv[3], fp8_a, fp8_32x16);
            return 0;
        }
        if (argc == 6 && mode == "--gfx942-fp8-64x16") {
            const std::string_view epilogue = argv[5];
            if (epilogue == "scaled") {
                check_scaled_mixed_fp8(argv[1], argv[2], argv[3], false, fp8_64x16);
                return 0;
            }
            if (epilogue != "unscaled")
                throw std::invalid_argument("expected scaled or unscaled FP8 packet");
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], false, 64, 16, 128, 1,
                fp8_control::correct, {}, fp8_64x16);
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], false, 72, 24, 288, 2,
                fp8_control::correct, {}, fp8_64x16);
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], false, 64, 16, 128, 1,
                fp8_control::wrong_width, {}, fp8_64x16);
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], false, 64, 16, 128, 1,
                fp8_control::wrong_format, {}, fp8_64x16);
            return 0;
        }
        if (argc == 6 && mode == "--gfx942-shared-fp8") {
            const std::string_view side = argv[5];
            if (side != "a" && side != "b")
                throw std::invalid_argument("expected FP8 operand a or b");
            const bool fp8_a = side == "a";
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], fp8_a, 32, 16, 64, 1, fp8_control::correct);
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], fp8_a, 40, 19, 129, 2, fp8_control::correct);
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], fp8_a, 32, 16, 64, 1, fp8_control::wrong_width);
            check_shared_mixed_fp8(argv[1], argv[2], argv[3], fp8_a, 32, 16, 64, 1, fp8_control::wrong_format);
            return 0;
        }
        if (argc == 5 && mode == "--gfx90a-private-buffer") {
            check_gfx90a_private_buffer(argv[1], argv[2], argv[3]);
            return 0;
        }
        if ((argc == 5 || argc == 7) &&
            (mode == "--gfx90a-mfma-32x32x8" || mode == "--gfx90a-mfma-32x32x8-hhs")) {
            const auto output = mode.ends_with("-hhs") ? matrix_storage::f16 : matrix_storage::f32;
            const auto cd = output == matrix_storage::f16
                ? tensilelite::kernel::cd_format::f16 : tensilelite::kernel::cd_format::f32;
            const auto rows = argc == 7 ? static_cast<unsigned>(std::stoul(argv[5])) : 64;
            const auto columns = argc == 7 ? static_cast<unsigned>(std::stoul(argv[6])) : 128;
            const auto request = tensilelite::app::gfx90a_mfma_32x32x8_request(rows, columns, cd, true);
            if (!request)
                throw std::invalid_argument("unknown gfx90a MFMA 32x32x8 replay tile");
            check_gfx90a_mfma_32x32x8(argv[1], argv[2], argv[3], output,
                                      {rows, columns, request->options->max_workgroup_size});
            return 0;
        }
        if ((argc == 10 || argc == 12) && mode == "--k0-operand-layout") {
            const auto target = operand_replay_target(argv[5]);
            const k0_bench::launch_geometry geometry{static_cast<unsigned>(std::stoul(argv[7])),
                                                     static_cast<unsigned>(std::stoul(argv[8])),
                                                     static_cast<unsigned>(std::stoul(argv[6]))};
            const bool rdna = target == ROCJITSU_CODE_TARGET_GFX1100 || target == ROCJITSU_CODE_TARGET_GFX1200 ||
                target == ROCJITSU_CODE_TARGET_GFX1201;
            const unsigned standard_threads = rdna ? 128 : 256;
            const bool gfx942_large = target == ROCJITSU_CODE_TARGET_GFX942 &&
                std::ranges::any_of(tensilelite::app::k0_gfx942_mfma16_configurations, [&](const auto& config) {
                    return geometry == k0_bench::launch_geometry{
                        config.macro_tile[0], config.macro_tile[1], config.max_workgroup_size};
                });
            const bool supported = target == ROCJITSU_CODE_TARGET_GFX1250
                ? k0_bench::valid_gfx1250_geometry(geometry)
                : target == ROCJITSU_CODE_TARGET_GFX950
                    ? k0_bench::valid_gfx950_geometry(geometry)
                    : gfx942_large || geometry == k0_bench::launch_geometry{32, 32, standard_threads};
            if (!supported)
                throw std::invalid_argument("unsupported operand-layout replay tile");
            const auto precision = argc == 12 ? parse_precision(argv[10], argv[11]) : replay_precision{};
            check_k0_operand_layout(argv[1], argv[2], argv[3], geometry, target,
                                    parse_operand_layout(argv[9]), precision);
            return 0;
        }
        if (argc == 6 && mode == "--gfx90a-compact-device") {
            const auto selection = k1_bench::find_compact_profile(argv[5]);
            if (!selection)
                throw std::invalid_argument("expected --gfx90a-compact-device f16|f32");
            check_compact_device(argv[1], argv[2], argv[3], *selection);
            return 0;
        }
        if (argc == 8 && mode == "--gfx942-compact-device") {
            const auto selection = k1_bench::find_gfx942_compact_profile(argv[5], argv[6]);
            const std::string_view arm = argv[7];
            if (!selection || (arm != "original" && arm != "llvm"))
                throw std::invalid_argument("expected --gfx942-compact-device 4 f16|f32 original|llvm");
            check_compact_device(argv[1], argv[2], argv[3], *selection, arm == "original");
            return 0;
        }
        if ((mode == "--gfx942-k1-k-n-64x32" && (argc == 6 || argc == 7)) ||
            (mode == "--gfx942-k1-k-n-16x128" && argc == 7) ||
            (mode == "--gfx942-k1-k-n-32x64" && argc == 6)) {
            const std::string_view format = argv[5];
            const bool narrow_tile = mode == "--gfx942-k1-k-n-16x128";
            const bool transpose_tile = mode == "--gfx942-k1-k-n-32x64";
            const std::string_view depth = argc == 7 ? argv[6] : transpose_tile ? "128" : "64";
            const bool valid_depth = narrow_tile ? depth == "32" || depth == "64" : depth == "64" || depth == "128";
            if ((format != "hhs" && format != "bbs") || !valid_depth)
                throw std::invalid_argument("expected --gfx942-k1-k-n-64x32 hhs|bbs [64|128], "
                    "--gfx942-k1-k-n-16x128 hhs|bbs 32|64, or --gfx942-k1-k-n-32x64 hhs|bbs");
            const auto storage = format == "bbs" ? matrix_storage::bf16 : matrix_storage::f16;
            const auto tile = narrow_tile ? std::array{16u, 128u}
                : transpose_tile ? std::array{32u, 64u} : std::array{64u, 32u};
            const auto depth_u = depth == "128" ? 128u : depth == "64" ? 64u : 32u;
            check_gfx942_k1_fragments(argv[1], argv[2], argv[3], tile, depth_u, storage);
            return 0;
        }
        if ((mode == "--gfx942-row399-paired-read128" || mode == "--gfx942-row399-hss-paired-read128" ||
             mode == "--gfx942-row93-bbs-paired-read128" ||
             mode == "--gfx942-row245-paired-read128" || mode == "--gfx942-row281-paired-read128" ||
             mode == "--gfx942-row281-paired-offsets") && argc == 5) {
            const auto& experiment = mode == "--gfx942-row93-bbs-paired-read128" ? k1_bench::gfx942_row93_bbs_paired
                : mode == "--gfx942-row399-hss-paired-read128" ? k1_bench::gfx942_row399_hss_paired
                : mode == "--gfx942-row399-paired-read128" ? k1_bench::gfx942_row399_paired
                : mode == "--gfx942-row245-paired-read128" ? k1_bench::gfx942_row245_paired
                : mode == "--gfx942-row281-paired-offsets" ? k1_bench::gfx942_row281_offsets : k1_bench::gfx942_row281_paired;
            const auto& kernel = experiment.kernel;
            const bool three_fragments = kernel.tile == k1_bench::gfx942_row245_tile;
            const grouped_replay_options options{
                .high_addresses = true, .collect_metrics = true, .tile = kernel.tile,
                .target = ROCJITSU_CODE_TARGET_GFX942, .operands = parse_operand_layout("b-k"),
                .output = kernel.output_format(), .bf16_inputs = kernel.bf16_matrices,
                .workgroup_word = kernel.workgroup_word(experiment.replay_compute_units),
                .verify_record_workspace = true, .verify_output_bytes = true, .packet = kernel.packet,
                .narrow_bias = kernel.bf16_matrices ? matrix_storage::bf16 : matrix_storage::f16,
                .preserve_workgroup_word = true, .threads = 256, .wave_fragments = {1, three_fragments ? 3u : 2u},
                .matrix_allocation_bytes = three_fragments ? 0x200000u : 0x100000u,
            };
            for (const auto& fixture : experiment.cases) {
                std::cout << "row" << experiment.source_row << "-fixture\t" << fixture.name << '\n';
                auto selected = options;
                if (fixture.mixed_epilogue)
                    selected.mode = grouped_case::mixed_epilogues;
                if (fixture.launched_prefix_records) {
                    std::vector<k0_bench::launch_args> inputs;
                    for (const auto& workload : fixture.workloads)
                        inputs.push_back(k0_bench::problem(workload).args);
                    const auto groups = k1_bench::register128_prefix_groups(fixture, inputs, kernel);
                    selected.mapping = grouped_mapping{groups, 1, {1, 0}};
                }
                for (auto route : {k1_bench::route::packed, k1_bench::route::external})
                    check_grouped(argv[1], argv[2], argv[3], fixture.workloads, route, selected);
            }
            return 0;
        }
        if (mode == "--gfx942-k1-bbs-row919-native" && argc == 7) {
            const std::string_view sample = argv[5], record = argv[6];
            if ((sample != "aligned" && sample != "tail") || (record != "packed" && record != "external"))
                throw std::invalid_argument("expected --gfx942-k1-bbs-row919-native aligned|tail packed|external");
            constexpr std::array tile{64u, 128u};
            constexpr auto mapping = 1u | (1u << 16) | (k1_bench::gfx942_mi300x_compute_units << 22);
            static_assert(mapping == 0x4c010001u);
            constexpr k0_bench::workload aligned{"row919 aligned", 64, 128, 64, 1, 0, 0, 0, 0, -0.5f, 1, 8, 8};
            constexpr k0_bench::workload tail{"row919 padded strides, edges and K tail", 65, 131, 33, 2, 1, 3, 0, 0,
                                              0.25f, -0.5f};
            const auto& workload = sample == "aligned" ? aligned : tail;
            const auto route = record == "packed" ? k1_bench::route::packed : k1_bench::route::external;
            const auto counts = check_grouped(argv[1], argv[2], argv[3], std::span(&workload, 1), route,
                {.mode = grouped_case::mixed_epilogues, .high_addresses = true, .tile = tile,
                 .target = ROCJITSU_CODE_TARGET_GFX942, .output = matrix_storage::bf16, .bf16_inputs = true,
                 .workgroup_word = mapping, .verify_record_workspace = true, .verify_output_bytes = true,
                 .narrow_bias = matrix_storage::bf16, .threads = 256, .matrix_extent = 32, .wave_fragments = {1, 2}});
            if (counts.cells != workload.m * workload.n * workload.batches || counts.padding == 0)
                throw std::runtime_error("row919 replay did not cover its full D extent and padding");
            return 0;
        }
        if (mode == "--gfx942-k1-mfma32-anchor" && (argc == 6 || argc == 7)) {
            const std::string_view format = argv[5];
            const std::string_view depth = argc == 7 ? argv[6] : "32";
            if ((format != "hhs" && format != "hss") || (depth != "32" && depth != "64"))
                throw std::invalid_argument("expected --gfx942-k1-mfma32-anchor hhs|hss [32|64]");
            const auto storage = format == "hhs" ? matrix_storage::f16 : matrix_storage::f32;
            check_gfx942_k1_fragments(argv[1], argv[2], argv[3], {64, 64}, depth == "64" ? 64 : 32, storage);
            return 0;
        }
        if (mode == "--gfx942-k1-fragmented" && argc == 9) {
            const std::string_view shape = argv[5], format = argv[6], axes = argv[7], depth = argv[8];
            const bool narrow = shape == "16x128" && (format == "hhs" || format == "hss") &&
                (axes == "kn" || axes == "kk") && (depth == "32" || depth == "64");
            const bool wide = shape == "64x32" && (format == "hhs" || format == "bbs") &&
                axes == "kk" && depth == "128";
            const bool four_fragments = (shape == "16x256" || shape == "48x256") &&
                (format == "hhs" || format == "hss" || (format == "bbs" && axes == "kn")) &&
                (axes == "kn" || axes == "kk") && depth == "32";
            const bool three_fragments = shape == "16x192" && depth == "32" &&
                ((format == "hhs" && axes == "mk") ||
                 ((format == "hhs" || format == "hss") && (axes == "kn" || axes == "kk")) ||
                 (format == "bbs" && axes == "kn"));
            const bool three_row_fragments = shape == "192x16" && depth == "32" &&
                (format == "hhs" || format == "hss") && (axes == "kn" || axes == "kk");
            const bool three_by_two = shape == "48x128" && depth == "32" &&
                (((format == "hhs" || format == "hss") && (axes == "kn" || axes == "kk")) ||
                 (format == "bbs" && axes == "kn"));
            const bool three_by_three = shape == "96x96" &&
                (((format == "hhs" || format == "hss") && (axes == "kn" || axes == "kk") &&
                  (depth == "32" || depth == "64")) ||
                 (format == "bbs" && axes == "kn" && depth == "64"));
            const bool rectangular_depth = (shape == "96x32" && (depth == "32" || depth == "64")) ||
                (shape == "32x96" && depth == "32");
            const bool rectangular_three_fragments = rectangular_depth &&
                (((format == "hhs" || format == "hss") && (axes == "kn" || axes == "kk")) ||
                 (shape == "96x32" && depth == "64" && format == "bbs" && axes == "kn"));
            const bool linear_three_fragments = (shape == "48x64" || shape == "64x48") &&
                (format == "hhs" || format == "hss") && (axes == "kn" || axes == "kk") &&
                (depth == "32" || depth == "64");
            if (!narrow && !wide && !four_fragments && !three_fragments && !three_row_fragments &&
                !three_by_two && !three_by_three && !rectangular_three_fragments && !linear_three_fragments)
                throw std::invalid_argument("expected --gfx942-k1-fragmented 16x128 hhs|hss kn|kk 32|64, "
                    "64x32 hhs|bbs kk 128, 16x256|48x256 hhs|hss|bbs kn|kk 32, "
                    "16x192 hhs|hss|bbs kn|kk 32, 16x192 hhs mk 32, 192x16 hhs|hss kn|kk 32, "
                    "48x128 hhs|hss|bbs kn|kk 32, "
                    "96x96|96x32 hhs|hss|bbs kn|kk 32|64, 32x96 hhs|hss kn|kk 32, "
                    "or 48x64|64x48 hhs|hss kn|kk 32|64");
            const auto tile = narrow ? std::array{16u, 128u}
                : three_fragments ? std::array{16u, 192u}
                : three_row_fragments ? std::array{192u, 16u}
                : three_by_two ? std::array{48u, 128u}
                : three_by_three ? std::array{96u, 96u}
                : rectangular_three_fragments ? (shape == "96x32" ? std::array{96u, 32u} : std::array{32u, 96u})
                : linear_three_fragments ? (shape == "48x64" ? std::array{48u, 64u} : std::array{64u, 48u})
                : four_fragments ? std::array{shape == "16x256" ? 16u : 48u, 256u}
                                 : std::array{64u, 32u};
            const auto storage = format == "hhs" ? matrix_storage::f16
                : format == "hss" ? matrix_storage::f32 : matrix_storage::bf16;
            const auto operand_layout = axes == "mk" ? "a-free-b-k" : axes == "kk" ? "b-k" : "default";
            check_gfx942_k1_fragments(argv[1], argv[2], argv[3], tile, std::stoul(argv[8]), storage,
                                      parse_operand_layout(operand_layout));
            return 0;
        }
        if (mode == "--gfx942-k1-grouped-single-split" && argc >= 6 && argc <= 8) {
            const std::string_view axes = argv[5], shape = argc >= 7 ? argv[6] : "16x192";
            const bool bbs = argc == 8 && std::string_view(argv[7]) == "bbs" && shape == "64x48";
            struct shape_option {
                std::string_view name;
                std::array<unsigned, 2> tile;
                tensilelite::kernel::fragment_grid fragments;
                unsigned depth;
            };
            constexpr std::array shapes{
                shape_option{"16x192", {16, 192}, {1, 3}, 32},
                shape_option{"192x16", {192, 16}, {3, 1}, 32},
                shape_option{"96x96", {96, 96}, {3, 3}, 32},
                shape_option{"96x32", {96, 32}, {3, 1}, 64},
                shape_option{"64x48", {64, 48}, {1, 3}, 128}};
            const auto geometry = std::ranges::find(shapes, shape, &shape_option::name);
            if ((axes != "kn" && axes != "kk") || geometry == shapes.end() || (shape == "64x48" && axes != "kk")
                || (argc == 8 && !bbs))
                throw std::invalid_argument("expected --gfx942-k1-grouped-single-split kn|kk [16x192|192x16|96x96|96x32] or kk 64x48 [bbs]");
            const auto tile = geometry->tile;
            constexpr auto mapping = 1u | (1u << 16) | (k1_bench::gfx942_mi300x_compute_units << 22);
            const grouped_replay_options options{.mode = grouped_case::unsupported_ordinary,
                .high_addresses = true, .tile = tile, .target = ROCJITSU_CODE_TARGET_GFX942,
                .operands = parse_operand_layout(axes == "kk" ? "b-k" : "default"),
                .output = bbs ? matrix_storage::bf16 : matrix_storage::f32, .bf16_inputs = bbs,
                .workgroup_word = mapping, .verify_record_workspace = true, .verify_output_bytes = true,
                .narrow_bias = bbs ? matrix_storage::bf16 : matrix_storage::f16,
                .preserve_workgroup_word = true, .threads = 256,
                .wave_fragments = geometry->fragments,
                .expect_no_memory = true};
            const std::array workload{k0_bench::workload{"ordinary route guard", tile[0] + 1, tile[1] + 3, geometry->depth + 1, 2, 1, 1}};
            check_grouped(argv[1], argv[2], argv[3], workload, k1_bench::route::packed, options);
            check_gfx942_k1_catalog(argv[1], argv[2], argv[3], geometry->depth, options, true);
            return 0;
        }
        if (mode == "--gfx942-k1-bbs-row1958" && (argc == 5 || (argc == 6 && std::string_view(argv[5]) == "gsu2"))) {
            check_gfx942_k1_catalog(argv[1], argv[2], argv[3], 128,
                {.tile = {32, 16}, .operands = parse_operand_layout("b-k"), .output = matrix_storage::bf16,
                 .bf16_inputs = true, .narrow_bias = matrix_storage::bf16}, argc == 6);
            return 0;
        }
        if (mode == "--gfx90a-k1-16x64" && argc == 9) {
            const std::string_view cd = argv[5];
            const std::string_view depth_option = argv[6];
            const std::string_view packet_option = argv[7];
            const bool compact = packet_option == "compact";
            const std::string_view axes = argv[8];
            if ((cd != "f16" && cd != "f32") || (depth_option != "32" && depth_option != "64") ||
                (packet_option != "full" && !compact) || (axes != "KK" && axes != "MK" && axes != "MN"))
                throw std::invalid_argument("expected --gfx90a-k1-16x64 f16|f32 32|64 full|compact KK|MK|MN");
            const unsigned depth = depth_option == "64" ? 64u : 32u;
            constexpr std::array tile{16u, 64u};
            constexpr auto workgroup_word = 8u | (1u << 16) | (110u << 22);
            static_assert(workgroup_word == 0x1b810008);
            const std::array workloads{
                k0_bench::workload{"16x64 asymmetric WGM8 full and remainder stripe", 35, 581, depth + 1,
                    1, 1, 3, 0, 0, -0.5f, 0.5f},
                k0_bench::workload{"16x64 longer reduction and tail", 17, 61, 3 * depth + 3,
                    1, 5, 2, 0, 0, 0.25f, -0.5f},
                k0_bench::workload{"16x64 asymmetric batch stride", 15, 71, depth - 1,
                    2, 2, 5, 0, 0, 0.5f, 0.25f},
            };
            const auto operands = parse_operand_layout(axes == "KK" ? "b-k" : axes == "MK" ? "a-free-b-k" : "a-free");
            const grouped_replay_options options{
                .mode = compact ? grouped_case::gemm : grouped_case::mixed_epilogues,
                .high_addresses = true, .tile = tile, .target = ROCJITSU_CODE_TARGET_GFX90A,
                .operands = operands, .output = parse_precision("f16", cd).output,
                .workgroup_word = workgroup_word, .verify_record_workspace = true,
                .verify_output_bytes = true,
                .packet = compact ? k1_bench::argument_packet::compact : k1_bench::argument_packet::full,
            };
            for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                check_grouped(argv[1], argv[2], argv[3], workloads, route, options);
                auto prefix = options;
                prefix.mapping = grouped_mapping{7, 8, {1, 0}};
                check_grouped(argv[1], argv[2], argv[3], workloads, route, prefix);
                auto fault = options;
                fault.mode = grouped_case::wrong_second_a;
                constexpr std::array shifted_a_controls{k1_bench::sparse_workloads[31], k1_bench::sparse_workloads[63]};
                check_grouped(argv[1], argv[2], argv[3], shifted_a_controls, route, fault);
                if (!compact) {
                    fault.mode = grouped_case::wrong_second_bias;
                    check_grouped(argv[1], argv[2], argv[3], std::span{workloads}.first(2), route, fault);
                }
            }
            return 0;
        }
        if (mode == "--gfx90a-k1-128x32" && argc == 8) {
            const std::string_view cd = argv[5];
            const std::string_view packet = argv[6];
            const std::string_view source = argv[7];
            const bool compact = packet == "compact";
            const bool aligned_m = source == "176";
            if ((cd != "f16" && cd != "f32") || (packet != "full" && !compact) ||
                (source != "88" && !aligned_m))
                throw std::invalid_argument("expected --gfx90a-k1-128x32 f16|f32 full|compact 88|176");
            constexpr std::array tile{128u, 32u};
            constexpr auto workgroup_word = 8u | (1u << 16) | (110u << 22);
            static_assert(workgroup_word == 0x1b810008);
            const std::array workloads{
                k0_bench::workload{"128x32 WGM8 stripe and remainder", aligned_m ? 136u : 129u, 293, 65,
                    1, 1, 3, 0, 0, -0.5f, 0.5f},
                k0_bench::workload{"128x32 long reduction and tail", aligned_m ? 136u : 129u, 29, 195,
                    1, 5, 2, 0, 0, 0.25f, -0.5f},
                k0_bench::workload{"128x32 batched edges", aligned_m ? 120u : 127u, 39, 63,
                    2, 2, 5, 0, 0, 0.5f, 0.25f},
            };
            const grouped_replay_options options{
                .mode = compact ? grouped_case::gemm : grouped_case::mixed_epilogues,
                .high_addresses = true, .tile = tile, .target = ROCJITSU_CODE_TARGET_GFX90A,
                .operands = parse_operand_layout("a-free-b-k"), .output = parse_precision("f16", cd).output,
                .workgroup_word = workgroup_word, .verify_record_workspace = true,
                .verify_output_bytes = true,
                .packet = compact ? k1_bench::argument_packet::compact : k1_bench::argument_packet::full,
                .matrix_extent = 32,
            };
            check_gfx90a_grouped_launches(argv[1], argv[2], argv[3], workloads, options, aligned_m);
            return 0;
        }
        const bool wide_a = mode == "--gfx90a-k1-single-bank-lds-wide-a";
        const bool k_major_b = mode == "--gfx90a-k1-single-bank-lds-k-major-b";
        if ((mode == "--gfx90a-k1-single-bank-lds" || wide_a || k_major_b) && argc == 6) {
            const std::string_view shape = argv[5];
            if (shape != "128x16" && shape != "16x128")
                throw std::invalid_argument(std::string(mode) + " requires 128x16 or 16x128");
            const bool tall = shape == "128x16";
            const auto& experiment = k_major_b
                ? (tall ? k1_bench::mi210_k_major_b_128x16 : k1_bench::mi210_k_major_b_16x128)
                : wide_a ? (tall ? k1_bench::mi210_wide_a_128x16 : k1_bench::mi210_wide_a_16x128)
                         : (tall ? k1_bench::mi210_lds_128x16 : k1_bench::mi210_lds_16x128);
            const auto& kernel = experiment.kernel;
            const grouped_replay_options options{
                .mode = grouped_case::gemm, .high_addresses = true, .tile = kernel.tile,
                .target = ROCJITSU_CODE_TARGET_GFX90A, .operands = parse_operand_layout("b-k"),
                .output = parse_precision("f16", "f16").output,
                .workgroup_word = kernel.workgroup_word(experiment.replay_compute_units),
                .verify_record_workspace = true, .verify_output_bytes = true,
                .packet = kernel.packet, .matrix_extent = 16,
                .wave_fragments = shape == "128x16" ? tensilelite::kernel::fragment_grid{2, 1} : tensilelite::kernel::fragment_grid{1, 2},
                .matrix_allocation_bytes = wide_a || k_major_b ? 0x100000u : 0x80000u,
            };
            for (const auto& fixture : experiment.cases) {
                std::cout << "single-bank-fixture\t" << fixture.name << '\n';
                auto selected = options;
                if (fixture.launched_prefix_records) {
                    std::vector<k0_bench::launch_args> inputs;
                    for (const auto& workload : fixture.workloads)
                        inputs.push_back(k0_bench::problem(workload).args);
                    const auto groups = k1_bench::register128_prefix_groups(fixture, inputs, kernel);
                    selected.mapping = grouped_mapping{groups, static_cast<int>(kernel.wgm), {kernel.xcc, 0}};
                    selected.preserve_workgroup_word = true;
                }
                for (const auto route : {k1_bench::route::packed, k1_bench::route::external})
                    check_grouped(argv[1], argv[2], argv[3], fixture.workloads, route, selected);
            }
            return 0;
        }
        if (mode == "--gfx90a-k1-next" && argc == 9) {
            const std::string_view cd = argv[5];
            const std::string_view depth_option = argv[6];
            const std::string_view packet_option = argv[7];
            const std::string_view shape = argv[8];
            const bool wide = shape == "64x64";
            const bool tall = shape == "128x16";
            const bool long_n = shape == "16x128";
            const bool paired = tall || long_n;
            const bool compact = packet_option == "compact";
            const bool valid_depth = depth_option == "32" || (paired ? depth_option == "64" : depth_option == "128");
            if ((cd != "f16" && cd != "f32") || (packet_option != "full" && !compact) ||
                (shape != "16x16" && !wide && !paired) || !valid_depth)
                throw std::invalid_argument("expected --gfx90a-k1-next f16|f32 DEPTH full|compact 16x16|64x64|128x16|16x128");
            const unsigned depth = depth_option == "128" ? 128u : depth_option == "64" ? 64u : 32u;
            const unsigned m = tall ? 128 : wide ? 64 : 16;
            const unsigned n = long_n ? 128 : wide ? 64 : 16;
            const std::array tile{m, n};
            const unsigned edge_m = paired ? m + 1 : wide ? m + 3 : 24;
            constexpr auto workgroup_word = 8u | (1u << 16) | (110u << 22);
            static_assert(workgroup_word == 0x1b810008);
            const auto workloads = paired ? k1_bench::make_gfx90a_paired_workloads(tile, depth) : std::array{
                k0_bench::workload{"asymmetric WGM8 full and remainder stripe", edge_m, 9 * n + 5, depth + 1,
                    1, 1, 3, 0, 0, -0.5f, 0.5f},
                k0_bench::workload{"longer reduction and tail", wide ? m + 1 : 24, n - 3, 3 * depth + 3,
                    1, 5, 2, 0, 0, 0.25f, -0.5f},
                k0_bench::workload{"asymmetric batch stride", wide ? m - 1 : 8, n + 7, depth - 1,
                    2, 2, 5, 0, 0, 0.5f, 0.25f},
            };
            const grouped_replay_options options{
                .mode = compact ? grouped_case::gemm : grouped_case::mixed_epilogues,
                .high_addresses = true, .tile = tile, .target = ROCJITSU_CODE_TARGET_GFX90A,
                .operands = wide ? operand_layout{} : parse_operand_layout("b-k"), .output = parse_precision("f16", cd).output,
                .workgroup_word = workgroup_word, .verify_record_workspace = true,
                .verify_output_bytes = true,
                .packet = compact ? k1_bench::argument_packet::compact : k1_bench::argument_packet::full,
                .matrix_extent = wide ? 32u : 16u,
                .wave_fragments = {tall ? 2u : 1u, long_n ? 2u : 1u},
            };
            check_gfx90a_grouped_launches(argv[1], argv[2], argv[3], workloads, options, !wide && !paired);
            return 0;
        }
        if (mode == "--gfx942-k1-k-k-wgm8" && (argc == 6 || argc == 7)) {
            const bool row_16x32 = std::string_view(argv[5]) == "16x32";
            const auto tile = row_16x32 ? std::array{16u, 32u} : k1_replay_tile(argv[5], true);
            const bool bf16 = row_16x32 && argc == 7 && std::string_view(argv[6]) == "bf16";
            const auto [m, n] = tile;
            if ((argc == 7 && !bf16) || (!row_16x32 && tile != std::array{16u, 64u} &&
                tile != std::array{32u, 32u} && tile != std::array{32u, 16u}))
                throw std::invalid_argument("expected gfx942 K/K WGM8 tile 16x32, 16x64, 32x32, or 32x16; "
                    "bf16 is supported for 16x32");
            const std::array workloads{
                k0_bench::workload{"K/K full and remainder WGM8 stripes", 2 * m + 3, 9 * n + 5, 65,
                    1, 1, 3, 0, 0, -0.5f, 0.5f},
                k0_bench::workload{"K/K long reduction and K tail", m + 1, n - 3, 387,
                    1, 5, 2, 0, 0, 0.25f, -0.5f},
                k0_bench::workload{"K/K asymmetric strides and batches", m - 1, n + 7, 127,
                    2, 2, 5, 0, 0, 0.5f, 0.25f},
            };
            constexpr auto wgm = 8u;
            constexpr auto xcc = 1u;
            constexpr auto workgroup_word = wgm | (xcc << 16) | (k1_bench::gfx942_mi300x_compute_units << 22);
            constexpr auto stagger_mode = 0u;
            constexpr auto stagger_word = stagger_mode << 13;
            static_assert(workgroup_word == 0x4c010008 && (stagger_word << 16 | 1u) == 0x00000001);
            const grouped_replay_options options{
                .mode = grouped_case::mixed_epilogues, .high_addresses = true, .tile = tile,
                .target = ROCJITSU_CODE_TARGET_GFX942, .operands = parse_operand_layout("b-k"),
                .output = bf16 ? matrix_storage::bf16 : matrix_storage::f16, .bf16_inputs = bf16,
                .workgroup_word = workgroup_word, .verify_record_workspace = true, .verify_output_bytes = true,
                .narrow_bias = bf16 ? matrix_storage::bf16 : matrix_storage::f16, .stagger_word = stagger_word,
                .preserve_workgroup_word = true
            };
            for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                check_grouped(argv[1], argv[2], argv[3], workloads, route, options);
                auto prefix = options;
                prefix.mapping = grouped_mapping{7, wgm, {xcc, 0}};
                check_grouped(argv[1], argv[2], argv[3], workloads, route, prefix);
                auto fault = options;
                fault.mode = grouped_case::wrong_second_a;
                check_grouped(argv[1], argv[2], argv[3], std::span{workloads}.first(2), route, fault);
            }
            return 0;
        }
        if ((mode == "--gfx942-k1-source-swap" || mode == "--gfx942-k1-source-swap-wgm8" ||
             mode == "--gfx942-k1-source-swap-stagger8" || mode == "--gfx942-k1-k-k") &&
            (argc == 8 || argc == 9)) {
            const bool both_reduction = mode == "--gfx942-k1-k-k";
            const bool wgm8 = mode == "--gfx942-k1-source-swap-wgm8"
                || mode == "--gfx942-k1-source-swap-stagger8";
            const std::string_view cd = argv[5];
            const std::string_view depth_option = argv[6];
            const auto tile = k1_replay_tile(argv[7], true);
            const bool padded = argc == 9 && std::string_view(argv[8]) == "writer-slack";
            const bool pinned_grid = argc == 9 && std::string_view(argv[8]) == "grid-based" &&
                both_reduction && tile == std::array{16u, 16u} && depth_option == "32";
            if ((cd != "f16" && cd != "f32") || (argc == 9 && !padded && !pinned_grid) ||
                (depth_option != "32" && depth_option != "64" && depth_option != "128"))
                throw std::invalid_argument("expected --gfx942-k1-source-swap f16|f32 32|64|128 TILE [writer-slack], "
                    "or --gfx942-k1-k-k f16|f32 32 16x16 grid-based");
            const unsigned depth = depth_option == "64" ? 64 : depth_option == "128" ? 128 : 32;
            const auto [m, n] = tile;
            std::array workloads{
                k0_bench::workload{"A-M/B-K asymmetric edge", m + 3, n + 5, depth + 1, 2, 1, 3, 0, 0, -0.5f, 0.5f},
                k0_bench::workload{"A-M/B-K asymmetric tail", m + 1, n - 3, 2 * depth + 3, 1, 5, 2, 0, 0, 0.25f, -0.5f},
                k0_bench::workload{"A-M/B-K asymmetric strides", m - 1, n + 7, depth - 1, 1, 2, 5, 0, 0, 0.5f, 0.25f},
            };
            if (wgm8) {
                workloads[0].m = 2 * m + 3;
                workloads[0].n = 9 * n + 5;
                workloads[0].batches = 1;
                workloads[1].k = 12 * depth + 3;
                workloads[2].batches = 2;
            }
            if (pinned_grid) {
                // Cover one full 304-group chunk and one partial chunk.
                workloads[0].m = m + 1;
                workloads[0].n = 1;
                workloads[0].batches = 180;
                workloads[0].k = 7;
            }
            const auto padding = padded ? k1_bench::operand_slack{32, 32} : k1_bench::operand_slack{};
            const grouped_replay_options options{
                .mode = grouped_case::mixed_epilogues, .high_addresses = true, .tile = tile,
                .target = ROCJITSU_CODE_TARGET_GFX942,
                .operands = parse_operand_layout(both_reduction ? "b-k" : "a-free-b-k"),
                .output = parse_precision("f16", cd).output,
                .workgroup_word = (wgm8 ? 8u : 1u) | ((pinned_grid ? 8u : 1u) << 16) |
                    ((wgm8 || pinned_grid ? k1_bench::gfx942_mi300x_compute_units : 0u) << 22),
                .verify_record_workspace = true, .operand_padding = padding, .verify_output_bytes = true,
                .stagger_word = mode == "--gfx942-k1-source-swap-stagger8" ? (8u | (1u << 13)) : 0u,
                .preserve_workgroup_word = wgm8 || pinned_grid
            };
            for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                check_grouped(argv[1], argv[2], argv[3], workloads, route, options);
                if (wgm8 || pinned_grid) {
                    auto prefix = options;
                    prefix.mapping = pinned_grid
                        ? grouped_mapping{311, 1, {8, k1_bench::gfx942_mi300x_compute_units}}
                        : grouped_mapping{7, 8, {1, 0}};
                    check_grouped(argv[1], argv[2], argv[3], workloads, route, prefix);
                }
                auto fault = options;
                fault.mode = grouped_case::wrong_second_a;
                check_grouped(argv[1], argv[2], argv[3], std::span{workloads}.first(2), route, fault);
            }
            return 0;
        }
        if ((mode == "--gfx942-k1-am-bn" || mode == "--gfx942-k1-am-bk") && argc >= 6 && argc <= 9) {
            const std::string_view output = argv[5];
            const bool writer_slack = std::string_view(argv[argc - 1]) == "writer-slack";
            const int positional = argc - (writer_slack ? 1 : 0);
            const std::string_view depth_option = positional >= 7 ? argv[6] : "32";
            const std::string_view tile_option = positional == 8 ? argv[7] : "16x16";
            if ((output != "f16" && output != "f32") || positional < 6 || positional > 8 ||
                (depth_option != "32" && depth_option != "64" && depth_option != "128") ||
                (tile_option != "16x16" && tile_option != "32x16" && tile_option != "64x16" &&
                 tile_option != "16x64" && tile_option != "32x32"))
                throw std::invalid_argument("expected --gfx942-k1-am-bn or --gfx942-k1-am-bk with f16|f32 [32|64|128] [16x16|32x16|64x16|16x64|32x32] [writer-slack]");
            const unsigned depth = depth_option == "64" ? 64 : depth_option == "128" ? 128 : 32;
            const auto tile = k1_replay_tile(tile_option, true);
            const auto slack = writer_slack ? k1_bench::operand_slack{32, 32} : k1_bench::operand_slack{};
            check_gfx942_k1_catalog(argv[1], argv[2], argv[3], depth,
                {.tile = tile, .operands = parse_operand_layout(mode == "--gfx942-k1-am-bk" ? "a-free-b-k" : "a-free"),
                 .output = parse_precision("f16", output).output, .operand_padding = slack});
            return 0;
        }
        if (argc == 8 && mode == "--gfx90a-free64") {
            const auto selection = k1_bench::find_free64_profile(argv[5], argv[6]);
            const std::string_view arm = argv[7];
            if (!selection || (arm != "original" && arm != "llvm"))
                throw std::invalid_argument("expected --gfx90a-free64 86|90 f16|f32 original|llvm");
            check_gfx90a_free64(argv[1], argv[2], argv[3], *selection, arm == "original");
            return 0;
        }
        if ((argc == 7 || argc == 8 || argc == 10) && mode == "--k1-operand-layout") {
            const auto target = operand_replay_target(argv[5]);
            const auto tile = argc >= 8 ? k1_replay_tile(argv[7], target == ROCJITSU_CODE_TARGET_GFX942)
                                        : k1_bench::config.macro_tile;
            if (tile != k1_bench::config.macro_tile &&
                (target == ROCJITSU_CODE_TARGET_GFX1100 || target == ROCJITSU_CODE_TARGET_GFX1200 ||
                 target == ROCJITSU_CODE_TARGET_GFX1201))
                throw std::invalid_argument("RDNA replay requires the base grouped tile");
            const auto precision = argc == 10 ? parse_precision(argv[8], argv[9]) : replay_precision{};
            check_grouped_bundle_fixtures(argv[1], argv[2], argv[3], tile, target,
                                          parse_operand_layout(argv[6]), precision);
            return 0;
        }
        if (argc == 5 && (mode == "--gfx942-k1-register128-cases" || mode == "--gfx90a-k1-register128-cases" ||
                          mode == "--gfx90a-k1-register128-five-cases" || mode == "--gfx942-k1-register128-four-cases" ||
                          mode == "--gfx942-k1-register128-rotation-cases")) {
            const auto& experiment = mode == "--gfx942-k1-register128-rotation-cases" ? k1_bench::gfx942_register128_rotation
                : mode == "--gfx942-k1-register128-four-cases" ? k1_bench::gfx942_register128_staging
                : mode == "--gfx90a-k1-register128-five-cases" ? k1_bench::gfx90a_register128_five
                : mode == "--gfx942-k1-register128-cases" ? k1_bench::gfx942_register128 : k1_bench::gfx90a_register128;
            const auto& profile = experiment.kernel;
            for (const auto& fixture : experiment.cases)
                for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                    std::cout << "register128-fixture\t" << fixture.name << '\n';
                    check_grouped(argv[1], argv[2], argv[3], fixture.workloads, route,
                        {.high_addresses = true, .tile = profile.tile, .target = operand_replay_target(experiment.target),
                         .operands = profile.operands,
                         .workgroup_word = profile.workgroup_word(experiment.replay_compute_units),
                         .verify_record_workspace = true, .operand_padding = profile.writer_slack,
                         .verify_output_bytes = true});
                }
            return 0;
        }
        if (argc == 5 && mode == "--gfx942-k1-bundle-fixtures") {
            check_grouped_bundle_fixtures(argv[1], argv[2], argv[3], k1_bench::config.macro_tile,
                                          ROCJITSU_CODE_TARGET_GFX942);
            return 0;
        }
        if (argc == 5 && mode == "--gfx1100-k1-bundle-fixtures") {
            check_grouped_bundle_fixtures(argv[1], argv[2], argv[3], k1_bench::config.macro_tile,
                                          ROCJITSU_CODE_TARGET_GFX1100);
            return 0;
        }
        if (argc == 5 && (mode == "--gfx950-k1-release-v2" || mode == "--gfx950-k1-release-v2-hhs")) {
            const auto output = mode.ends_with("-hhs") ? matrix_storage::f16 : matrix_storage::f32;
            grouped_replay_options options{.high_addresses = true, .target = ROCJITSU_CODE_TARGET_GFX950,
                .output = output, .workgroup_word = 1 | (1 << 16), .verify_record_workspace = true,
                .operand_padding = {512, 512}, .verify_output_bytes = true,
                .packet = k1_bench::argument_packet::release_v2};
            for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                for (auto fixture : {std::span<const k0_bench::workload>(k1_bench::workloads),
                                     std::span<const k0_bench::workload>(k1_bench::aligned_workloads),
                                     std::span<const k0_bench::workload>(k1_bench::skewed_workloads),
                                     std::span<const k0_bench::workload>(k1_bench::late_workloads)})
                    check_grouped(argv[1], argv[2], argv[3], fixture, route, options);
            }
            return 0;
        }
        if (argc == 5 && (mode == "--gfx950-k1-release-v2-kk" || mode == "--gfx950-k1-release-v2-mn" ||
                          mode == "--gfx950-k1-release-v2-hhs-kk" || mode == "--gfx950-k1-release-v2-hhs-mn" ||
                          mode == "--gfx950-k1-release-v2-mk" || mode == "--gfx950-k1-release-v2-hhs-mk")) {
            constexpr k0_bench::workload guarded_layout_workloads[] = {
                {"odd-a-pitch", 16, 16, 64, 1, 1, 0},
                {"odd-b-pitch", 16, 16, 64, 1, 0, 1},
                {"shifted-a-base", 16, 16, 64, 1, 0, 0, 1, 0},
                {"shifted-b-base", 16, 16, 64, 1, 0, 0, 0, 1},
                {"edges-k-tail-two-batches-beta", 19, 17, 65, 2, 1, 3, 0, 0, 2},
                {"minimum-free-extent", 8, 8, 32},
            };
            constexpr k0_bench::workload combined_layout_workloads[] = {
                {"both-odd-pitches-shifted-bases-beta", 19, 17, 65, 2, 2, 2, 1, 1, 2},
                {"minimum-mk-n", 8, 1, 32},
            };
            const bool mk = mode.ends_with("-mk");
            const auto operands = parse_operand_layout(mk ? "a-free-b-k" : mode.ends_with("-kk") ? "b-k" : "a-free");
            const auto output = mode.starts_with("--gfx950-k1-release-v2-hhs-")
                ? matrix_storage::f16 : matrix_storage::f32;
            const grouped_replay_options options{.high_addresses = true, .target = ROCJITSU_CODE_TARGET_GFX950,
                .operands = operands, .output = output, .workgroup_word = 1 | (1 << 16), .verify_record_workspace = true,
                .operand_padding = {512, 512}, .verify_output_bytes = true,
                .packet = k1_bench::argument_packet::release_v2};
            for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                for (auto fixture : {std::span<const k0_bench::workload>(k1_bench::aligned_workloads),
                                     std::span<const k0_bench::workload>(guarded_layout_workloads)})
                    check_grouped(argv[1], argv[2], argv[3], fixture, route, options);
                if (mk)
                    check_grouped(argv[1], argv[2], argv[3], combined_layout_workloads, route, options);
            }
            return 0;
        }
        if (argc == 5 && mode == "--gfx950-k1-release-v2-guards") {
            grouped_replay_options options{.mode = grouped_case::unsupported_split,
                .high_addresses = true, .target = ROCJITSU_CODE_TARGET_GFX950,
                .workgroup_word = 1 | (1 << 16), .verify_record_workspace = true,
                .verify_output_bytes = true, .packet = k1_bench::argument_packet::release_v2,
                .expect_no_memory = true};
            const auto fixture = std::span(k1_bench::workloads).first(1);
            check_grouped(argv[1], argv[2], argv[3], fixture, k1_bench::route::packed, options);
            check_grouped(argv[1], argv[2], argv[3], fixture, k1_bench::route::external, options);
            options.mode = grouped_case::unsupported_ordinary;
            options.packet = k1_bench::argument_packet::full;
            check_grouped(argv[1], argv[2], argv[3], fixture, k1_bench::route::packed, options);
            return 0;
        }
        if (argc == 5 && mode == "--gfx950-k1-bundle-fixtures") {
            check_grouped_bundle_fixtures(argv[1], argv[2], argv[3], k1_bench::config.macro_tile,
                                          ROCJITSU_CODE_TARGET_GFX950);
            return 0;
        }
        if (argc == 6 && mode == "--gfx1250-k1-bundle-fixtures") {
            check_grouped_bundle_fixtures(argv[1], argv[2], argv[3], k1_tile(argv[5]),
                                          ROCJITSU_CODE_TARGET_GFX1250);
            return 0;
        }
        if (argc == 6 && std::string_view(argv[4]) == "--gfx1250-k0-long-k") {
            check_long_reduction(argv[1], argv[2], argv[3], gfx1250_geometry(argv[5]));
            return 0;
        }
        if (argc == 8 && std::string_view(argv[4]) == "--gfx950-k0-long-k") {
            const k0_bench::launch_geometry geometry{static_cast<unsigned>(std::stoul(argv[6])),
                                                     static_cast<unsigned>(std::stoul(argv[7])),
                                                     static_cast<unsigned>(std::stoul(argv[5]))};
            if (!k0_bench::valid_gfx950_geometry(geometry))
                throw std::invalid_argument("unsupported gfx950 long-K tile");
            check_long_reduction(argv[1], argv[2], argv[3], geometry, ROCJITSU_CODE_TARGET_GFX950);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--gfx950-k1-long-k") {
            check_grouped_long_reduction(argv[1], argv[2], argv[3], k1_bench::config.macro_tile,
                                         ROCJITSU_CODE_TARGET_GFX950);
            return 0;
        }
        if (argc == 6 && std::string_view(argv[4]) == "--gfx1250-k1-long-k") {
            check_grouped_long_reduction(argv[1], argv[2], argv[3], k1_tile(argv[5]));
            return 0;
        }
        if ((argc == 6 || argc == 7) && mode == "--gfx1250-fragment-split") {
            check_fragment_split(argv[1], argv[2], argv[3], gfx1250_geometry(argv[5]),
                                 argc == 7 ? argv[6] : nullptr, ROCJITSU_CODE_TARGET_GFX1250);
            return 0;
        }
        if (argc == 6 && mode == "--gfx942-narrow-split-row119") {
            check_gfx942_row119_split(argv[1], argv[2], argv[3], argv[5]);
            return 0;
        }
        if (argc == 5 && (mode == "--gfx942-narrow-split-row303-rejections" ||
                          mode == "--gfx942-narrow-split-row95-rejections" ||
                          mode == "--gfx942-narrow-split-row32-rejections")) {
            namespace split_k = k0_bench::split_k;
            const auto& selected = mode == "--gfx942-narrow-split-row32-rejections" ? split_k::row32
                : mode == "--gfx942-narrow-split-row95-rejections" ? split_k::row95 : split_k::row303;
            check_gfx942_four_split(argv[1], argv[2], argv[3], nullptr, selected, true);
            return 0;
        }
        if (argc == 6 && (mode == "--gfx942-narrow-split-row303" || mode == "--gfx942-narrow-split-row95" ||
                          mode == "--gfx942-narrow-split-row32")) {
            namespace split_k = k0_bench::split_k;
            const auto& selected = mode == "--gfx942-narrow-split-row32" ? split_k::row32
                : mode == "--gfx942-narrow-split-row95" ? split_k::row95 : split_k::row303;
            check_gfx942_four_split(argv[1], argv[2], argv[3], argv[5], selected);
            return 0;
        }
        if (argc == 6 && mode == "--gfx942-narrow-split-row327") {
            check_gfx942_row327_split(argv[1], argv[2], argv[3], argv[5]);
            return 0;
        }
        if (argc == 8 && mode == "--gfx90a-narrow-split") {
            const auto precision = parse_precision(argv[5], argv[6]);
            check_fragment_split(argv[1], argv[2], argv[3], {32, 32, 256}, argv[7],
                                 ROCJITSU_CODE_TARGET_GFX90A,
                                 {parse_operand_layout("b-k"), precision.bf16_inputs, 64, precision.output});
            std::cout << "Shifted split workspace detected\n";
            return 0;
        }
        if ((argc == 12 || argc == 13) && mode == "--k0-split-fixtures") {
            const auto target = operand_replay_target(argv[5]);
            const k0_bench::launch_geometry geometry{static_cast<unsigned>(std::stoul(argv[7])),
                                                     static_cast<unsigned>(std::stoul(argv[8])),
                                                     static_cast<unsigned>(std::stoul(argv[6]))};
            const auto depth = std::stoul(argv[9]);
            if (depth != 32 && depth != 64)
                throw std::invalid_argument("expected DepthU 32 or 64 for split workspace replay");
            const auto precision = parse_precision(argv[11], "f32");
            check_fragment_split(argv[1], argv[2], argv[3], geometry, argc == 13 ? argv[12] : nullptr,
                                 target, {parse_operand_layout(argv[10]), precision.bf16_inputs,
                                          static_cast<unsigned>(depth)});
            std::cout << "Shifted split workspace detected\n";
            return 0;
        }
        if (argc == 9 && mode == "--gfx950-fragment-split") {
            const k0_bench::launch_geometry geometry{static_cast<unsigned>(std::stoul(argv[6])),
                                                     static_cast<unsigned>(std::stoul(argv[7])),
                                                     static_cast<unsigned>(std::stoul(argv[5]))};
            if (!k0_bench::valid_gfx950_geometry(geometry))
                throw std::invalid_argument("unsupported gfx950 split tile");
            check_fragment_split(argv[1], argv[2], argv[3], geometry, argv[8], ROCJITSU_CODE_TARGET_GFX950);
            return 0;
        }
        if (argc == 5 && (mode == "--gfx1250-grid-kk-device-alpha" ||
                          mode == "--gfx1250-grid-kk-device-alpha-reject")) {
            check_gfx1250_grid_kk_device_alpha(argv[1], argv[2], argv[3], mode.ends_with("-reject"));
            return 0;
        }
        if ((argc == 6 || argc == 7) && mode == "--gfx1250-ordinary-depth64-tensor-dma") {
            const std::string_view layout = argc == 7 ? argv[5] : "default";
            if (layout != "default" && layout != "a-free")
                throw std::invalid_argument("ordinary Tensor DMA replay requires K/N or M/N operands");
            const std::string_view fixture = argv[argc - 1];
            if (fixture == "reject")
                reject_gfx1250_ordinary_tensor_launch(argv[1], argv[2], argv[3]);
            else
                check_gfx1250_catalog_row0(argv[1], argv[2], argv[3],
                    gfx1250_grid_row0(parse_operand_layout(layout)), fixture, true);
            return 0;
        }
        if (argc == 7 && mode == "--gfx1250-catalog-row0") {
            const auto launch = gfx1250_grid_row0(parse_operand_layout(argv[5]));
            if (std::string_view(argv[6]) == "vector") {
                for (bool half_bias : {false, true})
                    check_epilogue(argv[1], argv[2], argv[3], Activation::Relu, half_bias, false, launch);
                check_epilogue(argv[1], argv[2], argv[3], Activation::Relu, true, true, launch);
            } else {
                check_gfx1250_catalog_row0(argv[1], argv[2], argv[3], launch, argv[6]);
            }
            return 0;
        }
        if ((argc == 5 || argc == 6) && mode == "--gfx1250-grid-row0-kk-device-alpha") {
            namespace row = k0_bench::gfx1250_ordinary_row0;
            const auto geometry = gfx1250_grid_row0(parse_operand_layout("b-k"));
            const auto fixture = argc == 5 ? std::string_view{} : std::string_view(argv[5]);
            if (fixture == "mixed") {
                check_epilogue(argv[1], argv[2], argv[3], Activation::Relu, false, false, geometry, 0.5f);
                check_epilogue(argv[1], argv[2], argv[3], Activation::Relu, true, false, geometry, -0.0f);
                check_epilogue(argv[1], argv[2], argv[3], Activation::Relu, false, true, geometry, 0.5f);
            } else if (fixture.empty() || fixture == "full" || fixture == "edge") {
                const auto workload = fixture == "full" ? row::full : fixture == "edge" ? row::edge : small_device_alpha_case;
                check_gfx1250_grid_kk_device_alpha(argv[1], argv[2], argv[3], false, geometry, workload);
            } else {
                throw std::invalid_argument("unknown 256x128 K/K device alpha fixture");
            }
            return 0;
        }
        if (argc == 5 && mode == "--gfx1250-grid-row0-kk-device-alpha-reject") {
            check_gfx1250_grid_kk_device_alpha(argv[1], argv[2], argv[3], true,
                                               gfx1250_grid_row0(parse_operand_layout("b-k")));
            return 0;
        }
        if (argc == 6 && mode == "--gfx1250-catalog-row1") {
            const auto launch = gfx1250_grid_row1(parse_operand_layout(argv[5]));
            check_gfx1250_catalog_row1(argv[1], argv[2], argv[3], launch);
            for (bool half_bias : {false, true})
                check_epilogue(argv[1], argv[2], argv[3], Activation::Relu, half_bias, false, launch);
            check_epilogue(argv[1], argv[2], argv[3], Activation::Relu, true, true, launch);
            return 0;
        }
        if ((argc == 5 && std::string_view(argv[4]) == "--gfx1250-64x32") ||
            (argc == 6 && std::string_view(argv[4]) == "--gfx1250-fragment-grid")) {
            constexpr k0_bench::workload cases[]{
                {"aligned-multitile", 128, 64, 224},
                {"aligned-with-k-tail", 128, 64, 225},
                {"n-edge", 128, 65, 224},
                {"m-edge-beta", 97, 64, 127, 2, 0, 0, 0, 0, 2},
                {"m-second-fragment-boundary", 33, 29, 224},
                {"null-input-alpha-zero", 47, 37, 97, 2, 0, 0, 0, 0, 2, 0},
                {"odd-strides", 128, 64, 96, 1, 1, 1},
            };
            const auto geometry = gfx1250_geometry(argc == 5 ? "64x32" : argv[5]);
            for (const auto& workload : cases)
                check_gemm(argv[1], argv[2], argv[3], workload,
                           {.high_addresses = true, .gfx1250_geometry = geometry});
            const k0_bench::workload batches{"distinct-pointer-batches", 64, 33, 225, 2};
            check_gemm(argv[1], argv[2], argv[3], batches,
                       {.pointer_array = true, .align_first_batch_operands = true, .gfx1250_geometry = geometry});
            return 0;
        }
        if (argc == 7 && std::string_view(argv[4]) == "--gfx1250-wave-fragments-profile") {
            const auto geometry = gfx1250_geometry(argv[6]);
            constexpr k0_bench::workload cases[]{
                {"aligned", 128, 64, 224},
                {"large-aligned", 256, 256, 224},
                {"m-edge", 129, 64, 224},
                {"k-tail", 128, 64, 225},
            };
            const auto name = std::string_view(argv[5]);
            const auto it = std::ranges::find(cases, name, &k0_bench::workload::name);
            if (it == std::end(cases)) throw std::invalid_argument("unknown gfx1250 profile");
            check_gemm(argv[1], argv[2], argv[3], *it, {.collect_metrics = true, .gfx1250_geometry = geometry});
            return 0;
        }
        if (argc == 6 && std::string_view(argv[4]) == "--gfx1250-instruction-profile") {
            constexpr k0_bench::workload workloads[]{
                {"aligned", 64, 128, 224}, {"k-tail", 64, 128, 225},
                {"misaligned", 64, 128, 224, 1, 1, 1}, {"n-edge", 64, 129, 224},
            };
            const auto workload = std::ranges::find(workloads, std::string_view(argv[5]),
                                                    &k0_bench::workload::name);
            if (workload == std::end(workloads))
                throw std::invalid_argument("expected aligned, k-tail, misaligned, or n-edge");
            check_gemm(argv[1], argv[2], argv[3], *workload,
                       {.high_addresses = true, .collect_metrics = true});
            return 0;
        }
        if (argc == 6 && std::string_view(argv[4]) == "--gfx90a-instruction-profile") {
            const auto name = std::string_view(argv[5]);
            const auto& cases = k0_bench::prefetch_workloads;
            const auto workload = std::ranges::find(cases, name, &k0_bench::workload::name);
            if (workload == std::end(cases))
                throw std::invalid_argument("expected a K0 prefetch fixture name");
            check_gemm(argv[1], argv[2], argv[3], *workload,
                       {.high_addresses = true, .collect_metrics = true,
                        .target = ROCJITSU_CODE_TARGET_GFX90A});
            return 0;
        }
        if (argc == 6 && std::string_view(argv[4]) == "--gfx90a-k0-tail-profile") {
            const std::string_view name(argv[5]);
            constexpr k0_bench::workload workloads[]{
                {"full-blocks", 64, 64, 1024},
                {"one-element-tail", 64, 64, 1025},
                {"tail-odd-a-stride", 64, 64, 1025, 1, 1},
                {"tail-odd-b-stride", 64, 64, 1025, 1, 0, 1},
            };
            const auto workload = std::ranges::find(workloads, name, &k0_bench::workload::name);
            if (workload == std::end(workloads))
                throw std::invalid_argument("expected a gfx90a K0 tail fixture name");
            check_gemm(argv[1], argv[2], argv[3], *workload,
                       {.high_addresses = true, .collect_metrics = true,
                        .target = ROCJITSU_CODE_TARGET_GFX90A});
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--gfx90a-k0-tail-grid") {
            std::size_t checks = 0;
            for (const auto base_k : {0u, 32u, 64u, 1024u}) {
                for (unsigned remainder = 0; remainder != 32; ++remainder) {
                    const auto k = base_k + remainder;
                    for (const auto input : {
                             k0_bench::workload{"aligned", 32, 32, k},
                             k0_bench::workload{"odd-a", 32, 32, k, 1, 1},
                             k0_bench::workload{"odd-b", 32, 32, k, 1, 0, 1},
                             k0_bench::workload{"shifted-a", 32, 32, k, 1, 0, 0, 1},
                             k0_bench::workload{"shifted-b", 32, 32, k, 1, 0, 0, 0, 1},
                             k0_bench::workload{"edges-beta", 33, 35, k, 2, 0, 0, 0, 0, 1},
                             k0_bench::workload{"alpha-zero", 32, 32, k, 2, 0, 0, 0, 0, 1, 0},
                         }) {
                        check_gemm(argv[1], argv[2], argv[3], input,
                                   {.print_summary = false, .high_addresses = true,
                                    .stagger = 16, .target = ROCJITSU_CODE_TARGET_GFX90A});
                        ++checks;
                    }
                }
            }
            std::cout << checks << " gfx90a K0 tail-grid launches matched CPU GEMM and padding\n";
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--gfx90a-k0-tail-routes") {
            constexpr auto target = ROCJITSU_CODE_TARGET_GFX90A;
            const k0_bench::workload pointer_case{"aligned-pointer-array-tail", 64, 64, 97, 2};
            check_gemm(argv[1], argv[2], argv[3], pointer_case,
                       {.pointer_array = true, .stagger = 16,
                        .align_first_batch_operands = true, .target = target});
            if (!check_gemm(argv[1], argv[2], argv[3], pointer_case,
                            {.pointer_array = true, .wrong_second_a = true,
                             .align_first_batch_operands = true, .target = target}))
                throw std::runtime_error("wrong second-batch A base did not fail the tail oracle");
            constexpr k0_bench::workload split_cases[]{
                {"split-aligned-interleaved", 64, 64, 201, 2},
                {"split-aligned-coalesced", 64, 64, 201, 2},
                {"split-tail-only-interleaved", 64, 64, 17, 2},
                {"split-tail-only-coalesced", 64, 64, 17, 2},
            };
            for (const auto& input : split_cases)
                check_split_workspace(argv[1], argv[2], argv[3], input, false, nullptr, std::nullopt, target);
            if (!check_split_workspace(argv[1], argv[2], argv[3], split_cases[0], true, nullptr,
                                       std::nullopt, target))
                throw std::runtime_error("shifted split K0 tail workspace did not fail the oracle");
            std::cout << "5 gfx90a K0 tail route launches matched and both negative controls failed as expected\n";
            return 0;
        }
        if ((argc == 5 || argc == 8) && std::string_view(argv[4]) == "--gfx950-tail-grid") {
            k0_bench::launch_geometry geometry{32, 64, 256};
            if (argc == 8) {
                geometry = {static_cast<unsigned>(std::stoul(argv[6])),
                            static_cast<unsigned>(std::stoul(argv[7])),
                            static_cast<unsigned>(std::stoul(argv[5]))};
            }
            if (!k0_bench::valid_gfx950_geometry(geometry))
                throw std::invalid_argument("unsupported gfx950 tail-grid tile");
            check_cdna_tail_grid(argv[1], argv[2], argv[3], geometry, ROCJITSU_CODE_TARGET_GFX950);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--gfx90a-k0-fractional-tail-grid") {
            check_cdna_tail_grid(argv[1], argv[2], argv[3],
                                 {k0_bench::tile, k0_bench::tile, k0_bench::threads},
                                 ROCJITSU_CODE_TARGET_GFX90A);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--operand-grid") {
            check_operand_grid(argv[1], argv[2], argv[3]);
            return 0;
        }
        if ((argc == 5 || argc == 6) && std::string_view(argv[4]) == "--fractional-grid") {
            std::optional<k0_bench::launch_geometry> geometry;
            if (argc == 6)
                geometry = gfx1250_geometry(argv[5]);
            check_fractional_grid(argv[1], argv[2], argv[3], geometry);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--prefetch-grid") {
            check_prefetch_grid(argv[1], argv[2], argv[3]);
            return 0;
        }
        if ((argc == 5 || argc == 6) && std::string_view(argv[4]) == "--k1-prefetch-grid") {
            check_grouped_prefetch_grid(argv[1], argv[2], argv[3], false, k1_tile(argc == 6 ? argv[5] : "16x16"));
            return 0;
        }
        if ((argc == 5 || argc == 6) && std::string_view(argv[4]) == "--k1-all-tail-grid") {
            check_grouped_prefetch_grid(argv[1], argv[2], argv[3], true, k1_tile(argc == 6 ? argv[5] : "16x16"));
            return 0;
        }
        if ((argc == 5 || argc == 6) && std::string_view(argv[4]) == "--k1-record-boundaries") {
            check_grouped_record_boundaries(argv[1], argv[2], argv[3], k1_tile(argc == 6 ? argv[5] : "16x16"));
            return 0;
        }
        if ((argc == 5 || argc == 6) && std::string_view(argv[4]) == "--k1-mapping-grid") {
            check_grouped_mapping(argv[1], argv[2], argv[3], k1_tile(argc == 6 ? argv[5] : "16x16"));
            return 0;
        }
        if ((argc == 5 || argc == 6) && std::string_view(argv[4]) == "--k1-late-mapping-grid") {
            check_late_grouped_mapping(argv[1], argv[2], argv[3], k1_tile(argc == 6 ? argv[5] : "16x16"));
            return 0;
        }
        if ((argc == 5 || argc == 6) && std::string_view(argv[4]) == "--mapping-grid") {
            check_mapping(argv[1], argv[2], argv[3], gfx1250_geometry(argc == 6 ? argv[5] : "32x32"));
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--gfx90a-mapping-grid") {
            check_mapping(argv[1], argv[2], argv[3], {k0_bench::tile, k0_bench::tile, k0_bench::threads},
                          ROCJITSU_CODE_TARGET_GFX90A);
            return 0;
        }
        if (argc == 8 && std::string_view(argv[4]) == "--gfx950-mapping-grid") {
            const k0_bench::launch_geometry geometry{static_cast<unsigned>(std::stoul(argv[6])),
                static_cast<unsigned>(std::stoul(argv[7])), static_cast<unsigned>(std::stoul(argv[5]))};
            if (!k0_bench::valid_gfx950_geometry(geometry))
                throw std::invalid_argument("unsupported gfx950 mapping-grid tile");
            check_mapping(argv[1], argv[2], argv[3], geometry, ROCJITSU_CODE_TARGET_GFX950);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[4]) == "--k1") {
            for (auto route : {k1_bench::route::packed, k1_bench::route::external}) {
                check_grouped(argv[1], argv[2], argv[3], k1_bench::workloads, route);
                check_grouped(argv[1], argv[2], argv[3], k1_bench::skewed_workloads, route);
                check_grouped(argv[1], argv[2], argv[3], k1_bench::workloads, route,
                              {.mode = grouped_case::mixed_epilogues});
            }
            check_grouped(argv[1], argv[2], argv[3], k1_bench::workloads,
                          k1_bench::route::external, {.mode = grouped_case::wrong_second_a});
            check_grouped(argv[1], argv[2], argv[3], k1_bench::workloads,
                          k1_bench::route::external, {.mode = grouped_case::wrong_second_bias});
            return 0;
        }
        if (argc == 6 && std::string_view(argv[4]) == "--gfx950-32x64") {
            const std::string_view threads(argv[5]);
            if (threads != "256" && threads != "512")
                throw std::invalid_argument("gfx950 32x64 replay needs 256 or 512 work-items");
            check_gfx950_wide_tile(argv[1], argv[2], argv[3], threads == "256" ? 256 : 512);
            return 0;
        }
        if (argc == 8 && std::string_view(argv[4]) == "--gfx950-tile") {
            const auto threads = static_cast<unsigned>(std::stoul(argv[5]));
            const auto rows = static_cast<unsigned>(std::stoul(argv[6]));
            const auto columns = static_cast<unsigned>(std::stoul(argv[7]));
            if (!k0_bench::valid_gfx950_geometry({rows, columns, threads}))
                throw std::invalid_argument("unsupported experimental gfx950 tile");
            check_gfx950_wide_tile(argv[1], argv[2], argv[3], threads, rows, columns);
            const k0_bench::workload wide_case{"large-aligned-geometry", 256, 256, 224};
            check_gemm(argv[1], argv[2], argv[3], wide_case,
                       {.high_addresses = true, .gfx950_threads = threads, .gfx950_tile_rows = rows,
                        .gfx950_tile_columns = columns});
            return 0;
        }
        const bool explicit_rows = argc == 9;
        if ((argc == 7 || argc == 8 || explicit_rows)
            && std::string_view(argv[4]) == "--gfx950-instruction-profile") {
            const std::string_view threads(argv[5]), rows = explicit_rows ? argv[6] : "32",
                                   columns = argv[explicit_rows ? 7 : 6];
            constexpr k0_bench::workload workloads[]{
                {"large-aligned", 256, 256, 224},
                {"large-k-tail", 256, 256, 225, 1, 4},
                {"aligned", 64, 128, 224},
                {"k-tail", 64, 128, 225},
                {"misaligned-k-tail", 64, 128, 225, 1, 1},
                {"n-edge", 64, 129, 224},
            };
            const std::string_view name = argc >= 8 ? argv[argc - 1] : "aligned";
            const auto workload = std::ranges::find(workloads, name, &k0_bench::workload::name);
            const auto nthreads = static_cast<unsigned>(std::stoul(std::string(threads)));
            const auto tile_m = static_cast<unsigned>(std::stoul(std::string(rows)));
            const auto tile_n = static_cast<unsigned>(std::stoul(std::string(columns)));
            if (!k0_bench::valid_gfx950_geometry({tile_m, tile_n, nthreads}))
                throw std::invalid_argument("invalid gfx950 instruction profile geometry");
            if (workload == std::end(workloads))
                throw std::invalid_argument("expected gfx950 aligned, large-aligned, large-k-tail, k-tail, misaligned-k-tail, or n-edge");
            check_gemm(argv[1], argv[2], argv[3], *workload,
                       {.gfx950_threads = nthreads, .gfx950_tile_rows = tile_m,
                        .gfx950_tile_columns = tile_n, .collect_metrics = true});
            return 0;
        }
        const bool convert = argc == 6 && std::string_view(argv[4]) == "--conversion-image";
        if (argc != 4 && !convert)
            throw std::invalid_argument(
                "expected ROCJITSU_PROFILE CODE_OBJECT SYMBOL [--k1 | --operand-grid | --fractional-grid | "
                "--prefetch-grid | --k1-prefetch-grid | --k1-all-tail-grid | --k1-record-boundaries | "
                "--k1-mapping-grid | --k1-late-mapping-grid | "
                "--mapping-grid [SHAPE] | --gfx90a-mapping-grid | --gfx950-mapping-grid THREADS TILE_ROWS TILE_COLUMNS | "
                "--gfx90a-narrow-split AB CD CONVERTER_IMAGE | "
                "--gfx942-narrow-split-row95 CONVERTER_IMAGE | --gfx942-narrow-split-row119 CONVERTER_IMAGE | "
                "--gfx942-narrow-split-row303 CONVERTER_IMAGE | --gfx942-narrow-split-row327 CONVERTER_IMAGE | "
                "--gfx942-narrow-split-row32 CONVERTER_IMAGE | --gfx942-narrow-split-row{32,95,303}-rejections | "
                "--conversion-image IMAGE | --gfx950-32x64 256|512 | --gfx950-tile THREADS TILE_ROWS TILE_COLUMNS | "
                 "--gfx950-instruction-profile THREADS TILE_COLUMNS [WORKLOAD] | --gfx950-tail-grid [THREADS TILE_ROWS TILE_COLUMNS] | "
                "--fractional-grid [32x32|32x64|64x32|64x64] | "
                "--gfx1250-fragment-split SHAPE [CONVERSION_IMAGE] | "
                "--gfx950-fragment-split THREADS TILE_ROWS TILE_COLUMNS CONVERSION_IMAGE | "
                "--k0-split-fixtures TARGET THREADS TILE_ROWS TILE_COLUMNS DEPTH LAYOUT AB [CONVERTER] | "
                "--gfx1250-catalog-row1 default|a-free|a-free-b-k | "
                "--gfx1250-k0-long-k SHAPE | --gfx1250-k1-long-k TILE | "
                "--gfx950-k0-long-k THREADS TILE_ROWS TILE_COLUMNS | --gfx950-k1-long-k | "
                "--gfx950-k0-long-pointer-array THREADS TILE_ROWS TILE_COLUMNS | --gfx1250-k0-long-pointer-array SHAPE | "
                "--k0-operand-layout TARGET THREADS TILE_ROWS TILE_COLUMNS LAYOUT [AB CD] | "
                "--gfx942-preshuffled-a | "
                "--gfx942-compact-device ROW CD original|llvm | --gfx90a-compact-device CD | --gfx90a-free64 ROW CD original|llvm | --k1-operand-layout TARGET LAYOUT [TILE [AB CD]] | "
                "--gfx942-k1-bbs-row1958 | --gfx942-k1-k-n-64x32 hhs|bbs [64|128] | --gfx942-k1-k-n-16x128 hhs|bbs 32|64 | --gfx942-k1-k-n-32x64 hhs|bbs | --gfx942-k1-fragmented TILE FORMAT kn|kk DEPTH | --gfx942-k1-am-bn|--gfx942-k1-am-bk f16|f32 [32|64|128] [16x16|32x16|64x16|16x64|32x32] [writer-slack] | "
                "--gfx942-k1-source-swap|--gfx942-k1-source-swap-wgm8|--gfx942-k1-source-swap-stagger8|--gfx942-k1-k-k CD DEPTH TILE [writer-slack] | --gfx942-k1-k-k CD 32 16x16 grid-based | "
                "--gfx942-k1-k-k-wgm8 TILE [bf16] | --gfx942-k1-bundle-fixtures | --gfx950-k1-bundle-fixtures | "
                "--gfx950-k1-release-v2 | --gfx950-k1-release-v2-hhs | --gfx950-k1-release-v2-guards | "
                "--gfx950-k1-release-v2-kk | --gfx950-k1-release-v2-mn | "
                "--gfx950-k1-release-v2-hhs-kk | --gfx950-k1-release-v2-hhs-mn | "
                "--gfx950-k1-release-v2-mk | --gfx950-k1-release-v2-hhs-mk | "
                "--gfx1100-k1-bundle-fixtures | --gfx1250-k1-bundle-fixtures TILE | "
                "--k1-cdna gfx90a|gfx950 | --gfx950-k1-tail-grid | "
                "--k1-instruction-profile packed|external aligned|holdout|late-records [TILE] | "
                "--gfx1250-instruction-profile aligned|k-tail|misaligned|n-edge | "
                "--gfx90a-instruction-profile PREFETCH_CASE | "
                "--gfx90a-k0-tail-profile CASE | --gfx90a-k0-tail-grid | --gfx90a-k0-tail-routes | "
                "--gfx90a-k0-fractional-tail-grid | --gfx90a-k1-route-profile ROUTE FIXTURE | "
                "--gfx90a-k1-route-grid | --gfx90a-k1-tail-grid]");
        for (const auto& workload : cases)
            check_gemm(argv[1], argv[2], argv[3], workload);
        const k0_bench::workload staggered{"aligned-staggered-groups", 64, 64, 224, 2};
        check_gemm(argv[1], argv[2], argv[3], staggered, {.stagger = 16});
        for (const auto& workload : k0_bench::pointer_array_workloads)
            check_gemm(argv[1], argv[2], argv[3], workload,
                       {.pointer_array = true, .stagger = workload.name.ends_with("-staggered") ? 16u : 0u});
        const k0_bench::workload mixed_alignment{"pointer-array-mixed-alignment", 64, 64, 225, 2, 4};
        check_gemm(argv[1], argv[2], argv[3], mixed_alignment,
                   {.pointer_array = true, .stagger = 16, .align_first_batch_operands = true});
        if (!check_gemm(argv[1], argv[2], argv[3], k0_bench::pointer_array_workloads[0], {.pointer_array = true, .wrong_second_a = true}))
            throw std::runtime_error("wrong second-batch A base did not fail the batch oracle");
        std::cout << "wrong second-batch A base rejected by the CPU GEMM comparison\n";
        for (const auto& workload : k0_bench::split_workspace_workloads)
            check_split_workspace(argv[1], argv[2], argv[3], workload, false, convert ? argv[5] : nullptr);
        for (const auto& workload : aligned_split_cases)
            check_split_workspace(argv[1], argv[2], argv[3], workload, false, convert ? argv[5] : nullptr);
        if (!check_split_workspace(argv[1], argv[2], argv[3], k0_bench::split_workspace_workloads[0], true))
            throw std::runtime_error("wrong workspace offset did not fail the split oracle and overwrite the guard");
        std::cout << "wrong workspace offset rejected by the split-plane and guard comparison\n";
        for (auto activation : {Activation::None, Activation::Relu, Activation::Clamp,
                                Activation::Gelu, Activation::Sigmoid, Activation::Silu})
            for (bool half_bias : {false, true})
                check_epilogue(argv[1], argv[2], argv[3], activation, half_bias);
        check_epilogue(argv[1], argv[2], argv[3], Activation::Clamp, false, true);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
