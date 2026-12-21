// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "epilogue-inputs.hpp"
#include "../stream-k-launch.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace k0_bench::stream_k {

using tensilelite::kernel::contiguous_axis;
using tensilelite::kernel::operand_layout;

inline constexpr launch_geometry geometry{160, 32, 256};
inline constexpr unsigned device_guard_words = 32;
inline constexpr std::uint64_t flag_address = 0x800000;
inline constexpr std::size_t segment_bytes = 216;

enum class packet_change { none, dynamic, partial, no_uniform, null_flags };

struct replay_mode {
    unsigned persistent_grid = 0;
    packet_change change = packet_change::none;
};

inline auto pack_launch(const launch_args& ordinary, std::span<const std::byte> schedule, std::uint32_t grid,
                        std::uint32_t mapping, std::uint64_t flags, std::uint64_t workspace)
{
    constexpr std::size_t flags_offset = 64;
    constexpr std::size_t schedule_offset = 72;
    constexpr std::size_t alpha_offset = 96;
    constexpr std::size_t workspace_offset = 104;
    constexpr std::size_t d_offset = 112;
    if (ordinary.header != 0 || ordinary.gsu != 1 || ordinary.wgm != 0 ||
        schedule.size() != alpha_offset - schedule_offset)
        throw std::invalid_argument("Expected one strided Stream-K record and six schedule words");

    std::array<std::byte, segment_bytes> packet{};
    const auto source = std::as_bytes(std::span(&ordinary, 1));
    std::memcpy(packet.data(), source.data(), flags_offset);
    const std::array<std::uint32_t, 4> header{1, 0, mapping, grid};
    std::memcpy(packet.data(), header.data(), sizeof(header));
    std::memcpy(packet.data() + flags_offset, &flags, sizeof(flags));
    std::memcpy(packet.data() + schedule_offset, schedule.data(), schedule.size());
    std::memcpy(packet.data() + alpha_offset, source.data() + offsetof(launch_args, alpha), 2 * sizeof(float));
    std::memcpy(packet.data() + workspace_offset, &workspace, sizeof(workspace));
    std::memcpy(packet.data() + d_offset, source.data() + offsetof(launch_args, d),
                source.size() - offsetof(launch_args, d));
    return packet;
}

inline auto pack_dynamic(const launch_args& ordinary, const tensilelite::stream_k::dynamic_words& schedule,
                         std::uint64_t workspace)
{
    return pack_launch(ordinary, std::as_bytes(std::span(&schedule, 1)), schedule.workgroups,
                       tensilelite::stream_k::gfx950_xcc_mapping, flag_address, workspace);
}

inline auto pack(const launch_args& ordinary, replay_mode mode)
{
    using tensilelite::stream_k::words;
    const auto grid = mode.persistent_grid ? mode.persistent_grid : ordinary.groups;
    const auto iterations = std::max(1u, ordinary.k / 32 + (ordinary.k % 32 != 0));
    if (mode.persistent_grid && mode.persistent_grid >= ordinary.groups)
        throw std::invalid_argument("Expected a strided Stream-K replay with identity workgroup mapping");

    // Pinned host magicNumberAlg2 results for the K counts used by these fixtures.
    constexpr std::array<std::array<std::uint32_t, 2>, 4> divisors{{
        {0, 0x80000000u}, {0x80000000u, 0}, {0xaaaaaaabu, 1}, {0x40000000u, 0},
    }};
    if (iterations > divisors.size())
        throw std::invalid_argument("Stream-K fixture requires a recorded host divisor");
    const auto [multiplier, shift] = divisors[iterations - 1];
    words schedule{iterations, multiplier, shift,
                   mode.persistent_grid ? 0 : iterations, grid,
                   mode.persistent_grid ? 0 : ordinary.groups};
    if (mode.persistent_grid && mode.change != packet_change::no_uniform)
        schedule.divisor_shift_and_modes |= tensilelite::stream_k::uniform_order;
    if (mode.change == packet_change::dynamic)
        schedule.divisor_shift_and_modes |= tensilelite::stream_k::hybrid_dynamic;
    if (mode.change == packet_change::partial)
        schedule.stream_tiles = schedule.iterations_per_workgroup = 1;

    return pack_launch(ordinary, std::as_bytes(std::span(&schedule, 1)), grid, 0,
                       mode.change == packet_change::null_flags ? 0 : flag_address, 0);
}

