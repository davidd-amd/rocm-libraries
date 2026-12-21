// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../app/k1-configuration.hpp"
#include "../app/k1-grouped.hpp"
#include "k0-inputs.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <span>

namespace k1_bench {

inline constexpr k0_bench::workload workloads[] = {
    {"full-tile", 16, 16, 128},
    {"m-edge-strided-batches", 19, 9, 65, 2, 0, 0, 0, 0, 2},
    {"n-edge", 9, 33, 32},
};

inline constexpr k0_bench::workload aligned_workloads[] = {
    {"16x16", 16, 16, 224},
    {"32x16", 32, 16, 256},
    {"16x32", 16, 32, 160},
};

inline constexpr k0_bench::workload skewed_workloads[] = {
    {"tiny-tail", 7, 9, 33},
    {"many-tiles", 79, 65, 97, 1, 1, 0},
    {"skinny-batched", 9, 17, 16, 2},
    {"both-edges-beta", 18, 20, 61, 1, 0, 1, 0, 0, 2},
    {"large-batched", 65, 96, 97, 2, 1, 1},
    {"tiny-beta", 3, 5, 15, 1, 0, 0, 0, 0, 1},
    {"three-batches", 31, 16, 64, 3},
    {"n-edge-tail", 16, 33, 87},
    {"late-batched-beta", 47, 19, 33, 2, 1, 0, 0, 0, 2},
};

inline constexpr auto late_workloads = [] {
    std::array<k0_bench::workload, 129> records;
    records.fill({"empty", 0, 16, 32});
    records[5] = {"early", 16, 16, 128};
    records[64] = {"middle", 16, 32, 64};
    records[128] = {"late", 32, 16, 96};
    return records;
}();

inline constexpr auto sparse_workloads = [] {
    std::array<k0_bench::workload, 129> sparse;
    sparse.fill({"empty", 0, 16, 32});
    sparse[31] = {"aligned-long", 16, 16, 512};
    sparse[63] = {"odd-batched-tail", 17, 19, 513, 2, 1, 1, 0, 0, -0.5f};
    sparse[127] = {"zero-alpha", 16, 17, 33, 1, 0, 0, 0, 0, 1, 0};
    sparse[128] = {"shifted-operand", 17, 16, 513, 1, 0, 0, 1, 0, 1};
    return sparse;
}();

inline constexpr auto layout = tensilelite::app::k1_launch_argument_layout;
inline constexpr auto config = tensilelite::app::k1_configuration;
inline constexpr auto gfx1250_wide_tile = tensilelite::app::k1_32x16_wmma32_configuration.macro_tile;
inline constexpr std::array gfx1250_tiles{
    config.macro_tile,
    gfx1250_wide_tile,
    tensilelite::app::k1_16x32_wmma32_configuration.macro_tile,
    tensilelite::app::k1_32x32_wmma32_configuration.macro_tile};

inline unsigned gfx1250_tile_index(std::string_view tile) {
    if (tile == "16x16") return 0;
    if (tile == "32x16") return 1;
    if (tile == "16x32") return 2;
    if (tile == "32x32") return 3;
    throw std::invalid_argument("unsupported gfx1250 K1 tile");
}
inline constexpr auto packed_layout = tensilelite::codegen::k0::grouped_layout;
inline constexpr auto external_layout = tensilelite::codegen::k1::external_layout;
inline constexpr std::size_t launch_header_bytes = offsetof(k0_bench::launch_args, m);
static_assert(layout.payload_bytes == launch_header_bytes + packed_layout.size);
static_assert(offsetof(k0_bench::launch_args, optional) < layout.payload_bytes);
static_assert(packed_layout.table_entry_bytes == sizeof(std::uint32_t));

constexpr unsigned workgroups(const k0_bench::launch_args& args, std::array<unsigned, 2> tile = config.macro_tile) {
    if (tile[0] == 0 || tile[1] == 0)
        throw std::invalid_argument("K1 tile dimensions must be positive");
    const auto tiles_x = args.m / tile[0] + (args.m % tile[0] != 0);
    const auto tiles_y = args.n / tile[1] + (args.n % tile[1] != 0);
    const auto groups = std::uint64_t{tiles_x} * tiles_y;
    if (args.batches && groups > std::numeric_limits<std::uint32_t>::max() / args.batches)
        throw std::overflow_error("K1 record workgroups exceed the 32-bit launch field");
    return static_cast<std::uint32_t>(groups * args.batches);
}

inline auto ordered_skewed_workloads(std::string_view order) {
    auto ordered = std::to_array(skewed_workloads);
    if (order == "original")
        return ordered;
    if (order != "largest-first" && order != "smallest-first")
        throw std::invalid_argument("expected original, largest-first, or smallest-first skewed record order");
    const auto groups = [](const k0_bench::workload& size) {
        k0_bench::launch_args args{};
        args.m = size.m;
        args.n = size.n;
        args.batches = size.batches;
        return workgroups(args);
    };
    std::ranges::stable_sort(ordered, [=](unsigned left, unsigned right) {
        return order == "largest-first" ? left > right : left < right;
    }, groups);
    return ordered;
}

enum class route : std::uint32_t { packed = 1, external = 2 };
enum class argument_packet { full, compact, release_v2, scaled_fp8 };

inline constexpr auto compact_layout = tensilelite::app::k1_hss_compact_layout;
inline constexpr auto compact_packed_bytes = compact_layout.payload_bytes - launch_header_bytes;
static_assert(compact_packed_bytes == 88);
static_assert(compact_layout.segment_bytes == 104);
static_assert(external_layout.stride == 196);

inline constexpr auto scaled_fp8_layout = tensilelite::codegen::k1::scaled_fp8_b_layout;
inline constexpr auto scaled_fp8_packed_bytes = scaled_fp8_layout.payload_bytes - launch_header_bytes;

struct scalar_ab_addresses {
    std::uint64_t a, b;
};

inline constexpr auto packed_scale_a_offset = scaled_fp8_layout.find("AddressScaleA").offset - launch_header_bytes;
inline constexpr auto external_scale_a_offset = tensilelite::codegen::k1::scalar_ab_external_slots[0].offset;
static_assert(scaled_fp8_layout.segment_bytes == 160 && scaled_fp8_packed_bytes == 140);
static_assert(packed_scale_a_offset == 88 && external_scale_a_offset == 112);
static_assert(sizeof(scalar_ab_addresses) == 16 && offsetof(scalar_ab_addresses, b) == 8);

constexpr auto packet_bytes(argument_packet packet) {
    if (packet == argument_packet::scaled_fp8)
        return scaled_fp8_layout.segment_bytes;
    return packet == argument_packet::compact ? compact_layout.segment_bytes : layout.segment_bytes;
}

struct alignas(8) launch_args {
    std::uint32_t header, gsu, mapping, workgroups;
    std::uint64_t records;
    std::array<std::byte, layout.segment_bytes - launch_header_bytes - sizeof(records)> unused{};
};

static_assert(sizeof(launch_args) == layout.segment_bytes);
static_assert(offsetof(launch_args, records) == launch_header_bytes);

struct scaled_fp8_launch_args {
    launch_args grouped;
    std::array<std::byte, scaled_fp8_layout.segment_bytes - sizeof(launch_args)> unused{};
};

static_assert(sizeof(scaled_fp8_launch_args) == 160 && alignof(scaled_fp8_launch_args) == 8);

struct grouped_launch {
    std::vector<std::byte> records;
    std::uint32_t count = 0;
    std::uint32_t groups = 0;
    route argument_route;
    argument_packet packet_format;

