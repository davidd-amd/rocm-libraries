// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "launch-arguments.hpp"
#include "resource-usage.hpp"

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace tensilelite::kernel {

enum class target { gfx950, gfx90a, gfx942, gfx1100, gfx1250, gfx1200, gfx1201 };
enum class configuration_id { k0, k1, k0_16x16 };
enum class tile_schedule {
    ordinary, stream_k_static, stream_k_persistent, stream_k_tree_pair, stream_k_static_partials,
    stream_k_dynamic, stream_k_dynamic_pair, stream_k_dynamic_split, stream_k_dynamic_mixed,
    stream_k_static_parallel
};
enum class split_workspace_planes : unsigned { two = 2, four = 4 };
enum class split_workgroup_order { interleaved, round_robin };

struct split_workspace_layout {
    split_workspace_planes planes;
    split_workgroup_order order;
};
enum class stream_k_part_count : unsigned { two = 2, three = 3, four = 4 };
enum class stream_k_workspace_packing : unsigned { scalar = 1, vector2 = 2, vector4 = 4 };
enum class stream_k_workspace_memory { scalar, packed_vector, packed_quad };
enum class global_read_prefetch : unsigned { none = 0, next_block = 1, two_blocks_ahead = 2 };
enum class llvm_scheduler { default_strategy, max_ilp, iterative_minreg };
enum class lds_tail_staging { scalar, guarded, separate };
enum class lds_operand_copy {
    ordinary, register_32, direct_32, register_128, direct_128, interleaved_128, register_128_b, register_128_ab,
    register_128_a, scalar_store_64, wide_a_store_64, wide_ab_k_major_b, wide_ab_paired_lds
};

constexpr bool lds_store_64(lds_operand_copy copy) {
    return copy == lds_operand_copy::scalar_store_64 || copy == lds_operand_copy::wide_a_store_64
        || copy == lds_operand_copy::wide_ab_k_major_b || copy == lds_operand_copy::wide_ab_paired_lds;
}

constexpr bool explicit_register_128_b_copy(lds_operand_copy copy) {
    return copy == lds_operand_copy::register_128_b || copy == lds_operand_copy::register_128_ab;
}

constexpr bool register_128_copy(lds_operand_copy copy) {
    return copy == lds_operand_copy::register_128 || copy == lds_operand_copy::register_128_a
        || explicit_register_128_b_copy(copy);
}

constexpr bool direct_lds_copy(lds_operand_copy copy) {
    return copy == lds_operand_copy::direct_32 || copy == lds_operand_copy::direct_128
        || copy == lds_operand_copy::interleaved_128;
}

constexpr unsigned lds_copy_bytes(lds_operand_copy copy) {
    switch (copy) {
    case lds_operand_copy::register_32:
    case lds_operand_copy::direct_32:
        return 4;
    case lds_operand_copy::register_128:
    case lds_operand_copy::register_128_a:
    case lds_operand_copy::register_128_b:
    case lds_operand_copy::register_128_ab:
    case lds_operand_copy::direct_128:
    case lds_operand_copy::interleaved_128:
        return 16;
    default:
        return 0;
    }
}

struct fragment_grid {
    static constexpr unsigned mfma32_axis_limit = 8;
    static constexpr unsigned wave_limit = 16;

    unsigned rows = 1;
    unsigned columns = 1;

    constexpr unsigned size() const { return rows * columns; }
    constexpr bool fits(unsigned axis_limit) const {
        return rows > 0 && columns > 0 && rows <= axis_limit && columns <= axis_limit && size() <= wave_limit;
    }
    constexpr bool operator==(const fragment_grid&) const = default;
};

enum class contiguous_axis { free, reduction };
enum class storage_order { strided, col16_4r8 };
enum class operand_encoding { mfma_operand, fp8_fnuz };
enum class epilogue_fields { scale_bias_activation, alpha_beta, scalar_ab, device_alpha };
enum class ab_format { f16, bf16 };
enum class cd_format { f32, f16, bf16 };

struct operand_layout {
    contiguous_axis a = contiguous_axis::reduction;
    contiguous_axis b = contiguous_axis::free;
    storage_order a_order = storage_order::strided;
    storage_order b_order = storage_order::strided;
    std::array<operand_encoding, 2> encodings{};
    constexpr bool mixed_fp8() const {
        return encodings[0] == operand_encoding::fp8_fnuz || encodings[1] == operand_encoding::fp8_fnuz;
    }

    constexpr bool preshuffled() const {
        return a_order != storage_order::strided || b_order != storage_order::strided;
    }
    constexpr bool operator==(const operand_layout&) const = default;
};

struct lds_staging_geometry {
    unsigned block_depth;
    unsigned banks;

    constexpr bool operator==(const lds_staging_geometry&) const = default;
};

enum class wmma_workspace_layout { row_vectors, component_planes };

struct static_stream_k_divider {
    unsigned multiplier;
    unsigned shift;

    constexpr bool operator==(const static_stream_k_divider&) const = default;
};

struct static_stream_k_extent {
    unsigned tiles = 1;
    std::optional<unsigned> edge_rows{};
    std::optional<unsigned> tail_columns{};
    std::optional<unsigned> tail_k{};
    wmma_workspace_layout workspace = wmma_workspace_layout::row_vectors;
    unsigned strided_batches = 1;
    unsigned blocks_per_tile = 4;
    unsigned workgroups = 2;
    std::optional<static_stream_k_divider> packet_divider{};
    unsigned tile_columns = 1;
    bool compact_batch_strides = false;
    unsigned tile_rows_per_batch = 1;

    constexpr unsigned tile_rows() const { return tiles / tile_columns; }
    constexpr unsigned splits_per_tile() const { return workgroups / tiles; }
    constexpr std::array<unsigned, 2> parallel_matrix(std::array<unsigned, 2> macro_tile) const {
        return {edge_rows.value_or(tile_rows() * macro_tile[0]),
                tail_columns.value_or(tile_columns * macro_tile[1])};
    }
    constexpr bool operator==(const static_stream_k_extent&) const = default;
};

enum class launch_restriction : unsigned char { unrestricted, grouped_single_split };
enum class output_element_loop : unsigned char { counted, full_unroll };

struct configuration {
    std::array<unsigned,2> macro_tile;
    unsigned depth_u;
    std::array<unsigned,3> workgroup,mfma;
    unsigned max_workgroup_size;
    codegen::layout_view launch_layout;
    std::optional<global_read_prefetch> prefetch_global_read = std::nullopt;
    std::optional<unsigned> lds_b_padding_bytes = std::nullopt;
    lds_tail_staging tail_staging = lds_tail_staging::scalar;
    bool transpose_lds_b = false;
    fragment_grid wave_fragments{};
    std::optional<unsigned> lds_b_xor_shift = std::nullopt;
    lds_operand_copy operand_copy = lds_operand_copy::ordinary;
    operand_layout operands{};
    bool enable_bf16_bias = false;
    cd_format cd = cd_format::f32;
    ab_format ab = ab_format::f16;
    std::optional<split_workspace_layout> narrow_split_workspace{};
    epilogue_fields epilogue = epilogue_fields::scale_bias_activation;
    tile_schedule schedule = tile_schedule::ordinary;
    std::optional<lds_staging_geometry> lds_staging = std::nullopt;
    bool fragment_accumulator_phis = false;
    bool bounded_global_b = false;
    bool bounded_global_a = false;
    bool tile_local_lds_a_offsets = false;
    std::optional<unsigned> lds_a_padding_bytes = std::nullopt;
    std::optional<stream_k_part_count> stream_k_parts = std::nullopt;
    stream_k_workspace_packing workspace_packing = stream_k_workspace_packing::scalar;
    static_stream_k_extent static_stream_k{};
    stream_k_workspace_memory workspace_memory = stream_k_workspace_memory::scalar;
    bool alternate_operand_registers = false;
    launch_restriction launch = launch_restriction::unrestricted;
    output_element_loop output_loop = output_element_loop::counted;
};

struct request {
    target processor;
    unsigned solution_index;
    std::optional<configuration> options = std::nullopt;
    configuration_id id = configuration_id::k0;
    llvm_scheduler scheduler = llvm_scheduler::default_strategy;
};

inline constexpr request k0_request{target::gfx950,0};
inline constexpr request k1_request{target::gfx950,0,std::nullopt,configuration_id::k1};
inline constexpr request k0_16x16_request{target::gfx950,0,std::nullopt,configuration_id::k0_16x16};

constexpr std::string_view invalid_configuration_field(const configuration& actual,
                                                        const configuration& expected) {
    if(actual.macro_tile!=expected.macro_tile) return "macro_tile";
    if(actual.depth_u!=expected.depth_u) return "depth_u";
    if(actual.workgroup!=expected.workgroup) return "workgroup";
    if(actual.mfma!=expected.mfma) return "mfma";
    if(actual.max_workgroup_size!=expected.max_workgroup_size) return "max_workgroup_size";
    if(actual.wave_fragments!=expected.wave_fragments) return "wave_fragments";
    if(actual.schedule!=expected.schedule) return "tile_schedule";
    if(actual.stream_k_parts!=expected.stream_k_parts) return "stream_k_parts";
    if(actual.workspace_packing!=expected.workspace_packing) return "workspace_packing";
    if(actual.workspace_memory!=expected.workspace_memory) return "workspace_memory";
    if(actual.lds_staging!=expected.lds_staging) return "lds_staging";
    if(actual.fragment_accumulator_phis!=expected.fragment_accumulator_phis) return "fragment_accumulator_phis";
    if(actual.bounded_global_b!=expected.bounded_global_b) return "bounded_global_b";
    if(actual.bounded_global_a!=expected.bounded_global_a) return "bounded_global_a";
    if(actual.tile_local_lds_a_offsets!=expected.tile_local_lds_a_offsets) return "tile_local_lds_a_offsets";
    if(actual.lds_a_padding_bytes!=expected.lds_a_padding_bytes) return "lds_a_padding_bytes";
    if(actual.alternate_operand_registers!=expected.alternate_operand_registers) return "alternate_operand_registers";
    if(actual.static_stream_k!=expected.static_stream_k) return "static_stream_k";
    if(actual.launch!=expected.launch) return "launch_restriction";
    if(actual.output_loop!=expected.output_loop) return "output_element_loop";
    const auto layout=actual.launch_layout, expected_layout=expected.launch_layout;
    const auto same_slot=[](const codegen::Slot& left,const codegen::Slot& right) {
        return left.offset==right.offset && left.argument.name==right.argument.name
            && left.argument.type==right.argument.type;
    };
    if(layout.payload_bytes!=expected_layout.payload_bytes || layout.segment_bytes!=expected_layout.segment_bytes
       || layout.segment_alignment!=expected_layout.segment_alignment
       || !std::ranges::equal(layout.slots,expected_layout.slots,same_slot))
        return "launch_layout";
    return {};
}

struct argument_layout {
    std::vector<codegen::Slot> slots;
    unsigned payload_bytes,segment_bytes,segment_alignment;
};

struct info {
    std::string symbol;
    argument_layout arguments;
    codegen::ResourceUsage registers;
    unsigned group_segment_bytes,private_segment_bytes,max_workgroup_size;
};

struct source_unit { std::string name,text; };
struct generated { kernel::info info; source_unit source; };

enum class error_code { unsupported_target, unsupported_solution, invalid_configuration, generation_failed };
struct diagnostic { error_code code; std::string message; };
template<class T> using result=std::variant<T,diagnostic>;

std::optional<diagnostic> validate_request(const request& selection);
result<generated> generate(const request& selection);

}