enum class block_depth : unsigned { k32 = 32, k64 = 64, k128 = 128 };

enum class fixture_data { periodic, cancellation, workspace_markers };
enum class fixture_epilogue { alpha_beta, relu_fp32_bias, relu_fp16_bias };
enum class workspace_alignment { align16, offset4 };

struct matrix_formats {
    tensilelite::codegen::k0_output_format inputs = tensilelite::codegen::k0_output_format::f16;
    tensilelite::kernel::cd_format output = tensilelite::kernel::cd_format::f32;
};

struct verification_case {
    workload dimensions;
    unsigned grid;
    fixture_data inputs;
    block_depth depth = block_depth::k128;
    fixture_epilogue epilogue = fixture_epilogue::alpha_beta;
    workspace_alignment workspace = workspace_alignment::align16;
    std::optional<unsigned> split_tail_tiles = std::nullopt;
};

constexpr unsigned workspace_front_guard(const verification_case& test)
{
    return device_guard_words + (test.workspace == workspace_alignment::offset4);
}

inline constexpr verification_case row162_edge{
    {"row162-cancellation-edge", 321, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f}, 11, fixture_data::cancellation};
inline constexpr verification_case row162_dense{
    {"row162-dense", 2560, 1024, 4096, 1, 0, 0, 0, 0, 2, 0.5f}, 256, fixture_data::periodic};
inline constexpr unsigned row162_depth = static_cast<unsigned>(block_depth::k128);
inline constexpr unsigned aligned_operand_elements = 8;

struct workspace_layout {
    launch_geometry tile;
    unsigned vector_width = 1;
    unsigned native_wave_rows = 0;
    unsigned native_fragment_rows = 0;

    constexpr unsigned tile_values() const { return tile.rows * tile.columns; }

    constexpr std::array<unsigned, 2> cell(unsigned slot) const
    {
        constexpr unsigned wave_size = 64;
        constexpr unsigned fragment = 16;
        constexpr unsigned waves_m = 2;
        const auto m_groups = tile.rows / (fragment * waves_m * vector_width);
        const auto serial = slot / vector_width % tile.threads;
        const auto ordinal = slot / (tile.threads * vector_width);
        const auto wave = serial / wave_size;
        const auto lane = serial % wave_size;
        if (native_wave_rows) {
            const auto wave_columns = tile.threads / (wave_size * native_wave_rows);
            const auto row_block = wave % native_wave_rows + ordinal % native_fragment_rows * native_wave_rows;
            const auto col_block = wave / native_wave_rows + ordinal / native_fragment_rows * wave_columns;
            return {fragment * row_block + vector_width * (lane / fragment) + slot % vector_width,
                    fragment * col_block + lane % fragment};
        }
        if (tile.rows == 32 && tile.columns == 64 && vector_width == 1) {
            const auto row = fragment * (wave % waves_m) + lane % fragment;
            const auto col = 2 * fragment * (wave / waves_m) + 8 * (lane / fragment) + ordinal;
            return {row, col};
        }
        const auto row = ((wave % waves_m + waves_m * (ordinal % m_groups)) * fragment
                          + lane % fragment) * vector_width + slot % vector_width;
        const auto col = wave / waves_m * fragment + lane / fragment * 4 + ordinal / m_groups;
        return {row, col};
    }
};