    grouped_launch(std::span<const k0_bench::launch_args> inputs, route argument_route,
                   std::array<unsigned, 2> tile = config.macro_tile,
                   argument_packet packet = argument_packet::full,
                   std::span<const scalar_ab_addresses> scales = {})
        : count(static_cast<std::uint32_t>(inputs.size())), argument_route(argument_route), packet_format(packet) {
        using field = tensilelite::codegen::ExternalField;
        const bool scaled = packet == argument_packet::scaled_fp8;
        if (scaled ? scales.size() != inputs.size() : !scales.empty())
            throw std::invalid_argument("scaled FP8 requires one A/B scalar pointer pair per grouped record");
        const bool packed = argument_route == route::packed;
        const auto prefix = packed ? inputs.size() * packed_layout.table_entry_bytes : 0;
        const auto packed_stride = scaled ? scaled_fp8_packed_bytes :
            packet == argument_packet::compact ? compact_packed_bytes : packed_layout.size;
        const auto stride = packed ? packed_stride : external_layout.stride;
        records.resize(prefix + stride * inputs.size());
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            auto& input = inputs[i];
            auto* record = records.data() + prefix + i * stride;
            const auto record_groups = workgroups(input, tile);
            if (record_groups > std::numeric_limits<std::uint32_t>::max() - groups)
                throw std::overflow_error("K1 grouped workgroups exceed the 32-bit launch field");
            if (packed) {
                const auto start = record_groups == 0 ? 0u : groups;
                std::memcpy(records.data() + i * packed_layout.table_entry_bytes, &start, sizeof(start));
                const auto* payload = reinterpret_cast<const std::byte*>(&input) + launch_header_bytes;
                if (packet == argument_packet::release_v2) {
                    // These offsets come from the shipped v2 image, independently of the generator layout.
                    const auto put = [&](std::size_t offset, const auto& value) {
                        std::memcpy(record + offset, &value, sizeof(value));
                    };
                    put(0, std::array{input.m, input.n, input.batches, input.k});
                    put(16, std::array{input.d, input.c, input.a, input.b});
                    put(48, std::array{input.stride_d, input.batch_d, input.stride_c, input.batch_c,
                                       input.stride_a, input.batch_a, input.stride_b, input.batch_b});
                    put(80, std::array{input.alpha, input.beta});
                    auto output = k0_bench::read_epilogue(input);
                    output.bias_stride = 0;
                    std::memcpy(record + 88, &output, k0_bench::epilogue_bytes);
                } else if (scaled) {
                    std::memcpy(record, payload, packed_scale_a_offset);
                    std::memcpy(record + packed_scale_a_offset, &scales[i], sizeof(scales[i]));
                    std::memcpy(record + packed_scale_a_offset + sizeof(scales[i]), payload + packed_scale_a_offset,
                                packed_layout.size - packed_scale_a_offset);
                } else {
                    std::memcpy(record, payload, packed_stride);
                }
            } else {
                auto put = [&](field name, const auto& value) {
                    std::memcpy(record + external_layout.field(name).offset, &value, sizeof(value));
                };
                put(field::m, input.m);
                put(field::n, input.n);
                put(field::batch_count, input.batches);
                put(field::k, input.k);
                put(field::a, input.a);
                put(field::b, input.b);
                put(field::c, input.c);
                put(field::d, input.d);
                put(field::strides_a, std::array{input.stride_a, input.batch_a});
                put(field::strides_b, std::array{input.stride_b, input.batch_b});
                put(field::strides_c, std::array{input.stride_c, input.batch_c});
                put(field::strides_d, std::array{input.stride_d, input.batch_d});
                put(field::alpha, input.alpha);
                put(field::beta, input.beta);
                const auto output = k0_bench::read_epilogue(input);
                put(field::scale_alpha_vector, output.scale);
                put(field::bias, output.bias);
                put(field::bias_type, output.bias_type);
                if (scaled && output.bias_stride != 0)
                    throw std::invalid_argument("external scaled FP8 bias must be shared across batches");
                put(field::stride_bias, packet == argument_packet::release_v2 ? 0u : output.bias_stride);
                if (scaled)
                    std::memcpy(record + external_scale_a_offset, &scales[i], sizeof(scales[i]));
                put(field::activation_alpha, output.activation_alpha);
                put(field::activation_beta, output.activation_beta);
                put(field::activation_type, output.activation_type);
            }
            groups += record_groups;
        }
    }

    launch_args arguments(std::uint64_t device_records) const {
        return {(static_cast<std::uint32_t>(argument_route) << 30) | count, 1, 0, groups, device_records};
    }
};

}