inline constexpr workspace_layout scalar_160x32{geometry};
inline constexpr workspace_layout scalar_96x32{{96, 32, 256}};
inline constexpr workspace_layout scalar_32x32{{32, 32, 256}};
inline constexpr workspace_layout scalar_32x64{{32, 64, 256}};
static_assert(scalar_32x64.cell(16) == std::array{0u, 8u});
static_assert(scalar_32x64.cell(128) == std::array{0u, 32u});
static_assert(scalar_32x64.cell(2047) == std::array{31u, 63u});
inline constexpr workspace_layout packed_128x32{{128, 32, 256}, 4};
inline constexpr workspace_layout packed_64x32{{64, 32, 256}, 2};

static_assert(scalar_160x32.cell(256) == std::array{32u, 0u});
static_assert(scalar_96x32.cell(768) == std::array{0u, 1u});
static_assert(scalar_32x32.cell(256) == std::array{0u, 1u});
static_assert(packed_128x32.cell(16) == std::array{16u, 0u});
static_assert(packed_64x32.cell(16) == std::array{16u, 0u});
static_assert(packed_128x32.cell(1024) == std::array{0u, 1u});
static_assert(packed_64x32.cell(512) == std::array{0u, 1u});

struct catalog_profile {
    unsigned parts;
    std::array<verification_case, 2> cases;
    workspace_layout workspace = scalar_160x32;
    matrix_formats formats{};
    operand_layout operands{};
};

inline constexpr catalog_profile row31{
    2, std::array{
        verification_case{{"row31-aligned", 320, 32, 128, 1, 0, 0, 0, 0, 2, 0.5f}, 4, fixture_data::periodic, block_depth::k32},
        verification_case{{"row31-batched-edge-k-tail", 321, 35, 65, 2, 4, 4, 0, 0, 2, 0.5f},
                          9, fixture_data::periodic, block_depth::k32},
    }};
inline constexpr catalog_profile row111{
    3, std::array{
        verification_case{{"row111-aligned", 320, 32, 448, 1, 0, 0, 0, 0, 2, 0.5f}, 6, fixture_data::periodic, block_depth::k64},
        verification_case{{"row111-batched-edge-k-tail", 321, 35, 257, 2, 4, 4, 0, 0, 2, 0.5f},
                          9, fixture_data::periodic, block_depth::k64},
    }};

inline constexpr catalog_profile row170{
    4, std::array{
        verification_case{{"row170-aligned", 192, 32, 1280, 1, 0, 0, 0, 0, 2, 0.5f}, 8, fixture_data::periodic},
        verification_case{{"row170-batched-edge-k-tail", 193, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f}, 11, fixture_data::cancellation},
    }, scalar_96x32};
inline constexpr catalog_profile row180_32x64_hss_kn{
    4, std::array{
        verification_case{{"row180-32x64-aligned", 128, 128, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          32, fixture_data::periodic, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row180-32x64-batched-edge-k-tail", 65, 67, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp32_bias},
    }, scalar_32x64};

constexpr catalog_profile bbs_mixed_profile(operand_layout operands) {
    return {4, std::array{
        verification_case{{"mixed-four-part-batched-edges", 65, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          9, fixture_data::cancellation, block_depth::k128, fixture_epilogue::alpha_beta,
                          workspace_alignment::align16, 5},
        verification_case{{"mixed-four-part-workspace-markers", 193, 35, 512, 1, 0, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::workspace_markers, block_depth::k128, fixture_epilogue::alpha_beta,
                          workspace_alignment::align16, 5},
    }, scalar_32x32, {tensilelite::codegen::k0_output_format::bf16, tensilelite::kernel::cd_format::bf16},
       operands};
}

struct bbs_mixed_comparison {
    std::string_view name;
    catalog_profile profile;
    unsigned original_lds_bytes;
};

inline constexpr unsigned bbs_mixed_llvm_lds_bytes = 4484;
inline constexpr std::array bbs_mixed_comparisons{
    bbs_mixed_comparison{"181-mixed-bbs-kn", bbs_mixed_profile({}), 17920},
    bbs_mixed_comparison{"193-mixed-bbs-kk",
        bbs_mixed_profile({contiguous_axis::reduction, contiguous_axis::reduction}), 84480},
    bbs_mixed_comparison{"181-mixed-bbs-mk",
        bbs_mixed_profile({contiguous_axis::free, contiguous_axis::reduction}), 84480},
    bbs_mixed_comparison{"162-mixed-bbs-mn",
        bbs_mixed_profile({contiguous_axis::free, contiguous_axis::free}), 67584},
};

constexpr const bbs_mixed_comparison* find_bbs_mixed_comparison(std::string_view name) {
    for (const auto& comparison : bbs_mixed_comparisons)
        if (comparison.name == name)
            return &comparison;
    return nullptr;
}

inline constexpr catalog_profile row181{
    4, std::array{
        verification_case{{"row181-aligned", 64, 32, 1280, 1, 0, 0, 0, 0, 2, 0.5f}, 8, fixture_data::periodic},
        verification_case{{"row181-batched-edge-k-tail", 65, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f}, 11, fixture_data::cancellation},
    }, scalar_32x32};

inline constexpr catalog_profile row166{
    4, std::array{
        verification_case{{"row166-aligned-markers", 256, 32, 1280, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::workspace_markers},
        verification_case{{"row166-batched-edge-k-tail", 257, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation},
    }, packed_128x32};
inline constexpr catalog_profile row175{
    4, std::array{
        verification_case{{"row175-aligned-markers", 128, 32, 1280, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::workspace_markers},
        verification_case{{"row175-batched-edge-k-tail", 129, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation},
    }, packed_64x32};

inline constexpr matrix_formats hhs_formats{tensilelite::codegen::k0_output_format::f16,
                                            tensilelite::kernel::cd_format::f16};
inline constexpr matrix_formats bss_formats{tensilelite::codegen::k0_output_format::bf16,
                                            tensilelite::kernel::cd_format::f32};
inline constexpr catalog_profile row161{
    4, std::array{
        verification_case{{"row161-aligned", 320, 32, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::periodic, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row161-batched-edge-k-tail", 321, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp16_bias},
    }, scalar_160x32, hhs_formats};
inline constexpr catalog_profile row162_bss{
    4, std::array{
        verification_case{{"row162-bss-aligned", 320, 32, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::periodic, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row162-bss-batched-edge-k-tail", 321, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp32_bias},
    }, scalar_160x32, bss_formats};
inline constexpr catalog_profile row165{
    4, std::array{
        verification_case{{"row165-aligned-markers", 256, 32, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::workspace_markers, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row165-offset4-batched-edge", 257, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp16_bias,
                          workspace_alignment::offset4},
    }, packed_128x32, hhs_formats};
inline constexpr catalog_profile row166_bss{
    4, std::array{
        verification_case{{"row166-bss-aligned-markers", 256, 32, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::workspace_markers, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row166-bss-offset4-batched-edge", 257, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp32_bias,
                          workspace_alignment::offset4},
    }, packed_128x32, bss_formats};
inline constexpr catalog_profile row174{
    4, std::array{
        verification_case{{"row174-aligned-markers", 128, 32, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::workspace_markers, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row174-batched-edge-k-tail", 129, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp16_bias},
    }, packed_64x32, hhs_formats};
inline constexpr catalog_profile row158{
    4, std::array{
        verification_case{{"row158-aligned", 320, 32, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::periodic, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row158-batched-edge-k-tail", 321, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp32_bias},
    }, scalar_160x32, {}, {contiguous_axis::free, contiguous_axis::reduction}};
inline constexpr catalog_profile row169{
    4, std::array{
        verification_case{{"row169-aligned", 320, 32, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::periodic, block_depth::k128, fixture_epilogue::relu_fp32_bias},
        verification_case{{"row169-batched-edge-k-tail", 321, 35, 513, 2, 4, 4, 0, 0, 2, 0.5f},
                          11, fixture_data::cancellation, block_depth::k128, fixture_epilogue::relu_fp32_bias},
    }, scalar_160x32, {}, {contiguous_axis::reduction, contiguous_axis::reduction}};

constexpr catalog_profile hhs_packed_n64(operand_layout operands, unsigned wave_rows,
                                         unsigned fragment_rows)
{
    return {4, std::array{
        verification_case{{"hhs-packed-two-tiles-k512", 64, 64, 512, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::workspace_markers},
        verification_case{{"hhs-packed-two-tiles-k2049", 64, 64, 2049, 1, 0, 0, 0, 0, 2, 0.5f},
                          8, fixture_data::workspace_markers},
    }, {{32, 64, 256}, 4, wave_rows, fragment_rows},
       {tensilelite::codegen::k0_output_format::f16, tensilelite::kernel::cd_format::f16},
       operands};
}

inline constexpr auto row153_32x64_hhs_mn_packed =
    hhs_packed_n64({contiguous_axis::free, contiguous_axis::free}, 2, 1);
inline constexpr auto row180_32x64_hhs_mk_packed =
    hhs_packed_n64({contiguous_axis::free, contiguous_axis::reduction}, 1, 2);

static_assert(row153_32x64_hhs_mn_packed.workspace.cell(256) == std::array{16u, 0u});
static_assert(row180_32x64_hhs_mk_packed.workspace.cell(256) == std::array{0u, 16u});

constexpr const catalog_profile* find_catalog_profile(std::string_view row)
{
    if (row == "153-32x64-hhs-mn-packed")
        return &row153_32x64_hhs_mn_packed;
    if (row == "180-32x64-hhs-mk-packed")
        return &row180_32x64_hhs_mk_packed;
    if (row == "31")
        return &row31;
    if (row == "111")
        return &row111;
    if (row == "158")
        return &row158;
    if (row == "161")
        return &row161;
    if (row == "162-bss")
        return &row162_bss;
    if (row == "165")
        return &row165;
    if (row == "166-bss")
        return &row166_bss;
    if (row == "166")
        return &row166;
    if (row == "169")
        return &row169;
    if (row == "170")
        return &row170;
    if (row == "174")
        return &row174;
    if (row == "175")
        return &row175;
    if (row == "180-32x64-hss-kn")
        return &row180_32x64_hss_kn;
    if (row == "181")
        return &row181;
    if (const auto* comparison = find_bbs_mixed_comparison(row))
        return &comparison->profile;
    return nullptr;
}

constexpr unsigned block_count(unsigned k, block_depth depth)
{
    const auto block = static_cast<unsigned>(depth);
    return k / block + (k % block != 0);
}

constexpr auto split_schedule(unsigned k, block_depth depth, unsigned tiles, unsigned parts, unsigned workgroups,
                              std::optional<unsigned> split_tail_tiles = std::nullopt)
{
    const auto iterations = block_count(k, depth);
    const auto split_tiles = split_tail_tiles.value_or(tiles);
    return tensilelite::stream_k::dynamic_words{
        iterations, (tiles - split_tiles) + split_tiles * parts, tensilelite::stream_k::hybrid_dynamic | split_tiles,
        parts, iterations / parts, workgroups,
    };
}
static_assert(split_schedule(513, block_depth::k128, 12, 4, 9, 5).total_items == 27);
static_assert(split_schedule(512, block_depth::k128, 14, 4, 11, 5).total_items == 29);

constexpr std::array<unsigned, 2> part_range(unsigned k, unsigned parts, unsigned part, block_depth depth)
{
    const auto iterations = block_count(k, depth);
    const auto block = static_cast<unsigned>(depth);
    const auto base = iterations / parts;
    const auto remainder = iterations % parts;
    const auto start = part * base + std::min(part, remainder);
    const auto end = start + base + (part < remainder);
    return {start * block, std::min(k, end * block)};
}

static_assert(part_range(65, 2, 1, block_depth::k32) == std::array{64u, 65u});
static_assert(part_range(257, 3, 1, block_depth::k64) == std::array{128u, 256u});
static_assert(part_range(257, 3, 2, block_depth::k64) == std::array{256u, 257u});
static_assert(part_range(513, 2, 1, block_depth::k128) == std::array{384u, 513u});
static_assert(part_range(513, 3, 1, block_depth::k128) == std::array{256u, 512u});
static_assert(part_range(513, 4, 3, block_depth::k128) == std::array{512u, 513u});

constexpr unsigned a_index(const launch_args& args, operand_layout operands,
                          unsigned batch, unsigned row, unsigned k)
{
    return batch * args.batch_a + (operands.a == contiguous_axis::free
        ? k * args.stride_a + row : row * args.stride_a + k);
}

constexpr unsigned b_index(const launch_args& args, operand_layout operands,
                          unsigned batch, unsigned col, unsigned k)
{
    return batch * args.batch_b + (operands.b == contiguous_axis::reduction
        ? col * args.stride_b + k : k * args.stride_b + col);
}

inline void align_b_batch_stride(problem& input)
{
    auto& args = input.args;
    const auto old_batch_b = args.batch_b;
    args.batch_b = (old_batch_b + aligned_operand_elements - 1) / aligned_operand_elements
        * aligned_operand_elements;
    input.b.resize(args.batch_b * args.batches, half_bits(-5));
    for (unsigned batch = args.batches - 1; batch > 0; --batch) {
        const auto old_begin = input.b.begin() + batch * old_batch_b;
        const auto new_end = input.b.begin() + batch * args.batch_b + old_batch_b;
        std::copy_backward(old_begin, old_begin + old_batch_b, new_end);
    }
}

inline problem make_operand_problem(workload sizes, operand_layout operands)
{
    if (operands == operand_layout{})
        return problem(sizes);
    const auto padding = [](unsigned extent) {
        const auto aligned = ((extent + aligned_operand_elements - 1) / aligned_operand_elements)
            * aligned_operand_elements;
        return aligned - ((extent + 3) / 4) * 4;
    };
    sizes.extra_stride_a = padding(operands.a == contiguous_axis::free ? sizes.m : sizes.k);
    sizes.extra_stride_b = padding(operands.b == contiguous_axis::reduction ? sizes.k : sizes.n);
    problem input(sizes);
    pack_operands(input, sizes, operands);
    if (operands.b == contiguous_axis::free)
        align_b_batch_stride(input);
    const auto& args = input.args;
    if ((args.stride_a | args.stride_b | args.batch_a | args.batch_b) % aligned_operand_elements != 0)
        throw std::runtime_error("Stream-K alternate operands require eight-element pitches");
    return input;
}

// The same input distinguishes split association for all three part counts.
inline void set_depth128_order_witness(problem& input, operand_layout operands)
{
    const auto& args = input.args;
    constexpr auto high = std::bit_cast<std::uint16_t>(_Float16{16384});
    constexpr auto low = std::bit_cast<std::uint16_t>(_Float16{-16384});
    constexpr auto unit = std::bit_cast<std::uint16_t>(static_cast<_Float16>(1.0 / 16384));
    constexpr auto triple = std::bit_cast<std::uint16_t>(static_cast<_Float16>(3.0 / 16384));
    constexpr unsigned second = 2 * row162_depth;
    constexpr unsigned third = 3 * row162_depth;
    constexpr unsigned tail = 4 * row162_depth;
    std::ranges::fill(input.a, 0);
    std::ranges::fill(input.b, 0);
    for (unsigned batch = 0; batch < args.batches; ++batch) {
        for (unsigned row = 0; row < args.m; ++row) {
            input.a[a_index(args, operands, batch, row, 0)] = high;
            input.a[a_index(args, operands, batch, row, second)] = row % 2 ? unit : low;
            input.a[a_index(args, operands, batch, row, third)] = row % 2 ? low : unit;
            input.a[a_index(args, operands, batch, row, tail)] = triple;
        }
        for (unsigned k : {0u, second, third, tail})
            for (unsigned col = 0; col < args.n; ++col)
                input.b[b_index(args, operands, batch, col, k)] = high;
    }
}

inline void set_workspace_markers(problem& input, block_depth depth, float scale, operand_layout operands)
{
    const auto& args = input.args;
    constexpr unsigned parts = 4;
    constexpr unsigned row_limit = 512;
    constexpr unsigned column_limit = 64;
    if (args.m > row_limit || args.n > column_limit || args.batches > 4)
        throw std::invalid_argument("workspace marker coordinates exceed their exact FP16 encoding");
    const auto fp16 = [](float value) {
        return std::bit_cast<std::uint16_t>(static_cast<_Float16>(value));
    };

    // Two nonzero products give each row, column, batch and part a distinct FP32 sum.
    std::ranges::fill(input.a, 0);
    std::ranges::fill(input.b, 0);
    for (unsigned part = 0; part < parts; ++part) {
        const auto [begin, end] = part_range(args.k, parts, part, depth);
        if (end < begin + 2)
            throw std::invalid_argument("workspace markers require two K elements per part");
        for (unsigned batch = 0; batch < args.batches; ++batch) {
            for (unsigned row = 0; row < args.m; ++row) {
                input.a[a_index(args, operands, batch, row, begin)] = fp16(row + 1);
                input.a[a_index(args, operands, batch, row, begin + 1)] = fp16(row_limit);
            }
            for (unsigned col = 0; col < args.n; ++col) {
                const auto marker = 1 + col + column_limit * (batch + args.batches * part);
                input.b[b_index(args, operands, batch, col, begin)] = fp16(scale);
                input.b[b_index(args, operands, batch, col, begin + 1)] = fp16(scale * marker);
            }
        }
    }
}

inline problem make_problem(const verification_case& test, matrix_formats formats = {}, operand_layout operands = {})
{
    using tensilelite::codegen::k0_output_format;
    using tensilelite::kernel::cd_format;
    auto input = make_operand_problem(test.dimensions, operands);
    auto& args = input.args;

    // Use the stricter eight-element alignment for both original vector widths.
    // The base fixture may add batch padding to B that needs rounding.
    if (operands == operand_layout{})
        align_b_batch_stride(input);
    if (test.inputs == fixture_data::cancellation)
        set_depth128_order_witness(input, operands);
    if (test.inputs == fixture_data::workspace_markers)
        set_workspace_markers(input, test.depth, formats.output == cd_format::f16 ? 0x1p-4f : 1.0f, operands);
    if (formats.inputs == k0_output_format::bf16)
        encode_bf16_inputs(input);
    if (formats.output != cd_format::f32) {
        args.beta = 0.5f;
        const auto unit = formats.output == cd_format::bf16 ? 0x1.02p0f : 0x1.004p0f;
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned col = 0; col < args.n; ++col)
                for (unsigned row = 0; row < args.m; ++row)
                    input.c[batch * args.batch_c + col * args.stride_c + row] =
                        row % 2 == 0 ? unit : -unit;
    }
    return input;
}

// Periodic fixtures reuse dot products. Layout markers have distinct values for every cell.
class split_reference {
public:
    split_reference(const problem& input, unsigned parts, const verification_case& test,
                    tensilelite::codegen::k0_output_format format = tensilelite::codegen::k0_output_format::f16,
                    operand_layout operands = {})
        : parts_(parts), ranges_(parts + test.split_tail_tiles.has_value()),
          rows_(test.inputs == fixture_data::workspace_markers ? input.args.m
                : test.inputs == fixture_data::cancellation ? 2 : 9),
          cols_(test.inputs == fixture_data::workspace_markers ? input.args.n
                : test.inputs == fixture_data::cancellation ? 1 : 11),
          partials_(input.args.batches * ranges_ * rows_ * cols_) {
        const auto& args = input.args;
        for (unsigned batch = 0; batch < args.batches; ++batch)
            for (unsigned part = 0; part < ranges_; ++part) {
                const auto [begin, end] = part == parts_ ? std::array{0u, args.k}
                                                         : part_range(args.k, parts_, part, test.depth);
                for (unsigned row = 0; row < rows_; ++row)
                    for (unsigned col = 0; col < cols_; ++col) {
                        float sum = 0;
                        for (unsigned k = begin; k < end; ++k) {
                            const auto a = input.a[a_index(args, operands, batch, row, k)];
                            const auto b = input.b[b_index(args, operands, batch, col, k)];
                            sum = std::fma(decode_narrow(a, format), decode_narrow(b, format), sum);
                        }
                        partials_[index(batch, part, row, col)] = sum;
                    }
            }
    }

    float partial(unsigned batch, unsigned part, unsigned row, unsigned col) const {
        return partials_[index(batch, part, row, col)];
    }

    float output(const problem& input, unsigned batch, unsigned row, unsigned col, bool whole = false) const {
        float sum = partial(batch, whole ? parts_ : 0, row, col);
        if (!whole)
            for (unsigned part = 1; part < parts_; ++part)
                sum += partial(batch, part, row, col);
        const auto& args = input.args;
        const auto c = input.c[batch * args.batch_c + col * args.stride_c + row];
        return args.alpha * sum + args.beta * c;
    }

private:
    unsigned index(unsigned batch, unsigned part, unsigned row, unsigned col) const {
        return ((batch * ranges_ + part) * rows_ + row % rows_) * cols_ + col % cols_;
    }

    unsigned parts_, ranges_, rows_, cols_;
    std::vector<float> partials_;
};

inline epilogue_fixture make_epilogue(problem& input, const split_reference& split,
                                     const verification_case& test, std::uint64_t scale, std::uint64_t bias)
{
    const auto& args = input.args;
    for (unsigned batch = 0; batch < args.batches; ++batch)
        for (unsigned col = 0; col < args.n; ++col)
            for (unsigned row = 0; row < args.m; ++row)
                input.expected[batch * args.batch_d + col * args.stride_d + row] =
                    split.output(input, batch, row, col);
    return epilogue_fixture(input, Activation::Relu, test.epilogue == fixture_epilogue::relu_fp16_bias,
                            scale, bias);
}

inline float expected_output(const problem& input, const split_reference& split,
                             const epilogue_fixture* epilogue, std::size_t slot,
                             launch_geometry tile = geometry, unsigned whole_tiles = 0)
{
    const auto& args = input.args;
    const auto batch = static_cast<unsigned>(slot / args.batch_d);
    const auto in_batch = slot % args.batch_d;
    const auto col = static_cast<unsigned>(in_batch / args.stride_d);
    const auto row = static_cast<unsigned>(in_batch % args.stride_d);
    if (row >= args.m || col >= args.n)
        return unwritten;
    const auto tiles_m = (args.m + tile.rows - 1) / tile.rows;
    const auto tiles_n = (args.n + tile.columns - 1) / tile.columns;
    const auto tile_id = (batch * tiles_n + col / tile.columns) * tiles_m + row / tile.rows;
    return epilogue ? epilogue->expected[slot] : split.output(input, batch, row, col, tile_id < whole_tiles);
}

inline auto pack_case(const launch_args& args, const verification_case& test, unsigned parts,
                      unsigned tile_count, std::uint64_t flags, std::uint64_t workspace)
{
    const auto schedule = split_schedule(args.k, test.depth, tile_count, parts, test.grid, test.split_tail_tiles);
    return pack_launch(args, std::as_bytes(std::span(&schedule, 1)), test.grid,
                       tensilelite::stream_k::gfx950_xcc_mapping, flags, workspace);
}

}
