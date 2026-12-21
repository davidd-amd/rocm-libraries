// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-yaml.hpp"
#include "k0-configuration.hpp"
#include "k1-configuration.hpp"

#include <llvm/ADT/StringExtras.h>
#include <llvm/Support/JSON.h>
#include <llvm/Support/SHA256.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/YAMLTraits.h>
#include <llvm/Support/raw_ostream.h>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tensilelite::app {

constexpr unsigned yaml_fp8_fnuz = 11;

struct k0_yaml_problem {
    std::string operation, scale_ab, activation_type, bias_source;
    unsigned data_type{}, compute_type{}, destination_type{}, sparse{};
    std::optional<unsigned> data_type_a, data_type_b, data_type_c;
    std::vector<unsigned> indices_a, indices_b, mirror_a, mirror_b;
    bool batched{}, strided{}, grouped{}, user_args{}, gradient{}, aux_output{}, amax_output{}, scale_cd{};
    bool initial_strides_ab{}, initial_strides_cd{}, swizzle_a{}, swizzle_b{};
    std::optional<bool> transpose_a, transpose_b, universal_args;
    std::vector<unsigned> bias_types;
    unsigned bias_mode{}, scale_alpha_vector{}, activation_compute_type{};
    bool use_beta{}, activation{}, activation_no_guard{}, high_precision_accumulation{}, stochastic_rounding{};
    bool beta_only_bias{}, activation_func_call{};

    bool has_fp8() const {
        return data_type_a.value_or(data_type) == yaml_fp8_fnuz ||
               data_type_b.value_or(data_type) == yaml_fp8_fnuz;
    }
};

struct k0_yaml_internal_support {
    std::optional<unsigned> version;
    std::optional<bool> custom_stagger, universal;
    bool custom_mapping{}, user_gsu{}, use_sfc{};
};

struct k0_yaml_geometry {
    std::optional<int> tile_m, tile_n, depth_u, wavefront, prefetch, threads, local_split, global_split, stream_k;
    std::optional<std::vector<int>> workgroup, matrix_instruction, wave_tile, wave_group, isa;
    std::optional<int> mapping, mapping_xcc, mapping_group;
    std::optional<int> m_multiple, n_multiple, k_multiple;
    std::optional<std::vector<int>> packed_c0, packed_c1;
    std::optional<std::string> split_algorithm, split_accumulation;
    std::optional<bool> split_coalesced, split_round_robin;
    std::optional<int> global_write_width, global_read_width_a, global_read_width_b;
    std::optional<int> stagger, stagger_stride, stagger_mapping, adaptive_gsu, adaptive_ntab;
    std::optional<bool> source_swap, mi_arch_vgpr;
    std::optional<std::string> custom_kernel;
    std::optional<bool> activation_fused, universal_args;
    std::optional<k0_yaml_problem> problem;
    std::optional<k0_yaml_internal_support> internal_support;
    std::optional<std::vector<int>> space_filling;
    std::optional<int> stagger_shift;
    std::optional<int> stream_k_atomic, stream_k_xcc_mapping, store_width, non_temporal_a, non_temporal_b;
    std::optional<int> vector_width_a, vector_width_b, single_lds_buffer, store_remap_width;
    std::optional<bool> activation_func_call;
    std::optional<std::string> stream_k_reduction, tile_processing, work_assignment;
};

struct k0_yaml_fields : k0_yaml_geometry {
    unsigned index{};
    std::string uid;
};

struct catalog_target {
    std::string_view name;
    kernel::target processor;
    std::array<int, 3> isa;
};

using equality_fields = std::vector<std::string>;
using equality_record = std::vector<equality_fields>;

struct k0_yaml_library {
    std::string architecture, library_type;
    unsigned cu_count{};
    std::vector<int> index_order;
    std::vector<equality_record> exact_logic;
    std::optional<k0_yaml_problem> problem;
    k0_yaml_geometry defaults;
    std::vector<k0_yaml_fields> solutions;
    const catalog_target* target{};
    std::optional<std::array<const named_k1_request*, 3>> pinned_gridbased_grouped;
};

enum class catalog_mode {
    ordinary, narrow_split_workspace, narrow_split_workspace_four, grouped, stream_k_two, stream_k_three, stream_k_four,
    gfx1250_static_grid85, gfx1250_static_grid128, gfx1250_static_grid256
};

struct gfx1250_equality_solution {
    unsigned index;
    std::string_view uid;
    std::array<unsigned, 4> exact_problem;
};

struct gfx1250_equality_route {
    catalog_mode mode;
    const gfx1250_equality_solution& solution;
    const named_static_grid_request& profile;
    unsigned workspace_bytes;
};

constexpr const named_static_grid_request& named_static_grid_profile(const kernel::request& request) {
    const auto profile = std::ranges::find_if(k0_gfx1250_static_requests,
        [&](const auto& entry) { return &entry.request == &request; });
    if (profile == k0_gfx1250_static_requests.end())
        throw std::invalid_argument("Pinned Equality routes require a named StaticGrid request");
    return *profile;
}

constexpr gfx1250_equality_solution gfx1250_equality_row30{30, "0uZr0wJElzbp", {128, 24, 128, 64}};
constexpr gfx1250_equality_solution gfx1250_equality_row39{39, "0uZr0wJGaNrA", {64, 24, 128, 192}};
constexpr std::array gfx1250_equality_routes{
    gfx1250_equality_route{catalog_mode::gfx1250_static_grid85, gfx1250_equality_row39,
        named_static_grid_profile(k0_64x32_wmma32_static_row39_grid85_compact_request), 696320},
    gfx1250_equality_route{catalog_mode::gfx1250_static_grid128, gfx1250_equality_row39,
        named_static_grid_profile(k0_64x32_wmma32_static_row39_grid128_compact_request), 0},
    gfx1250_equality_route{catalog_mode::gfx1250_static_grid256, gfx1250_equality_row30,
        named_static_grid_profile(k0_128x24_wmma32_static_row30_grid256_compact_request), 0},
};

constexpr const gfx1250_equality_route* gfx1250_equality_route_for(catalog_mode mode) {
    const auto route = std::ranges::find(gfx1250_equality_routes, mode, &gfx1250_equality_route::mode);
    return route == gfx1250_equality_routes.end() ? nullptr : &*route;
}

constexpr bool split_workspace_catalog(catalog_mode mode) {
    return mode == catalog_mode::narrow_split_workspace || mode == catalog_mode::narrow_split_workspace_four;
}

constexpr bool stream_k_catalog(catalog_mode mode) {
    return mode == catalog_mode::stream_k_two || mode == catalog_mode::stream_k_three ||
           mode == catalog_mode::stream_k_four;
}

struct catalog_read_context {
    catalog_mode mode;
    unsigned& warnings;
    bool read_preshuffled_geometry = false;
    bool read_fp8_geometry = false;
    bool read_gfx90a_grouped = false;
    bool read_gfx90a_geometry = false;
    bool read_gfx942_source = false;
};

}

LLVM_YAML_IS_SEQUENCE_VECTOR(tensilelite::app::k0_yaml_fields)
LLVM_YAML_IS_SEQUENCE_VECTOR(tensilelite::app::equality_fields)
LLVM_YAML_IS_SEQUENCE_VECTOR(tensilelite::app::equality_record)

namespace llvm::yaml {

template<> struct MappingTraits<tensilelite::app::k0_yaml_problem> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_problem& problem) {
        io.mapRequired("OperationType", problem.operation);
        io.mapRequired("DataType", problem.data_type);
        io.mapOptional("DataTypeA", problem.data_type_a);
        io.mapOptional("DataTypeB", problem.data_type_b);
        io.mapOptional("DataTypeC", problem.data_type_c);
        io.mapRequired("ComputeDataType", problem.compute_type);
        io.mapRequired("DestDataType", problem.destination_type);
        io.mapRequired("IndexAssignmentsA", problem.indices_a);
        io.mapRequired("IndexAssignmentsB", problem.indices_b);
        io.mapOptional("TransposeA", problem.transpose_a);
        io.mapOptional("TransposeB", problem.transpose_b);
        io.mapOptional("MirrorDimsA", problem.mirror_a);
        io.mapOptional("MirrorDimsB", problem.mirror_b);
        io.mapRequired("Batched", problem.batched);
        io.mapRequired("StridedBatched", problem.strided);
        io.mapOptional("GroupedGemm", problem.grouped, false);
        io.mapOptional("SwizzleTensorA", problem.swizzle_a, false);
        const auto* context = static_cast<const tensilelite::app::catalog_read_context*>(io.getContext());
        const bool gfx90a = context && context->read_gfx90a_geometry;
        const bool gfx942 = context && context->read_gfx942_source;
        const bool stream_k = context && tensilelite::app::stream_k_catalog(context->mode);
        if (context && (context->mode == tensilelite::app::catalog_mode::grouped ||
                        problem.swizzle_a || problem.has_fp8() || gfx90a || gfx942 || stream_k))
            io.mapOptional("SupportUserArgs", problem.user_args, false);
        io.mapOptional("Sparse", problem.sparse, 0u);
        io.mapOptional("Gradient", problem.gradient, false);
        io.mapOptional("UseE", problem.aux_output, false);
        io.mapOptional("OutputAmaxD", problem.amax_output, false);
        io.mapOptional("UseScaleAB", problem.scale_ab);
        io.mapOptional("UseScaleCD", problem.scale_cd, false);
        io.mapOptional("UseInitialStridesAB", problem.initial_strides_ab, false);
        io.mapOptional("UseInitialStridesCD", problem.initial_strides_cd, false);
        io.mapOptional("SwizzleTensorB", problem.swizzle_b, false);
        if (problem.has_fp8() || gfx90a || gfx942 || stream_k || (context && context->read_gfx90a_grouped)) {
            io.mapOptional("UseUniversalArgs", problem.universal_args);
            io.mapOptional("UseBeta", problem.use_beta, false);
            io.mapOptional("UseBias", problem.bias_mode, 0u);
            if (gfx942 || stream_k || (context && context->read_gfx90a_grouped))
                io.mapOptional("BetaOnlyUseBias", problem.beta_only_bias, false);
            io.mapOptional("UseScaleAlphaVec", problem.scale_alpha_vector, 0u);
            io.mapOptional("BiasDataTypeList", problem.bias_types);
            io.mapOptional("BiasSrc", problem.bias_source);
            io.mapOptional("Activation", problem.activation, false);
            io.mapOptional("ActivationType", problem.activation_type);
            io.mapOptional("ActivationComputeDataType", problem.activation_compute_type, 0u);
            io.mapOptional("ActivationNoGuard", problem.activation_no_guard, false);
            io.mapOptional("HighPrecisionAccumulate", problem.high_precision_accumulation, false);
            io.mapOptional("StochasticRounding", problem.stochastic_rounding, false);
        }
        if (stream_k)
            io.mapOptional("ActivationFuncCall", problem.activation_func_call, false);
    }
};

template<> struct MappingTraits<tensilelite::app::k0_yaml_internal_support> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_internal_support& support) {
        io.mapOptional("KernArgsVersion", support.version);
        io.mapOptional("SupportCustomStaggerU", support.custom_stagger);
        io.mapOptional("SupportCustomWGM", support.custom_mapping, false);
        io.mapOptional("SupportUserGSU", support.user_gsu, false);
        io.mapOptional("UseUniversalArgs", support.universal);
        io.mapOptional("UseSFC", support.use_sfc, false);
    }
};

template<> struct MappingTraits<tensilelite::app::k0_yaml_geometry> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_geometry& fields) {
        io.mapOptional("MacroTile0", fields.tile_m);
        io.mapOptional("MacroTile1", fields.tile_n);
        io.mapOptional("DepthU", fields.depth_u);
        io.mapOptional("WavefrontSize", fields.wavefront);
        io.mapOptional("PrefetchGlobalRead", fields.prefetch);
        io.mapOptional("WorkGroup", fields.workgroup);
        io.mapOptional("MatrixInstruction", fields.matrix_instruction);
        io.mapOptional("MIWaveTile", fields.wave_tile);
        io.mapOptional("MIWaveGroup", fields.wave_group);
        io.mapOptional("NumThreads", fields.threads);
        io.mapOptional("LocalSplitU", fields.local_split);
        io.mapOptional("GlobalSplitU", fields.global_split);
        const auto* context = static_cast<const tensilelite::app::catalog_read_context*>(io.getContext());
        const bool gfx942 = context && context->read_gfx942_source;
        const bool gfx90a_grouped = context && context->read_gfx90a_grouped;
        const bool stream_k = context && tensilelite::app::stream_k_catalog(context->mode);
        if (context && (tensilelite::app::split_workspace_catalog(context->mode) ||
                        context->read_fp8_geometry || context->read_gfx90a_geometry || gfx942 || gfx90a_grouped || stream_k)) {
            io.mapOptional("GlobalSplitUAlgorithm", fields.split_algorithm);
            io.mapOptional("_GlobalAccumulation", fields.split_accumulation);
            io.mapOptional("GlobalSplitUCoalesced", fields.split_coalesced);
            io.mapOptional("GlobalSplitUWorkGroupMappingRoundRobin", fields.split_round_robin);
            io.mapOptional("GlobalWriteVectorWidth", fields.global_write_width);
            if (gfx90a_grouped || (gfx942 && context->mode == tensilelite::app::catalog_mode::grouped)) {
                io.mapOptional("GlobalReadVectorWidthA", fields.global_read_width_a);
                io.mapOptional("GlobalReadVectorWidthB", fields.global_read_width_b);
                io.mapOptional("MIArchVgpr", fields.mi_arch_vgpr);
                io.mapOptional("NonTemporalA", fields.non_temporal_a);
                io.mapOptional("NonTemporalB", fields.non_temporal_b);
                io.mapOptional("ActivationFuncCall", fields.activation_func_call);
            }
        }
        io.mapOptional("StreamK", fields.stream_k);
        io.mapOptional("ISA", fields.isa);
        io.mapOptional("ProblemType", fields.problem);
        if (context && (context->read_fp8_geometry || context->read_gfx90a_grouped ||
                        context->read_gfx90a_geometry || gfx942 || stream_k)) {
            io.mapOptional("ActivationFused", fields.activation_fused);
            io.mapOptional("UseUniversalArgs", fields.universal_args);
            io.mapOptional("AssertFree0ElementMultiple", fields.m_multiple);
            io.mapOptional("AssertFree1ElementMultiple", fields.n_multiple);
            io.mapOptional("AssertSummationElementMultiple", fields.k_multiple);
        }
        if (context && (context->read_preshuffled_geometry || context->read_fp8_geometry ||
                        context->read_gfx90a_grouped || context->read_gfx90a_geometry || gfx942 || stream_k)) {
            io.mapOptional("WorkGroupMapping", fields.mapping);
            io.mapOptional("WorkGroupMappingXCC", fields.mapping_xcc);
            io.mapOptional("WorkGroupMappingXCCGroup", fields.mapping_group);
            io.mapOptional("PackedC0IndicesX", fields.packed_c0);
            io.mapOptional("PackedC1IndicesX", fields.packed_c1);
        }
        if (gfx942 || gfx90a_grouped || stream_k || (context && context->read_gfx90a_geometry)) {
            io.mapOptional("SourceSwap", fields.source_swap);
            io.mapOptional("StaggerU", fields.stagger);
            io.mapOptional("StaggerUStride", fields.stagger_stride);
            io.mapOptional("StaggerUMapping", fields.stagger_mapping);
            io.mapOptional("AdaptiveGemmGSUA", fields.adaptive_gsu);
            io.mapOptional("AdaptiveGemmNTAB", fields.adaptive_ntab);
            io.mapOptional("CustomKernelName", fields.custom_kernel);
        }
        if (gfx942 || gfx90a_grouped || stream_k) {
            io.mapOptional("InternalSupportParams", fields.internal_support);
            io.mapOptional("SpaceFillingAlgo", fields.space_filling);
            io.mapOptional("_staggerStrideShift", fields.stagger_shift);
        }
        if (stream_k) {
            io.mapOptional("StreamKAtomic", fields.stream_k_atomic);
            io.mapOptional("StreamKXCCMapping", fields.stream_k_xcc_mapping);
            io.mapOptional("StreamKReduction", fields.stream_k_reduction);
            io.mapOptional("TileProcessingStrategy", fields.tile_processing);
            io.mapOptional("WorkAssignment", fields.work_assignment);
            io.mapOptional("ActivationFuncCall", fields.activation_func_call);
        }
        const bool split_workspace_four = context && context->mode == tensilelite::app::catalog_mode::narrow_split_workspace_four;
        const bool gfx942_grouped = gfx942 && context->mode == tensilelite::app::catalog_mode::grouped;
        if (gfx90a_grouped || stream_k || split_workspace_four || gfx942_grouped)
            io.mapOptional("StoreVectorWidth", fields.store_width);
        if (gfx942_grouped) {
            io.mapOptional("1LDSBuffer", fields.single_lds_buffer);
            io.mapOptional("StoreRemapVectorWidth", fields.store_remap_width);
        }
        if (stream_k || split_workspace_four) {
            io.mapOptional("VectorWidthA", fields.vector_width_a);
            io.mapOptional("VectorWidthB", fields.vector_width_b);
            io.mapOptional("NonTemporalA", fields.non_temporal_a);
            io.mapOptional("NonTemporalB", fields.non_temporal_b);
        }
    }
};

template<> struct MappingTraits<tensilelite::app::k0_yaml_fields> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_fields& fields) {
        io.mapRequired("SolutionIndex", fields.index);
        const auto* context = static_cast<const tensilelite::app::catalog_read_context*>(io.getContext());
        if (context && (tensilelite::app::stream_k_catalog(context->mode) ||
                        tensilelite::app::gfx1250_equality_route_for(context->mode) ||
                        context->mode == tensilelite::app::catalog_mode::narrow_split_workspace_four ||
                        context->read_gfx90a_grouped ||
                        (context->read_gfx942_source && context->mode == tensilelite::app::catalog_mode::grouped)))
            io.mapOptional("SolutionUID", fields.uid);
        MappingTraits<tensilelite::app::k0_yaml_geometry>::mapping(io, fields);
    }
};

template<> struct MappingTraits<tensilelite::app::k0_yaml_library> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_library& library) {
        io.mapRequired("ArchitectureName", library.architecture);
        auto* context = static_cast<tensilelite::app::catalog_read_context*>(io.getContext());
        if (context && tensilelite::app::stream_k_catalog(context->mode))
            io.mapOptional("LibraryType", library.library_type);
        if (context && tensilelite::app::gfx1250_equality_route_for(context->mode)) {
            io.mapRequired("CUCount", library.cu_count);
            io.mapRequired("LibraryType", library.library_type);
            io.mapRequired("IndexOrder", library.index_order);
            io.mapRequired("ExactLogic", library.exact_logic);
        }
        if (context && context->mode == tensilelite::app::catalog_mode::grouped &&
            library.architecture == "gfx90a") {
            context->read_gfx90a_grouped = true;
            io.mapOptional("LibraryType", library.library_type);
        }
        if (context && context->mode == tensilelite::app::catalog_mode::ordinary && library.architecture == "gfx90a") {
            context->read_gfx90a_geometry = true;
            io.mapOptional("LibraryType", library.library_type);
        }
        if (context && library.architecture == "gfx942") {
            io.mapOptional("LibraryType", library.library_type);
            const bool grouped = context->mode == tensilelite::app::catalog_mode::grouped;
            context->read_gfx942_source = grouped
                ? library.library_type == "FreeSize" || library.library_type == "GridBased"
                : library.library_type == "Equality";
        }
        io.mapOptional("ProblemType", library.problem);
        if (context && context->mode == tensilelite::app::catalog_mode::ordinary && library.problem) {
            context->read_preshuffled_geometry = library.problem->swizzle_a;
            context->read_fp8_geometry = library.problem->has_fp8();
        }
        io.mapOptional("DefaultSolution", library.defaults);
        io.mapRequired("Solutions", library.solutions);
    }
};

}

namespace tensilelite::app {
namespace {

struct problem_contract {
    kernel::operand_layout operands;
    kernel::ab_format ab;
    kernel::cd_format cd;
    kernel::epilogue_fields epilogue;
    bool fp8_user_args;

    bool operator==(const problem_contract&) const = default;
};

kernel::epilogue_fields fp8_epilogue(const k0_yaml_problem& problem) {
    using kernel::epilogue_fields;
    if (problem.universal_args)
        throw std::runtime_error("Mixed FP8 requires the standalone v3 launch packet");
    if (!problem.use_beta || !problem.high_precision_accumulation || problem.stochastic_rounding ||
        problem.activation_compute_type != 0 || problem.activation_no_guard)
        throw std::runtime_error("Mixed FP8 requires beta and FP32 accumulation with the standard rounding and activation guards");
    if (problem.scale_ab.empty() && problem.scale_alpha_vector == 0 && problem.bias_mode == 0 &&
        problem.bias_types.empty() && !problem.activation && problem.activation_type == "none")
        return epilogue_fields::alpha_beta;
    if (problem.scale_ab == "Scalar" && problem.scale_alpha_vector == 1 && problem.bias_mode == 1 &&
        std::ranges::equal(problem.bias_types, std::array{0u, 4u}) &&
        (problem.bias_source.empty() || problem.bias_source == "D") &&
        problem.activation && problem.activation_type == "hipblaslt_all")
        return epilogue_fields::scalar_ab;
    throw std::runtime_error("Mixed FP8 requires an alpha/beta packet or Scalar A/B scales with scale vector, bias and activation");
}

enum class grouped_catalog_variant { existing, gfx90a_fixed, gfx942_bbs, gfx942_typed };

problem_contract verify_problem(const k0_yaml_problem& problem, bool grouped, kernel::target target,
                                grouped_catalog_variant variant = grouped_catalog_variant::existing,
                                kernel::operand_layout expected_axes = {}) {
    const bool gfx942_grouped_bbs = variant == grouped_catalog_variant::gfx942_bbs;
    const bool gfx942_grouped_typed = variant == grouped_catalog_variant::gfx942_typed;
    const bool gfx90a_grouped = grouped && target == kernel::target::gfx90a;
    const std::string name = grouped ? "K1" : "K0";
    if (problem.operation != "GEMM")
        throw std::runtime_error("Unsupported " + name + " ProblemType.OperationType");
    constexpr unsigned fp32 = 0, fp16 = 4, bf16 = 7;
    const auto input_type = problem.data_type;
    const auto input_a = problem.data_type_a.value_or(input_type);
    const auto input_b = problem.data_type_b.value_or(input_type);
    const bool mixed_fp8 = !grouped && input_type == fp16 &&
        ((input_a == yaml_fp8_fnuz && input_b == fp16) || (input_a == fp16 && input_b == yaml_fp8_fnuz));
    const bool allow_bf16 = !grouped || gfx942_grouped_bbs;
    if ((!mixed_fp8 && ((input_type != fp16 && (!allow_bf16 || input_type != bf16)) ||
                       input_a != input_type || input_b != input_type)) || problem.compute_type != fp32)
        throw std::runtime_error(grouped ? "K1 ProblemType requires FP16 A/B and FP32 accumulation"
            : "K0 ProblemType requires matching FP16 or BF16 A/B and FP32 accumulation");
    const auto destination_type = problem.destination_type;
    if ((destination_type != fp32 && destination_type != fp16 && (!allow_bf16 || destination_type != bf16)) ||
        problem.data_type_c.value_or(destination_type) != destination_type)
        throw std::runtime_error(grouped ? "K1 ProblemType requires matching FP32 or FP16 C/D"
            : "K0 ProblemType requires matching FP32, FP16 or BF16 C/D");
    const bool a_free = std::ranges::equal(problem.indices_a, std::array{0u, 3u, 2u});
    const bool b_reduction = std::ranges::equal(problem.indices_b, std::array{3u, 1u, 2u});
    if ((!a_free && !std::ranges::equal(problem.indices_a, std::array{3u, 0u, 2u})) ||
        (!b_reduction && !std::ranges::equal(problem.indices_b, std::array{1u, 3u, 2u})))
        throw std::runtime_error("Unsupported " + name + " ProblemType.IndexAssignmentsA or IndexAssignmentsB");
    if (grouped && (!problem.batched || !problem.strided || !problem.grouped || !problem.user_args))
        throw std::runtime_error("K1 ProblemType requires strided batching, GroupedGemm and SupportUserArgs");
    const bool unused_catalog_bias_types = variant == grouped_catalog_variant::gfx90a_fixed &&
        expected_axes == kernel::operand_layout{} && std::ranges::equal(problem.bias_types, std::array{0u, 4u});
    const bool alpha_beta_only = problem.bias_mode == 0 && !problem.beta_only_bias &&
        (problem.bias_types.empty() || unused_catalog_bias_types) && problem.scale_alpha_vector == 0 &&
        !problem.activation && problem.activation_type == "none";
    const bool gfx942_compact = grouped && target == kernel::target::gfx942 && alpha_beta_only;
    if (gfx942_compact && (!a_free || !b_reduction))
        throw std::runtime_error("gfx942 compact K1 requires A contiguous along M and B contiguous along K");
    const bool compact_grouped = alpha_beta_only && (gfx90a_grouped || gfx942_compact);
    const bool expected_a_free = expected_axes.a == kernel::contiguous_axis::free;
    const bool expected_b_reduction = expected_axes.b == kernel::contiguous_axis::reduction;
    if (gfx942_grouped_bbs &&
        (input_type != bf16 || destination_type != bf16 || a_free || b_reduction != expected_b_reduction))
        throw std::runtime_error(expected_b_reduction ? "gfx942 BBS K1 requires BF16 A/B/C/D and K/K operands"
                                                      : "gfx942 BBS K1 requires BF16 A/B/C/D and K/N operands");
    if (gfx942_grouped_typed && (a_free != expected_a_free || b_reduction != expected_b_reduction))
        throw std::runtime_error(expected_a_free
            ? "gfx942 K1 requires A contiguous along M and the source row's B layout"
            : expected_b_reduction ? "gfx942 K1 requires A and B contiguous along K"
                                   : "gfx942 K1 requires A contiguous along K and B contiguous along N");
    if (grouped && !gfx90a_grouped && !gfx942_compact && variant == grouped_catalog_variant::existing &&
        (a_free || b_reduction))
        throw std::runtime_error("K1 catalog requires A contiguous along K and B contiguous along N");
    const bool gfx90a_fixed_layout = variant == grouped_catalog_variant::gfx90a_fixed &&
        (a_free == expected_a_free && b_reduction == expected_b_reduction);
    if (gfx90a_grouped && !a_free && !b_reduction && !gfx90a_fixed_layout)
        throw std::runtime_error("gfx90a K1 requires K-contiguous A and B, or A contiguous along M");
    const bool full_grouped_epilogue = problem.bias_mode == 1 && !problem.beta_only_bias &&
        problem.scale_alpha_vector == 1 && std::ranges::equal(problem.bias_types, std::array{0u, 4u}) &&
        (problem.bias_source.empty() || problem.bias_source == "D") &&
        problem.activation && problem.activation_type == "hipblaslt_all";
    if ((gfx90a_grouped || gfx942_compact) &&
        (!problem.universal_args.value_or(true) || !problem.use_beta ||
         !problem.high_precision_accumulation || problem.stochastic_rounding ||
         (!full_grouped_epilogue && !compact_grouped) ||
         problem.activation_compute_type != fp32 || problem.activation_no_guard))
        throw std::runtime_error("K1 requires the standalone v3 beta, D bias, scale vector and activation packet or alpha/beta-only packet");
    if (!grouped && (!problem.batched || !problem.strided || problem.grouped))
        throw std::runtime_error("K0 ProblemType requires strided batching with GroupedGemm disabled");
    const std::pair<bool, const char*> unsupported[] = {
        {problem.transpose_a && *problem.transpose_a == a_free, "TransposeA"},
        {problem.transpose_b && *problem.transpose_b == b_reduction, "TransposeB"},
        {!problem.mirror_a.empty(), "MirrorDimsA"}, {!problem.mirror_b.empty(), "MirrorDimsB"},
        {problem.sparse != 0, "Sparse"}, {problem.gradient, "Gradient"},
        {problem.aux_output, "UseE"}, {problem.amax_output, "OutputAmaxD"},
        {!problem.scale_ab.empty() && !mixed_fp8, "UseScaleAB"}, {problem.scale_cd, "UseScaleCD"},
        {problem.initial_strides_ab, "UseInitialStridesAB"}, {problem.initial_strides_cd, "UseInitialStridesCD"},
        {problem.swizzle_b, "SwizzleTensorB"},
    };
    for (const auto& [requested, field] : unsupported) {
        if (requested)
            throw std::runtime_error("Unsupported " + name + " ProblemType." + field);
    }
    if (problem.swizzle_a && (grouped || a_free || !b_reduction || !problem.user_args ||
                              input_type != fp16 || destination_type != fp32))
        throw std::runtime_error("SwizzleTensorA requires ordinary FP16 A/B, FP32 C/D, K-contiguous operands and SupportUserArgs");
    if (mixed_fp8 && (!a_free || !b_reduction || destination_type != fp16 || problem.swizzle_a))
        throw std::runtime_error("Mixed FP8 requires strided A-free/B-K operands and FP16 C/D");
    kernel::operand_layout layout;
    if (mixed_fp8) layout.encodings[input_a == yaml_fp8_fnuz ? 0 : 1] = kernel::operand_encoding::fp8_fnuz;
    if (problem.swizzle_a) layout.a_order = kernel::storage_order::col16_4r8;
    if (a_free) layout.a = kernel::contiguous_axis::free;
    if (b_reduction) layout.b = kernel::contiguous_axis::reduction;
    const auto ab = input_type == bf16 ? kernel::ab_format::bf16 : kernel::ab_format::f16;
    auto cd = kernel::cd_format::f32;
    if (destination_type == fp16) cd = kernel::cd_format::f16;
    if (destination_type == bf16) cd = kernel::cd_format::bf16;
    auto epilogue = kernel::epilogue_fields::scale_bias_activation;
    if (mixed_fp8) epilogue = fp8_epilogue(problem);
    if (compact_grouped) epilogue = kernel::epilogue_fields::alpha_beta;
    return {layout, ab, cd, epilogue, mixed_fp8 && problem.user_args};
}

template<class Value>
const Value& required_geometry(const std::optional<Value>& selected,
                               const std::optional<Value>& defaults, const char* field,
                               const std::string& name) {
    if (selected) return *selected;
    if (defaults) return *defaults;
    throw std::runtime_error("Missing " + name + " YAML field " + field);
}

struct catalog_request {
    std::string configuration;
    kernel::request request;
};

using named_request = std::pair<const char*, const kernel::request*>;

named_request select_fp8_request(const problem_contract& problem, int tile_rows) {
    const bool fp8_a = problem.operands.encodings[0] == kernel::operand_encoding::fp8_fnuz;
    const bool scaled = problem.epilogue == kernel::epilogue_fields::scalar_ab;
    if (tile_rows == 64) {
        if (fp8_a)
            throw std::runtime_error("64x16 mixed FP8 requires FNUZ on B");
        return scaled ? named_request{"k0-64x16-mfma16-fp8-b-scaled", &k0_scaled_fp8_64x16_b_request}
                      : named_request{"k0-64x16-mfma16-fp8-b", &k0_fp8_64x16_b_request};
    }
    if (scaled)
        return fp8_a ? named_request{"k0-32x16-mfma16-fp8-a-scaled", &k0_scaled_fp8_a_request}
                     : named_request{"k0-32x16-mfma16-fp8-b-scaled", &k0_scaled_fp8_b_request};
    return fp8_a ? named_request{"k0-32x16-mfma16-fp8-a", &k0_fp8_a_request}
                 : named_request{"k0-32x16-mfma16-fp8-b", &k0_fp8_b_request};
}

catalog_request select_geometry(const k0_yaml_geometry& selected, const k0_yaml_geometry& defaults,
                                bool grouped, bool preshuffled_a, const std::optional<named_request>& fp8,
                                kernel::target target,
                                const std::optional<kernel::request>& gfx90a_mfma32, bool gfx942_grouped_deep,
                                const named_k1_request* fixed_grouped) {
    const std::string name = grouped ? "K1" : "K0";
    const auto tile_m = required_geometry(selected.tile_m, defaults.tile_m, "MacroTile0", name);
    const auto tile_n = required_geometry(selected.tile_n, defaults.tile_n, "MacroTile1", name);
    const auto depth = required_geometry(selected.depth_u, defaults.depth_u, "DepthU", name);
    const auto wavefront = required_geometry(selected.wavefront, defaults.wavefront, "WavefrontSize", name);
    const auto prefetch = required_geometry(selected.prefetch, defaults.prefetch, "PrefetchGlobalRead", name);
    const auto& workgroup = required_geometry(selected.workgroup, defaults.workgroup, "WorkGroup", name);
    const auto& instruction = required_geometry(selected.matrix_instruction, defaults.matrix_instruction,
                                                 "MatrixInstruction", name);
    if (workgroup.size() != 3 || instruction.size() != 4 || instruction[3] != 1 || wavefront != 64)
        throw std::runtime_error("Unsupported " + name + " workgroup, matrix instruction, or wavefront");
    if (grouped && prefetch != static_cast<int>(k1_prefetch))
        throw std::runtime_error("K1 catalog requires PrefetchGlobalRead: 2");
    if (preshuffled_a && prefetch != static_cast<int>(*k0_preshuffled_configuration.prefetch_global_read))
        throw std::runtime_error("SwizzleTensorA requires PrefetchGlobalRead: 2");
    if (fp8 && prefetch != static_cast<int>(*fp8->second->options->prefetch_global_read))
        throw std::runtime_error("Mixed FP8 requires PrefetchGlobalRead: 2");
    if (prefetch < 0 || prefetch > static_cast<int>(kernel::global_read_prefetch::two_blocks_ahead))
        throw std::runtime_error("Unsupported " + name + " PrefetchGlobalRead");
    if (selected.local_split.value_or(defaults.local_split.value_or(1)) != 1)
        throw std::runtime_error("Unsupported " + name + " LocalSplitU");

    // A catalog index only identifies its record. Geometry selects an application configuration.
    constexpr std::array k0_candidates{
        std::pair{"k0", &k0_request},
        std::pair{"k0-32x64", &k0_32x64_request},
        std::pair{"k0-32x64-256", &k0_32x64_256_request},
        std::pair{"k0-32x64-256-mfma32", &k0_32x64_256_mfma32_request},
        std::pair{"k0-64x32-256-mfma32", &k0_64x32_256_mfma32_request},
        std::pair{"k0-64x64-256-mfma32", &k0_64x64_256_mfma32_request},
        std::pair{"k0-128x64-512-mfma32", &k0_128x64_512_mfma32_request},
        std::pair{"k0-64x128-512-mfma32", &k0_64x128_512_mfma32_request},
        std::pair{"k0-128x128-512-mfma32", &k0_128x128_512_mfma32_request},
        std::pair{"k0-256x128-512-mfma32", &k0_256x128_512_mfma32_request},
        std::pair{"k0-256x256-1024-mfma32", &k0_256x256_1024_mfma32_request}
    };
    constexpr std::array k1_candidates{
        std::pair{"k1", &k1_request},
        std::pair{"k1-32x16-mfma16", &k1_32x16_mfma16_request},
        std::pair{"k1-32x32-mfma16", &k1_32x32_mfma16_request}
    };
    constexpr std::array preshuffled_candidates{
        std::pair{"k0-32x16-mfma16-preshuffled-a", &k0_preshuffled_request}
    };
    auto candidates = std::span<const named_request>(k0_candidates);
    if (grouped) candidates = std::span<const named_request>(k1_candidates);
    if (preshuffled_a) candidates = std::span<const named_request>(preshuffled_candidates);
    if (fp8) candidates = std::span<const named_request>(&*fp8, 1);
    const auto matches = [&](const kernel::configuration& config) {
        return std::cmp_equal(tile_m, config.macro_tile[0]) && std::cmp_equal(tile_n, config.macro_tile[1]) &&
            std::ranges::equal(workgroup, config.workgroup, std::cmp_equal<int, unsigned>) &&
            std::ranges::equal(instruction | std::views::take(3), config.mfma, std::cmp_equal<int, unsigned>);
    };
    const auto geometry = std::ranges::find_if(candidates, [&](const auto& candidate) {
        return matches(*candidate.second->options);
    });
    if (fixed_grouped && !matches(*fixed_grouped->request.options))
        throw std::runtime_error(target == kernel::target::gfx90a
            ? "Unsupported gfx90a K1 workgroup or matrix instruction"
            : "Unsupported gfx942 K1 workgroup or matrix instruction");
    const named_k1_request* typed_grouped = fixed_grouped;
    if (!typed_grouped && grouped && target == kernel::target::gfx942)
        for (const auto& entry : k1_gfx942_full_rectangular_requests)
            if (matches(*entry.request.options))
                typed_grouped = &entry;
    const auto gfx942_mfma16 = !grouped && !preshuffled_a && !fp8 && target == kernel::target::gfx942 && depth > 32
        ? k0_gfx942_mfma16_request(static_cast<unsigned>(tile_m), static_cast<unsigned>(tile_n),
                                  static_cast<unsigned>(depth))
        : std::nullopt;
    const bool use_gfx942_geometry = gfx942_mfma16 && matches(*gfx942_mfma16->options);
    if (use_gfx942_geometry && prefetch != 2)
        throw std::runtime_error("gfx942 MFMA16 DepthU 64 and 128 require PrefetchGlobalRead: 2");
    const auto origami = !grouped && !preshuffled_a && !fp8 && geometry == candidates.end()
        ? k0_origami_request(static_cast<unsigned>(tile_m), static_cast<unsigned>(tile_n))
        : std::nullopt;
    if (gfx90a_mfma32 && !matches(*gfx90a_mfma32->options))
        throw std::runtime_error("Unsupported gfx90a MFMA 32x32x8 workgroup");
    if (!gfx90a_mfma32 && !use_gfx942_geometry && !typed_grouped && geometry == candidates.end() &&
        (!origami || !matches(*origami->options)))
        throw std::runtime_error("Unsupported " + name + " YAML macro tile, workgroup, or matrix instruction");
    auto request = gfx90a_mfma32 ? *gfx90a_mfma32 : use_gfx942_geometry ? *gfx942_mfma16 :
        typed_grouped ? typed_grouped->request : geometry == candidates.end() ? *origami : *geometry->second;
    auto& config = *request.options;
    const bool extended_gfx942_depth = grouped && gfx942_grouped_deep && (depth == 64 || depth == 128);
    const bool extended_depth64 = depth == 64 && (grouped
        ? target == kernel::target::gfx90a && supports_k1_gfx90a_depth64(request.solution_index)
        : supports_k0_depth64(request.solution_index));
    const bool extended_depth = extended_gfx942_depth || extended_depth64;
    if (!std::cmp_equal(depth, config.depth_u) && !extended_depth)
        throw std::runtime_error("Unsupported " + name + " depth_u");
    config.depth_u = static_cast<unsigned>(depth);
    if (!grouped)
        config.prefetch_global_read = static_cast<kernel::global_read_prefetch>(prefetch);
    const auto& wave_tile = selected.wave_tile ? selected.wave_tile : defaults.wave_tile;
    const auto& wave_group = selected.wave_group ? selected.wave_group : defaults.wave_group;
    const std::array fragments{config.wave_fragments.rows, config.wave_fragments.columns};
    const std::array waves{config.macro_tile[0] / (config.mfma[0] * fragments[0]),
                           config.macro_tile[1] / (config.mfma[1] * fragments[1])};
    if (wave_tile && !std::ranges::equal(*wave_tile, fragments, std::cmp_equal<int, unsigned>))
        throw std::runtime_error("Unsupported " + name + " MIWaveTile");
    if (wave_group && !std::ranges::equal(*wave_group, waves, std::cmp_equal<int, unsigned>))
        throw std::runtime_error("Unsupported " + name + " MIWaveGroup");
    if (const auto threads = selected.threads ? selected.threads : defaults.threads;
        threads && !std::cmp_equal(*threads, config.max_workgroup_size))
        throw std::runtime_error("Unsupported " + name + " NumThreads");
    if (gfx90a_mfma32)
        return {"k0-" + std::to_string(tile_m) + "x" + std::to_string(tile_n) + "-mfma-32x32x8" +
                    (config.macro_tile[0] == 256 ? "-scratch" : "") +
                    (config.cd == kernel::cd_format::f16 ? "-hhs" : ""), request};
    if (use_gfx942_geometry)
        return {"k0-" + std::to_string(tile_m) + "x" + std::to_string(tile_n) +
                    "-256-mfma16-depth" + std::to_string(depth), request};
    if (typed_grouped)
        return {std::string(typed_grouped->name), request};
    if (geometry != candidates.end())
        return {geometry->first, request};
    return {"k0-" + std::to_string(tile_m) + "x" + std::to_string(tile_n) + "-256-mfma32", request};
}

k0_yaml_library pinned_gridbased_grouped_catalog(llvm::StringRef bytes) {
    struct pin { std::string_view digest, uid; unsigned request_index, source_index = 1; };
    static constexpr std::array verified{
        pin{"1c6b5e0a7870ba990052aad6b049beb3907083f1047c4a615ef7052ad3b02df6", "0uU7R8r7V1mE", 65},
        pin{"f611f8e04c9b688afecdd6bb8334b65ad660cebfc1e8674338f417a199bbba29", "0uU7R8qEiOva", 66},
        pin{"b3f5b97c254791545178540b5870465a592f7fbdd5541fb1dc84b1209853c24a", "0uU7R9DgDFAo", 67},
        pin{"f6835e36cede82bd1fea58215455d2854c340716dd82837e09d15df625c5a5d3", "0uU7R9Ct4IdU", 68},
        pin{"2a03785edf090dc8abe85e36f9f64095700d019ed274c9293b71b694a938d17e", "0uU7R8YxvjlF", 69},
        pin{"8fba42b755e6ca3fc2c26fe23cbf85b6b911ac6af19656c9583ee1267415a00c", "0uU7R8YCvQG3", 70},
        pin{"1b25165b26479a376cd2414f6d0b7b6c5b79211d7253e7d0cb2fd5b5bdeaad0e", "0uU7R8HRxB9P", 71},
        pin{"0b724eb30774d6eb14f629bff1f30e9aee17c5ff84745e15c6fb786523955fe0", "0uU7R8GcewIA", 72},
        pin{"1c6b5e0a7870ba990052aad6b049beb3907083f1047c4a615ef7052ad3b02df6", "0uU7R8r7B0ii",
            k1_gfx1250_gridbased_kn_row0_hss.request.solution_index, 0},
    };
    llvm::SHA256 sha;
    sha.update(bytes);
    const auto digest = llvm::toHex(sha.final(), true);
    if (std::ranges::none_of(verified, [&](const auto& row) { return row.digest == digest; }))
        throw std::runtime_error("gfx1250 grouped GridBased requires an exact verified source catalog");
    static constexpr catalog_target target{"gfx1250", kernel::target::gfx1250, {12, 5, 0}};
    k0_yaml_library library;
    library.architecture = target.name;
    library.library_type = "GridBased";
    library.target = &target;
    auto& requests = library.pinned_gridbased_grouped.emplace();
    // Every verified positional catalog has exactly these three source indices.
    // Its digest binds the original option fields and ExactLogic to the receipt.
    library.solutions.resize(3);
    for (unsigned index = 0; index < library.solutions.size(); ++index)
        library.solutions[index].index = index;
    for (const auto& row : verified) {
        if (row.digest != digest)
            continue;
        const auto profile = std::ranges::find_if(k1_gfx1250_grid_requests, [&](const auto& candidate) {
            return candidate.request.solution_index == row.request_index;
        });
        if (profile == k1_gfx1250_grid_requests.end())
            throw std::logic_error("Verified grouped GridBased catalog has no named configuration");
        requests.at(row.source_index) = &*profile;
        library.solutions.at(row.source_index).uid = row.uid;
    }
    return library;
}

k0_yaml_library read_catalog(const char* path, unsigned& warnings, catalog_mode mode) {
    const bool grouped = mode == catalog_mode::grouped;
    auto file = llvm::MemoryBuffer::getFile(path);
    if (!file)
        throw std::runtime_error("Cannot read solution YAML");
    const auto bytes = (*file)->getBuffer();
    if (grouped && bytes.starts_with("- {MinimumRequiredVersion: 5.0.0}\n- gfx1250\n- gfx1250\n"))
        return pinned_gridbased_grouped_catalog(bytes);
    if (gfx1250_equality_route_for(mode)) {
        constexpr std::string_view pinned = "f89e07dd4778c2b8ae534165def6e39af8ff47ec0491ebe6859844b7a049b567";
        llvm::SHA256 sha;
        sha.update(bytes);
        if (llvm::toHex(sha.final(), true) != pinned)
            throw std::runtime_error("gfx1250 StaticGrid YAML requires the pinned 96-CU HHS Equality catalog");
    }
    catalog_read_context context{mode, warnings};
    llvm::yaml::Input input(bytes, &context,
        [](const llvm::SMDiagnostic& diagnostic, void* data) {
            auto& context = *static_cast<catalog_read_context*>(data);
            if (diagnostic.getKind() == llvm::SourceMgr::DK_Warning)
                ++context.warnings;
            else
                diagnostic.print(context.mode == catalog_mode::grouped ? "K1 solution" : "K0 solution", llvm::errs());
        }, &context);
    input.setAllowUnknownKeys(true);
    k0_yaml_library library;
    input >> library;
    if (input.error())
        throw std::runtime_error("Invalid solution YAML");
    if (gfx1250_equality_route_for(mode)) {
        static constexpr catalog_target target{"gfx1250", kernel::target::gfx1250, {12, 5, 0}};
        if (library.architecture != target.name || library.cu_count != 96 || library.library_type != "Equality")
            throw std::runtime_error("gfx1250 StaticGrid YAML requires the 96-CU Equality catalog");
        library.target = &target;
        return library;
    }
    static constexpr std::array targets{
        catalog_target{"gfx950", kernel::target::gfx950, {9, 5, 0}},
        catalog_target{"gfx90a", kernel::target::gfx90a, {9, 0, 10}},
        catalog_target{"gfx942", kernel::target::gfx942, {9, 4, 2}},
    };
    const auto target = std::ranges::find_if(targets, [&](const auto& candidate) {
        return candidate.name == library.architecture;
    });
    if (target == targets.end())
        throw std::runtime_error(grouped ? "K1 catalog ArchitectureName must be gfx90a or gfx942"
                                        : "K0 catalog ArchitectureName must be gfx950, gfx90a, or gfx942");
    library.target = &*target;
    return library;
}

void require_narrow_split_schedule(const k0_yaml_geometry& selected, const k0_yaml_geometry& defaults,
                                   bool four_planes, bool round_robin) {
    if (required_geometry(selected.stream_k, defaults.stream_k, "StreamK", "K0") != 0 ||
        required_geometry(selected.local_split, defaults.local_split, "LocalSplitU", "K0") != 1 ||
        !(selected.threads || defaults.threads) || !(selected.wave_tile || defaults.wave_tile) ||
        !(selected.wave_group || defaults.wave_group))
        throw std::runtime_error("K0 narrow split workspace requires explicit ordinary wave geometry");
    if (required_geometry(selected.split_algorithm, defaults.split_algorithm, "GlobalSplitUAlgorithm", "K0") !=
            "MultipleBuffer" ||
        required_geometry(selected.split_accumulation, defaults.split_accumulation, "_GlobalAccumulation", "K0") !=
            "MultipleBuffer")
        throw std::runtime_error("K0 narrow split workspace requires MultipleBuffer accumulation");
    if (required_geometry(selected.split_coalesced, defaults.split_coalesced, "GlobalSplitUCoalesced", "K0") ||
        required_geometry(selected.split_round_robin, defaults.split_round_robin,
                          "GlobalSplitUWorkGroupMappingRoundRobin", "K0") != round_robin ||
        required_geometry(selected.global_write_width, defaults.global_write_width, "GlobalWriteVectorWidth", "K0")
            != (four_planes ? 4 : 1))
        throw std::runtime_error("K0 narrow split workspace requires the verified non-coalesced MultipleBuffer schedule");
}

void require_fp8_source(const k0_yaml_library& library, const k0_yaml_fields& selected, int global_split,
                         const kernel::configuration& config, bool user_args) {
    const auto& defaults = library.defaults;
    constexpr const char* name = "K0 FP8";
    if (library.target->processor != kernel::target::gfx942 || !(selected.isa || defaults.isa) ||
        global_split != 1 || required_geometry(selected.stream_k, defaults.stream_k, "StreamK", name) != 0 ||
        required_geometry(selected.local_split, defaults.local_split, "LocalSplitU", name) != 1 ||
        !(selected.wave_tile || defaults.wave_tile) || !(selected.wave_group || defaults.wave_group) ||
        !(selected.threads || defaults.threads))
        throw std::runtime_error("Mixed FP8 requires a native gfx942 ISA, explicit wave geometry, GlobalSplitU: 1 and StreamK: 0");
    const auto mapping = required_geometry(selected.mapping, defaults.mapping, "WorkGroupMapping", name);
    if (required_geometry(selected.mapping_xcc, defaults.mapping_xcc, "WorkGroupMappingXCC", name) != 1 ||
        required_geometry(selected.mapping_group, defaults.mapping_group, "WorkGroupMappingXCCGroup", name) != -1 ||
        !std::ranges::equal(required_geometry(selected.packed_c0, defaults.packed_c0, "PackedC0IndicesX", name),
                            std::array{0}) ||
        !std::ranges::equal(required_geometry(selected.packed_c1, defaults.packed_c1, "PackedC1IndicesX", name),
                            std::array{1}))
        throw std::runtime_error("Mixed FP8 requires WorkGroupMappingXCC=1, "
                                 "WorkGroupMappingXCCGroup=-1 and C axes [0] and [1]");
    if (config.macro_tile[0] == 32 && mapping != 15)
        throw std::runtime_error("32x16 mixed FP8 requires WorkGroupMapping=15");
    if (config.macro_tile[0] == 64) {
        const std::array multiples{
            required_geometry(selected.m_multiple, defaults.m_multiple, "AssertFree0ElementMultiple", name),
            required_geometry(selected.n_multiple, defaults.n_multiple, "AssertFree1ElementMultiple", name),
            required_geometry(selected.k_multiple, defaults.k_multiple, "AssertSummationElementMultiple", name),
        };
        const bool scaled = config.epilogue == kernel::epilogue_fields::scalar_ab;
        const bool unscaled_equality = !scaled && !user_args && mapping == 1 && multiples == std::array{8, 8, 32};
        const bool scaled_equality = scaled && !user_args && mapping == 16 && multiples == std::array{8, 1, 1};
        const bool scaled_grid = scaled && user_args && (mapping == 1 || mapping == 20) &&
                                 multiples == std::array{1, 1, 1};
        if (!unscaled_equality && !scaled_equality && !scaled_grid)
            throw std::runtime_error("64x16 B-FNUZ requires a verified mapping and M/N/K element multiples");
    }
    const auto accumulation = selected.split_accumulation.value_or(defaults.split_accumulation.value_or(""));
    if (selected.universal_args || defaults.universal_args)
        throw std::runtime_error("Mixed FP8 requires the standalone v3 launch packet");
    if (required_geometry(selected.split_algorithm, defaults.split_algorithm, "GlobalSplitUAlgorithm", name) != "MultipleBuffer" ||
        (!accumulation.empty() && accumulation != "null") ||
        required_geometry(selected.split_coalesced, defaults.split_coalesced, "GlobalSplitUCoalesced", name) ||
        required_geometry(selected.split_round_robin, defaults.split_round_robin, "GlobalSplitUWorkGroupMappingRoundRobin", name) ||
        required_geometry(selected.global_write_width, defaults.global_write_width, "GlobalWriteVectorWidth", name) != 1 ||
        !required_geometry(selected.activation_fused, defaults.activation_fused, "ActivationFused", name))
        throw std::runtime_error("Mixed FP8 requires the scalar non-coalesced MultipleBuffer source schedule with ActivationFused");
}

enum class grouped_catalog_profile { gfx90a, gfx942_compact, gfx942_full_typed, gfx942_typed };
enum class grouped_catalog_schedule { ordinary, wgm8, wgm8_stagger8 };

void require_grouped_catalog_geometry(const k0_yaml_geometry& selected, const k0_yaml_geometry& defaults,
                                      grouped_catalog_profile profile, grouped_catalog_schedule schedule,
                                      const kernel::configuration* fixed_grouped, int m_multiple,
                                      bool grid_based) {
    const bool gfx942 = profile != grouped_catalog_profile::gfx90a;
    const bool gfx942_compact = profile == grouped_catalog_profile::gfx942_compact;
    const auto name = gfx942_compact ? "gfx942 compact K1" : gfx942 ? "gfx942 full K1" : "gfx90a K1";
    const auto mapping = gfx942 && schedule == grouped_catalog_schedule::ordinary ? 1 : 8;
    const auto mapping_xcc = profile == grouped_catalog_profile::gfx942_typed && grid_based ? 8 : 1;
    const auto m = required_geometry(selected.tile_m, defaults.tile_m, "MacroTile0", name);
    const auto n = required_geometry(selected.tile_n, defaults.tile_n, "MacroTile1", name);
    const bool small = gfx942 && n == 16 && (m == 16 || m == 32);
    const bool rectangular = gfx942 && is_k1_gfx942_rectangular_tile(
        {static_cast<unsigned>(m), static_cast<unsigned>(n)});
    if (!small && !rectangular && !fixed_grouped && (m != 32 || n != 32))
        throw std::runtime_error(std::string(name) + (gfx942 ? " catalog requires a verified MFMA16 macro tile"
                                                            : " catalog requires the 32x32 MFMA16 macro tile"));
    const auto depth = gfx942 ? required_geometry(selected.depth_u, defaults.depth_u, "DepthU", name) : 32;
    const auto matches_catalog_read_widths = [&](int read_a, int read_b) {
        return required_geometry(selected.global_read_width_a, defaults.global_read_width_a,
                                 "GlobalReadVectorWidthA", name) == read_a &&
            required_geometry(selected.global_read_width_b, defaults.global_read_width_b,
                              "GlobalReadVectorWidthB", name) == read_b &&
            required_geometry(selected.global_write_width, defaults.global_write_width,
                              "GlobalWriteVectorWidth", name) == 1;
    };
    const auto alternate_compact_width = [&](int wide_a) {
        return gfx942_compact && m == 16 && (n == 16 || n == 64) &&
            matches_catalog_read_widths(wide_a, depth == 32 ? 4 : 8);
    };
    const auto alternate_full_width = [&] {
        return profile == grouped_catalog_profile::gfx942_full_typed && n == 16 &&
            matches_catalog_read_widths(depth == 32 ? 4 : 8, 1);
    };
    if (rectangular && profile != grouped_catalog_profile::gfx942_typed) {
        if (depth != 32 && depth != 64 && depth != 128)
            throw std::runtime_error("gfx942 K1 64x16 and 16x64 source rows require DepthU 32, 64, or 128");
        const auto [width_a, width_b] = [&] {
            if (depth == 128)
                return std::array{gfx942_compact && m == 16 ? 1 : 8, 8};
            const auto a = gfx942_compact ? (m == 64 ? 8 : 1)
                : m == 64 ? (depth == 32 ? 4 : 8) : (depth == 32 ? 2 : 4);
            const auto b = m == 64 ? (depth == 32 ? 2 : 4) : (gfx942_compact && depth == 32 ? 4 : 8);
            return std::array{a, b};
        }();
        if (!matches_catalog_read_widths(width_a, width_b) && !alternate_compact_width(depth / 16) &&
            !alternate_full_width())
            throw std::runtime_error("gfx942 K1 64x16 or 16x64 requires the catalog read widths and scalar output");
    }
    if (!rectangular && profile == grouped_catalog_profile::gfx942_full_typed &&
        !matches_catalog_read_widths(8, 8) && !alternate_full_width())
        throw std::runtime_error("gfx942 full K1 deep prefetch requires verified source A/B read widths and output width 1");
    const bool deep = gfx942_compact && !rectangular && (depth == 64 || depth == 128);
    if (gfx942_compact && (small || deep) &&
        required_geometry(selected.global_read_width_a, defaults.global_read_width_a,
                          "GlobalReadVectorWidthA", name) != (m == 16 ? 1 : 8) &&
        !alternate_compact_width(8))
        throw std::runtime_error("gfx942 compact K1 requires the verified A read width for this tile and depth");
    if (deep && required_geometry(selected.global_read_width_b, defaults.global_read_width_b,
                                  "GlobalReadVectorWidthB", name) != 8)
        throw std::runtime_error("gfx942 compact K1 depth " + std::to_string(depth) + " requires B read width 8");
    const int threads = fixed_grouped ? static_cast<int>(fixed_grouped->max_workgroup_size) : m * n / 4;
    if (required_geometry(selected.stream_k, defaults.stream_k, "StreamK", name) != 0 ||
        required_geometry(selected.local_split, defaults.local_split, "LocalSplitU", name) != 1 ||
        required_geometry(selected.threads, defaults.threads, "NumThreads", name) != threads ||
        !(selected.wave_tile || defaults.wave_tile) || !(selected.wave_group || defaults.wave_group))
        throw std::runtime_error(std::string(name) + " catalog requires explicit wave geometry, LocalSplitU 1 and StreamK 0");
    const auto universal = selected.universal_args ? selected.universal_args : defaults.universal_args;
    if (!universal.value_or(true) ||
        !required_geometry(selected.activation_fused, defaults.activation_fused, "ActivationFused", name) ||
        required_geometry(selected.mapping, defaults.mapping, "WorkGroupMapping", name) != mapping ||
        required_geometry(selected.mapping_xcc, defaults.mapping_xcc, "WorkGroupMappingXCC", name) != mapping_xcc ||
        required_geometry(selected.mapping_group, defaults.mapping_group, "WorkGroupMappingXCCGroup", name) != -1 ||
        required_geometry(selected.m_multiple, defaults.m_multiple, "AssertFree0ElementMultiple", name) != m_multiple ||
        required_geometry(selected.n_multiple, defaults.n_multiple, "AssertFree1ElementMultiple", name) != 1 ||
        required_geometry(selected.k_multiple, defaults.k_multiple, "AssertSummationElementMultiple", name) != 1 ||
        !std::ranges::equal(required_geometry(selected.packed_c0, defaults.packed_c0, "PackedC0IndicesX", name),
                            std::array{0}) ||
        !std::ranges::equal(required_geometry(selected.packed_c1, defaults.packed_c1, "PackedC1IndicesX", name),
                            std::array{1}))
        throw std::runtime_error(std::string(name) + " requires the verified standalone v3 " +
                                 (gfx942 ? "FreeSize" : "GridBased") + " schedule");
}

bool gfx942_compact_source_swap(const k0_yaml_library& library, const k0_yaml_fields& selected,
                               kernel::cd_format cd, std::array<int, 2> tile, int depth) {
    if (library.library_type != "FreeSize" || selected.uid.empty())
        return false;
    struct source_row {
        unsigned index;
        std::string_view hhs_uid, hss_uid;
        std::array<int, 2> tile;
        int depth, read_a, read_b;
    };
    static constexpr source_row verified[]{
        {87, "0uR2vqQgdik2", "0uR2vqSX61xq", {16, 16}, 32, 1, 4},
        {88, "0uR2vqQgfJh3", "0uR2vqSXMkUv", {16, 16}, 32, 8, 4},
        {89, "0uR2vqQgt2rE", "0uR2vqSWk3to", {32, 16}, 32, 8, 4},
        {90, "0uR2vqQgnOcj", "0uR2vqSWuaW6", {64, 16}, 32, 8, 2},
        {94, "0uR2vqQg38uu", "0uR2vqSXYHtr", {32, 32}, 32, 4, 4},
        {106, "0uR2vqQg9l0n", "0uR2vqSWDvtp", {16, 64}, 32, 1, 4},
        {107, "0uR2vqQgEALd", "0uR2vqSWGsRJ", {16, 64}, 32, 2, 4},
        {256, "0uR2vqQbIL0b", "0uR2vqSR6S3f", {16, 16}, 64, 1, 8},
        {257, "0uR2vqQbU2g4", "0uR2vqSRhoYf", {16, 16}, 64, 8, 8},
        {258, "0uR2vqQatc1F", "0uR2vqSS6Eyz", {32, 16}, 64, 8, 8},
        {259, "0uR2vqQaUmZW", "0uR2vqSRDDzn", {64, 16}, 64, 8, 4},
        {263, "0uR2vqQbHJ8g", "0uR2vqSR2Nrh", {32, 32}, 64, 8, 8},
        {275, "0uR2vqQawAM4", "0uR2vqSQ6eao", {16, 64}, 64, 1, 8},
        {276, "0uR2vqQbBU0H", "0uR2vqSQZZhV", {16, 64}, 64, 4, 8},
        {408, "0uR2vqQXNo0I", "0uR2vqSMpYJ8", {16, 16}, 128, 1, 8},
        {409, "0uR2vqQXWpkK", "0uR2vqSMWA04", {16, 16}, 128, 8, 8},
        {410, "0uR2vqQX4oCY", "0uR2vqSMVSqj", {32, 16}, 128, 8, 8},
        {411, "0uR2vqQWXunB", "0uR2vqSNZXKq", {64, 16}, 128, 8, 8},
        {414, "0uR2vqQWWU5M", "0uR2vqSMZDTJ", {32, 32}, 128, 8, 8},
        {422, "0uR2vqQWFMJb", "0uR2vqSLhqIS", {16, 64}, 128, 1, 8},
        {423, "0uR2vqQWfyAk", "0uR2vqSLUEdH", {16, 64}, 128, 8, 8},
    };
    const auto row = std::ranges::find_if(verified, [&](const auto& candidate) {
        return candidate.index == selected.index &&
            (candidate.hhs_uid == selected.uid || candidate.hss_uid == selected.uid);
    });
    if (row == std::end(verified))
        return false;
    const auto& defaults = library.defaults;
    constexpr auto name = "gfx942 compact K1 source alias";
    const auto expected_uid = cd == kernel::cd_format::f16 ? row->hhs_uid : row->hss_uid;
    if (expected_uid != selected.uid || row->tile != tile || row->depth != depth ||
        required_geometry(selected.global_read_width_a, defaults.global_read_width_a,
                          "GlobalReadVectorWidthA", name) != row->read_a ||
        required_geometry(selected.global_read_width_b, defaults.global_read_width_b,
                          "GlobalReadVectorWidthB", name) != row->read_b ||
        required_geometry(selected.store_width, defaults.store_width, "StoreVectorWidth", name) != 1 ||
        required_geometry(selected.store_remap_width, defaults.store_remap_width, "StoreRemapVectorWidth", name) != 0 ||
        required_geometry(selected.single_lds_buffer, defaults.single_lds_buffer, "1LDSBuffer", name) != 0 ||
        selected.activation_func_call.value_or(defaults.activation_func_call.value_or(false)) ||
        selected.mi_arch_vgpr.value_or(defaults.mi_arch_vgpr.value_or(false)) ||
        selected.non_temporal_a.value_or(defaults.non_temporal_a.value_or(0)) != 0 ||
        selected.non_temporal_b.value_or(defaults.non_temporal_b.value_or(0)) != 0)
        throw std::runtime_error("gfx942 compact K1 source alias requires its verified precision, geometry and tuning");
    return true;
}

void require_grouped_catalog_source(const k0_yaml_library& library, const k0_yaml_geometry& selected,
                                    grouped_catalog_profile profile, bool multiple_buffer_accumulation,
                                    bool source_swap, grouped_catalog_schedule schedule) {
    const auto& defaults = library.defaults;
    const bool gfx942 = profile != grouped_catalog_profile::gfx90a;
    const auto name = profile == grouped_catalog_profile::gfx942_compact ? "gfx942 compact K1" :
        gfx942 ? "gfx942 full K1" : "gfx90a K1";
    const bool grid_based = library.library_type == "GridBased" &&
        profile == grouped_catalog_profile::gfx942_typed;
    const auto type = gfx942 && !grid_based ? "FreeSize" : "GridBased";
    const auto& support = selected.internal_support ? selected.internal_support : defaults.internal_support;
    const auto& curve = selected.space_filling ? selected.space_filling : defaults.space_filling;
    const bool custom_schedule = schedule != grouped_catalog_schedule::ordinary;
    const bool staggered = schedule == grouped_catalog_schedule::wgm8_stagger8;
    if (library.library_type != type || (curve && !curve->empty()) ||
        (grid_based && support) || (custom_schedule && !support) ||
        (support && (support->version.value_or(3) != 3 || !support->universal.value_or(staggered) ||
                     !support->custom_mapping || !support->user_gsu || support->use_sfc ||
                     (custom_schedule && !support->custom_stagger.value_or(staggered)))))
        throw std::runtime_error(std::string(name) + " requires the " + type + " v3 launch packet");
    const auto accumulation = selected.split_accumulation.value_or(defaults.split_accumulation.value_or(""));
    const bool valid_accumulation = multiple_buffer_accumulation
        ? accumulation == "MultipleBuffer" : accumulation.empty() || accumulation == "null";
    if (required_geometry(selected.split_algorithm, defaults.split_algorithm, "GlobalSplitUAlgorithm", name) != "MultipleBuffer" ||
        !valid_accumulation ||
        required_geometry(selected.split_coalesced, defaults.split_coalesced, "GlobalSplitUCoalesced", name) ||
        required_geometry(selected.split_round_robin, defaults.split_round_robin,
                          "GlobalSplitUWorkGroupMappingRoundRobin", name) ||
        required_geometry(selected.stagger, defaults.stagger, "StaggerU", name) != (staggered ? 8 : 0) ||
        required_geometry(selected.stagger_stride, defaults.stagger_stride, "StaggerUStride", name) != (staggered ? 256 : 0) ||
        required_geometry(selected.stagger_mapping, defaults.stagger_mapping, "StaggerUMapping", name) != 1 ||
        selected.stagger_shift.value_or(defaults.stagger_shift.value_or(0)) != 0 ||
        required_geometry(selected.source_swap, defaults.source_swap, "SourceSwap", name) != source_swap ||
        !selected.custom_kernel.value_or(defaults.custom_kernel.value_or("")).empty() ||
        selected.adaptive_gsu.value_or(defaults.adaptive_gsu.value_or(0)) ||
        selected.adaptive_ntab.value_or(defaults.adaptive_ntab.value_or(0)))
        throw std::runtime_error(std::string(name) + " requires the verified non-coalesced single-split schedule and stagger settings");
}

void require_gfx90a_mfma32_problem(const k0_yaml_problem& problem, const problem_contract& contract) {
    constexpr kernel::operand_layout layout{kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
    if (contract.operands != layout || contract.ab != kernel::ab_format::f16 ||
        (contract.cd != kernel::cd_format::f32 && contract.cd != kernel::cd_format::f16))
        throw std::runtime_error("gfx90a MFMA 32x32x8 requires FP16 A-free/B-K operands and FP32 or FP16 C/D");
    if (problem.user_args || problem.universal_args || !problem.use_beta ||
        problem.bias_mode || !problem.bias_types.empty() || problem.scale_alpha_vector ||
        problem.activation || problem.activation_type != "none" ||
        !problem.high_precision_accumulation || problem.stochastic_rounding)
        throw std::runtime_error("gfx90a MFMA 32x32x8 requires the standalone v3 alpha/beta packet");
}

kernel::request gfx90a_mfma32_source(const k0_yaml_library& library, const k0_yaml_geometry& selected,
                                      kernel::cd_format cd) {
    const auto& defaults = library.defaults;
    constexpr auto name = "gfx90a MFMA 32x32x8";
    const auto m = required_geometry(selected.tile_m, defaults.tile_m, "MacroTile0", name);
    const auto n = required_geometry(selected.tile_n, defaults.tile_n, "MacroTile1", name);
    const auto request = gfx90a_mfma_32x32x8_request(static_cast<unsigned>(m), static_cast<unsigned>(n), cd,
                                                    m == 256 && n == 128);
    if (!request)
        throw std::runtime_error("gfx90a MFMA 32x32x8 requires a verified 64x128, 128x128 or 256x128 macro tile");
    if (library.library_type != "Equality" || !(selected.isa || defaults.isa) ||
        required_geometry(selected.global_split, defaults.global_split, "GlobalSplitU", name) != 1 ||
        required_geometry(selected.local_split, defaults.local_split, "LocalSplitU", name) != 1 ||
        required_geometry(selected.stream_k, defaults.stream_k, "StreamK", name) != 0 ||
        required_geometry(selected.prefetch, defaults.prefetch, "PrefetchGlobalRead", name) != 2 ||
        !(selected.threads || defaults.threads) || !(selected.wave_tile || defaults.wave_tile) ||
        !(selected.wave_group || defaults.wave_group))
        throw std::runtime_error("gfx90a MFMA 32x32x8 requires Equality, ISA, explicit waves, split 1, prefetch 2 and StreamK 0");

    const std::array multiples{
        required_geometry(selected.m_multiple, defaults.m_multiple, "AssertFree0ElementMultiple", name),
        required_geometry(selected.n_multiple, defaults.n_multiple, "AssertFree1ElementMultiple", name),
        required_geometry(selected.k_multiple, defaults.k_multiple, "AssertSummationElementMultiple", name),
    };
    const auto accumulation = selected.split_accumulation.value_or(defaults.split_accumulation.value_or(""));
    if (selected.universal_args || defaults.universal_args || multiples != std::array{8, 1, 1} ||
        !selected.custom_kernel.value_or(defaults.custom_kernel.value_or("")).empty() ||
        selected.adaptive_gsu.value_or(defaults.adaptive_gsu.value_or(0)) ||
        selected.adaptive_ntab.value_or(defaults.adaptive_ntab.value_or(0)) ||
        required_geometry(selected.split_algorithm, defaults.split_algorithm, "GlobalSplitUAlgorithm", name) != "MultipleBuffer" ||
        (!accumulation.empty() && accumulation != "null") ||
        required_geometry(selected.split_coalesced, defaults.split_coalesced, "GlobalSplitUCoalesced", name) ||
        required_geometry(selected.split_round_robin, defaults.split_round_robin, "GlobalSplitUWorkGroupMappingRoundRobin", name) ||
        required_geometry(selected.mapping_xcc, defaults.mapping_xcc, "WorkGroupMappingXCC", name) != 1 ||
        required_geometry(selected.mapping_group, defaults.mapping_group, "WorkGroupMappingXCCGroup", name) != -1 ||
        !std::ranges::equal(required_geometry(selected.packed_c0, defaults.packed_c0, "PackedC0IndicesX", name),
                            std::array{0}) ||
        !std::ranges::equal(required_geometry(selected.packed_c1, defaults.packed_c1, "PackedC1IndicesX", name),
                            std::array{1}))
        throw std::runtime_error("gfx90a MFMA 32x32x8 requires the verified strided alpha/beta launch schedule");

    const auto mapping = required_geometry(selected.mapping, defaults.mapping, "WorkGroupMapping", name);
    const auto source_swap = required_geometry(selected.source_swap, defaults.source_swap, "SourceSwap", name);
    const auto stagger = required_geometry(selected.stagger, defaults.stagger, "StaggerU", name);
    const auto stride = required_geometry(selected.stagger_stride, defaults.stagger_stride, "StaggerUStride", name);
    const auto write_width = required_geometry(selected.global_write_width, defaults.global_write_width, "GlobalWriteVectorWidth", name);
    const std::array source_profile{mapping, static_cast<int>(source_swap), stagger, stride, write_width};
    constexpr std::array profiles_64{std::array{1, 1, 0, 0, 1}, std::array{16, 0, 0, 0, 8}};
    constexpr std::array profiles_128{
        std::array{21, 0, 4, 128, 1}, std::array{15, 0, 4, 256, 2}, std::array{8, 1, 4, 128, 2}};
    constexpr std::array profiles_256{
        std::array{1, 1, 0, 0, 4}, std::array{1, 1, 0, 0, 2},
        std::array{15, 1, 0, 0, 2}, std::array{1, 1, 0, 0, 1}};
    std::span<const std::array<int, 5>> profiles = profiles_128;
    if (m == 64)
        profiles = profiles_64;
    else if (m == 256)
        profiles = profiles_256;
    if (required_geometry(selected.stagger_mapping, defaults.stagger_mapping, "StaggerUMapping", name) != 1 ||
        std::ranges::find(profiles, source_profile) == profiles.end())
        throw std::runtime_error("gfx90a MFMA 32x32x8 source mapping and stagger profile is unverified");
    return *request;
}

bool is_gfx942_hhs_depth128_shape(const k0_yaml_geometry& selected, const k0_yaml_geometry& defaults) {
    const auto& matrix = selected.matrix_instruction ? selected.matrix_instruction : defaults.matrix_instruction;
    const auto rows = selected.tile_m.value_or(defaults.tile_m.value_or(0));
    const auto columns = selected.tile_n.value_or(defaults.tile_n.value_or(0));
    return ((rows == 64 && columns == 32) || (rows == 32 && columns == 64)) &&
        selected.depth_u.value_or(defaults.depth_u.value_or(0)) == 128 &&
        matrix && std::ranges::equal(*matrix, std::array{16, 16, 16, 1});
}

kernel::epilogue_fields gfx942_hhs_epilogue(const k0_yaml_problem& problem, const problem_contract& contract,
                                          bool narrow_split) {
    constexpr kernel::operand_layout layout{kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction};
    if (contract.operands != layout || contract.ab != kernel::ab_format::f16 || contract.cd != kernel::cd_format::f16)
        throw std::runtime_error("gfx942 HHS requires FP16 A/B/C/D and A-K/B-K operands");
    const auto epilogue_error = narrow_split
        ? "gfx942 HHS requires the v3 alpha-scale, D bias and activation packet or the compact alpha/beta packet"
        : "gfx942 HHS requires the v3 alpha-scale, D bias and activation packet";
    if (!problem.user_args || !problem.use_beta || problem.beta_only_bias || problem.bias_source != "D" ||
        problem.activation_compute_type != 0 || problem.activation_no_guard ||
        !problem.high_precision_accumulation || problem.stochastic_rounding ||
        !problem.universal_args.value_or(true))
        throw std::runtime_error(epilogue_error);
    if (problem.bias_mode == 1 && std::ranges::equal(problem.bias_types, std::array{0u, 4u}) &&
        problem.scale_alpha_vector == 1 && problem.activation && problem.activation_type == "hipblaslt_all")
        return kernel::epilogue_fields::scale_bias_activation;
    if (narrow_split && problem.bias_mode == 0 && problem.bias_types.empty() &&
        problem.scale_alpha_vector == 0 && !problem.activation && problem.activation_type == "none")
        return kernel::epilogue_fields::alpha_beta;
    throw std::runtime_error(epilogue_error);
}

kernel::epilogue_fields gfx942_bbs_epilogue(const k0_yaml_problem& problem, const problem_contract& contract) {
    constexpr kernel::operand_layout layout{kernel::contiguous_axis::free, kernel::contiguous_axis::reduction};
    if (contract.operands != layout || contract.ab != kernel::ab_format::bf16 || contract.cd != kernel::cd_format::bf16 ||
        !problem.user_args || !problem.use_beta || problem.bias_mode || problem.beta_only_bias ||
        problem.bias_source != "D" || !problem.bias_types.empty() || problem.scale_alpha_vector ||
        problem.activation || problem.activation_type != "none" || problem.activation_compute_type ||
        problem.activation_no_guard || !problem.high_precision_accumulation || problem.stochastic_rounding ||
        !problem.universal_args.value_or(true))
        throw std::runtime_error("gfx942 BBS four-plane workspace requires the verified compact BF16 A-M/B-K packet");
    return kernel::epilogue_fields::alpha_beta;
}

void require_gfx942_narrow_source(const k0_yaml_library& library, const k0_yaml_geometry& selected,
                                  unsigned split_count, bool bbs) {
    const auto& defaults = library.defaults;
    const bool narrow_split = split_count > 1;
    const std::string name = bbs ? "gfx942 BBS split workspace"
        : narrow_split ? "gfx942 HHS split workspace" : "gfx942 HHS DepthU128";
    if (library.library_type != "Equality" || !(selected.isa || defaults.isa) ||
        required_geometry(selected.global_split, defaults.global_split, "GlobalSplitU", name) != static_cast<int>(split_count) ||
        required_geometry(selected.local_split, defaults.local_split, "LocalSplitU", name) != 1 ||
        required_geometry(selected.stream_k, defaults.stream_k, "StreamK", name) != 0 ||
        !(selected.threads || defaults.threads) || !(selected.wave_tile || defaults.wave_tile) ||
        !(selected.wave_group || defaults.wave_group))
        throw std::runtime_error(name + " requires Equality and explicit ordinary wave geometry");

    const auto& support = required_geometry(selected.internal_support, defaults.internal_support,
                                            "InternalSupportParams", name);
    const auto& curve = selected.space_filling ? selected.space_filling : defaults.space_filling;
    if (support.version.value_or(3) != 3 || !support.universal.value_or(false) ||
        !support.custom_stagger.value_or(false) || !support.custom_mapping || !support.user_gsu || support.use_sfc ||
        (curve && !curve->empty()) || !selected.universal_args.value_or(defaults.universal_args.value_or(true)))
        throw std::runtime_error(name + " requires the v3 mapping and stagger launch words");

    const std::array multiples{
        required_geometry(selected.m_multiple, defaults.m_multiple, "AssertFree0ElementMultiple", name),
        required_geometry(selected.n_multiple, defaults.n_multiple, "AssertFree1ElementMultiple", name),
        required_geometry(selected.k_multiple, defaults.k_multiple, "AssertSummationElementMultiple", name),
    };
    if (multiples != std::array{1, 1, 1} ||
        !std::ranges::equal(required_geometry(selected.packed_c0, defaults.packed_c0, "PackedC0IndicesX", name),
                            std::array{0}) ||
        !std::ranges::equal(required_geometry(selected.packed_c1, defaults.packed_c1, "PackedC1IndicesX", name),
                            std::array{1}) ||
        required_geometry(selected.split_algorithm, defaults.split_algorithm, "GlobalSplitUAlgorithm", name) != "MultipleBuffer" ||
        required_geometry(selected.split_accumulation, defaults.split_accumulation, "_GlobalAccumulation", name) != "MultipleBuffer" ||
        !required_geometry(selected.source_swap, defaults.source_swap, "SourceSwap", name) ||
        !required_geometry(selected.activation_fused, defaults.activation_fused, "ActivationFused", name) ||
        required_geometry(selected.global_write_width, defaults.global_write_width, "GlobalWriteVectorWidth", name)
            != (split_count == 4 ? 4 : narrow_split ? 1 : 2) ||
        !selected.custom_kernel.value_or(defaults.custom_kernel.value_or("")).empty() ||
        selected.adaptive_gsu.value_or(defaults.adaptive_gsu.value_or(0)) ||
        selected.adaptive_ntab.value_or(defaults.adaptive_ntab.value_or(0)))
        throw std::runtime_error(name + (bbs ? " requires the verified ordinary BBS source schedule"
                                             : " requires the verified ordinary HHS source schedule"));

    struct schedule {
        int mapping, stagger, stride, stagger_mapping;
        bool round_robin;
        int xcc = 1, xcc_group = -1;
        bool coalesced = false;
        bool operator==(const schedule&) const = default;
    };
    const schedule requested{
        required_geometry(selected.mapping, defaults.mapping, "WorkGroupMapping", name),
        required_geometry(selected.stagger, defaults.stagger, "StaggerU", name),
        required_geometry(selected.stagger_stride, defaults.stagger_stride, "StaggerUStride", name),
        required_geometry(selected.stagger_mapping, defaults.stagger_mapping, "StaggerUMapping", name),
        required_geometry(selected.split_round_robin, defaults.split_round_robin,
                          "GlobalSplitUWorkGroupMappingRoundRobin", name),
        required_geometry(selected.mapping_xcc, defaults.mapping_xcc, "WorkGroupMappingXCC", name),
        required_geometry(selected.mapping_group, defaults.mapping_group, "WorkGroupMappingXCCGroup", name),
        required_geometry(selected.split_coalesced, defaults.split_coalesced, "GlobalSplitUCoalesced", name)
    };
    if (narrow_split) {
        const auto expected = bbs ? schedule{6, 16, 128, 0, false, 8, 304}
            : split_count == 4 ? schedule{8, 64, 512, 1, true} : schedule{1, 4, 512, 1, false, 32, 0};
        if (requested != expected ||
            required_geometry(selected.stagger_shift, defaults.stagger_shift, "_staggerStrideShift", name) != (bbs ? 0 : 2))
            throw std::runtime_error(name + " mapping and stagger profile is unverified");
        return;
    }
    constexpr std::array profiles_64x32{
        schedule{8, 8, 256, 1, true}, schedule{8, 8, 512, 0, true}, schedule{8, 0, 0, 0, true},
        schedule{1, 8, 256, 0, false}, schedule{1, 0, 0, 0, false}, schedule{8, 8, 256, 1, false},
        schedule{1, 0, 0, 0, true}, schedule{1, 8, 256, 1, false}
    };
    constexpr std::array profiles_32x64{
        schedule{8, 0, 0, 0, false}, schedule{8, 8, 512, 0, true}, schedule{8, 8, 512, 0, true, 1, -1, true},
        schedule{8, 8, 512, 1, true}, schedule{8, 8, 256, 1, false}, schedule{1, 0, 0, 0, true, 8, 304}
    };
    const auto columns = required_geometry(selected.tile_n, defaults.tile_n, "MacroTile1", name);
    const auto profiles = columns == 64 ? std::span<const schedule>(profiles_32x64)
                                        : std::span<const schedule>(profiles_64x32);
    const auto expected_shift = requested.stride == 512 ? 1 : 0;
    if (std::ranges::find(profiles, requested) == profiles.end() ||
        selected.stagger_shift.value_or(defaults.stagger_shift.value_or(expected_shift)) != expected_shift)
        throw std::runtime_error("gfx942 HHS DepthU128 source mapping and stagger profile is unverified");
}

catalog_request map_stream_k_solution(const k0_yaml_library& library, const k0_yaml_fields& selected,
                                      catalog_mode mode) {
    if (library.target->processor != kernel::target::gfx950 || library.library_type != "Prediction")
        throw std::runtime_error("Stream-K catalog intake requires native gfx950 Origami Prediction YAML");

    struct profile {
        unsigned index;
        std::string_view uid;
        catalog_mode mode;
        std::string_view name;
        const kernel::request* request;
        int source_vector_width_b = 1;
    };
    constexpr auto scalar_n64_profile = [](unsigned index, std::string_view uid, std::string_view name) {
        const auto& entry = *std::ranges::find(k0_stream_k_n64_requests, name, &named_stream_k_request::name);
        return profile{index, uid, catalog_mode::stream_k_four, entry.name, &entry.request, 2};
    };
    static constexpr std::array profiles{
        profile{31, "0uR2gHqhhqja", catalog_mode::stream_k_two, "k0-160x32-sk5-split2",
                &k0_stream_k_dynamic_split2_request},
        profile{31, "0uR2gHqhhqja", catalog_mode::stream_k_three, "k0-160x32-sk5-split3",
                &k0_stream_k_dynamic_split3_request},
        profile{111, "0uR2gHqjq3kG", catalog_mode::stream_k_three, "k0-160x32-sk5-split3-depth64",
                &k0_stream_k_dynamic_split3_depth64_request},
        profile{170, "0uR2gHqlLmXT", catalog_mode::stream_k_four, "k0-96x32-sk5-split4-depth128",
                &k0_stream_k_split4_96x32_request},
        profile{181, "0uR2gHqlkEgj", catalog_mode::stream_k_four, "k0-32x32-sk5-split4-depth128",
                &k0_stream_k_split4_32x32_request},
        profile{166, "0uR2gHqlOZJ0", catalog_mode::stream_k_four, "k0-128x32-sk5-split4-depth128",
                &k0_stream_k_split4_128x32_request},
        profile{175, "0uR2gHqmFjLY", catalog_mode::stream_k_four, "k0-64x32-sk5-split4-depth128",
                &k0_stream_k_split4_64x32_request},
        profile{162, "0uR2gHotteih", catalog_mode::stream_k_four, "k0-160x32-sk5-split4-depth128-bf16",
                &k0_stream_k_split4_bf16_request},
        profile{175, "0uR2gHovgmg0", catalog_mode::stream_k_four, "k0-64x32-sk5-split4-depth128-bf16",
                &k0_stream_k_split4_64x32_bf16_request},
        profile{165, "0uR2gHqZunlH", catalog_mode::stream_k_four, "k0-128x32-sk5-split4-depth128-hhs",
                &k0_stream_k_split4_128x32_hhs_request},
        profile{161, "0uR2gHqZED0p", catalog_mode::stream_k_four, "k0-160x32-sk5-split4-depth128-hhs",
                &k0_stream_k_split4_hhs_request},
        profile{174, "0uR2gHqai5wH", catalog_mode::stream_k_four, "k0-64x32-sk5-split4-depth128-hhs",
                &k0_stream_k_split4_64x32_hhs_request},
        profile{180, "0uR2gHqaPdee", catalog_mode::stream_k_four, "k0-32x32-sk5-split4-depth128-hhs-kn",
                &k0_stream_k_split4_32x32_hhs_request},
        profile{180, "0uR2gHqlaUIP", catalog_mode::stream_k_four, "k0-32x64-sk5-split4-depth128-hss-kn",
                &k0_stream_k_split4_32x64_hss_request, 2},
        profile{179, "0uR2gHqaNaSz", catalog_mode::stream_k_four, "k0-32x64-sk5-split4-depth128-hhs-kn",
                &k0_stream_k_split4_32x64_hhs_request, 2},
        scalar_n64_profile(180, "0uR2gHoun4Z3", "k0-32x64-sk5-split4-depth128-bss-kn"),
        scalar_n64_profile(163, "0uR2gHkREFfz", "k0-32x64-sk5-split4-depth128-hss-mn"),
        scalar_n64_profile(180, "0uR2gHnfJ0GR", "k0-32x64-sk5-split4-depth128-hss-mk"),
        scalar_n64_profile(163, "0uR2gHivu6oZ", "k0-32x64-sk5-split4-depth128-bss-mn"),
        scalar_n64_profile(180, "0uR2gHlgsENA", "k0-32x64-sk5-split4-depth128-bss-mk"),
        scalar_n64_profile(194, "0uR2gHvBSk5S", "k0-32x64-sk5-split4-depth128-hss-kk"),
        scalar_n64_profile(194, "0uR2gHsI4Woz", "k0-32x64-sk5-split4-depth128-bss-kk"),
        profile{169, "0uR2gHv9yHsG", catalog_mode::stream_k_four, "k0-160x32-sk5-split4-depth128-b-k",
                &k0_stream_k_split4_b_k_request},
        profile{158, "0uR2gHnfFCIg", catalog_mode::stream_k_four, "k0-160x32-sk5-split4-depth128-a-free-b-k",
                &k0_stream_k_split4_a_free_b_k_request},
    };
    const auto match = std::ranges::find_if(profiles, [&](const auto& candidate) {
        return selected.index == candidate.index && selected.uid == candidate.uid &&
               mode == candidate.mode;
    });
    const kernel::request* request = match != profiles.end() ? match->request : nullptr;
    std::string_view profile_name = match != profiles.end() ? match->name : "";
    if (!request && mode == catalog_mode::stream_k_four) {
        const auto n32 = std::ranges::find_if(k0_stream_k_n32_requests, [&](const auto& profile) {
            return selected.index == profile.source_index && selected.uid == profile.source_uid;
        });
        if (n32 != k0_stream_k_n32_requests.end()) {
            request = &n32->request;
            profile_name = n32->name;
        }
    }
    if (!request)
        throw std::runtime_error("Stream-K catalog row, SolutionUID or requested part count is unverified");

    if (!library.problem)
        throw std::runtime_error("Stream-K catalog requires a top-level ProblemType");
    const auto& config = *request->options;
    for (const auto* declaration : {&library.problem, &library.defaults.problem, &selected.problem}) {
        if (!*declaration) continue;
        const auto& problem = **declaration;
        const auto contract = verify_problem(problem, false, library.target->processor);
        const bool bias_types_match = config.cd == kernel::cd_format::f16
            ? std::ranges::equal(problem.bias_types, std::array{0u, 4u})
            : std::ranges::equal(problem.bias_types, std::array{0u});
        if (contract.ab != config.ab || contract.cd != config.cd ||
            contract.operands != config.operands || !problem.user_args ||
            !problem.universal_args.value_or(true) || !problem.use_beta || problem.bias_mode != 1 ||
            problem.beta_only_bias || problem.bias_source != "D" || problem.scale_alpha_vector != 1 ||
            !bias_types_match || !problem.activation ||
            problem.activation_type != "hipblaslt_all" || problem.activation_compute_type != 0 ||
            problem.activation_no_guard || problem.activation_func_call ||
            !problem.high_precision_accumulation || problem.stochastic_rounding)
            throw std::runtime_error("Stream-K requires the verified input types, layout, beta, D bias, scale and activation");
    }

    const std::string name = "Stream-K";
    const auto field = [&](auto member, const char* label) -> const auto& {
        return required_geometry(selected.*member, library.defaults.*member, label, name);
    };
    const auto supplied = [&](auto member) -> const auto& {
        return selected.*member ? selected.*member : library.defaults.*member;
    };
    using geometry = k0_yaml_geometry;
    if (!std::ranges::equal(field(&geometry::isa, "ISA"), library.target->isa) ||
        field(&geometry::tile_m, "MacroTile0") != static_cast<int>(config.macro_tile[0]) ||
        field(&geometry::tile_n, "MacroTile1") != static_cast<int>(config.macro_tile[1]) ||
        field(&geometry::depth_u, "DepthU") != static_cast<int>(config.depth_u) ||
        !std::ranges::equal(field(&geometry::workgroup, "WorkGroup"), config.workgroup) ||
        !std::ranges::equal(field(&geometry::matrix_instruction, "MatrixInstruction"), std::array{16, 16, 32, 1}) ||
        !std::ranges::equal(field(&geometry::wave_group, "MIWaveGroup"), std::array{2, 2}) ||
        !std::ranges::equal(field(&geometry::wave_tile, "MIWaveTile"),
                            std::array{config.wave_fragments.rows, config.wave_fragments.columns}) ||
        field(&geometry::threads, "NumThreads") != static_cast<int>(config.max_workgroup_size) ||
        field(&geometry::wavefront, "WavefrontSize") != 64)
        throw std::runtime_error("Stream-K row has unverified ISA, tile, DepthU or wave geometry");

    const auto& support = field(&geometry::internal_support, "InternalSupportParams");
    const auto& curve = supplied(&geometry::space_filling);
    if (support.version.value_or(3) != 3 || !support.universal.value_or(false) || !support.custom_stagger.value_or(false) ||
        !support.custom_mapping || support.user_gsu || support.use_sfc || (curve && !curve->empty()) ||
        !supplied(&geometry::universal_args).value_or(true) ||
        field(&geometry::stream_k, "StreamK") != 5 ||
        field(&geometry::stream_k_atomic, "StreamKAtomic") != 0 ||
        field(&geometry::stream_k_xcc_mapping, "StreamKXCCMapping") != 0 ||
        supplied(&geometry::stream_k_reduction) || supplied(&geometry::tile_processing) ||
        supplied(&geometry::work_assignment) ||
        field(&geometry::local_split, "LocalSplitU") != 1 ||
        field(&geometry::global_split, "GlobalSplitU") != 0 ||
        field(&geometry::split_algorithm, "GlobalSplitUAlgorithm") != "MultipleBuffer" ||
        field(&geometry::split_accumulation, "_GlobalAccumulation") != "PartialsBuffer" ||
        field(&geometry::split_coalesced, "GlobalSplitUCoalesced") ||
        field(&geometry::split_round_robin, "GlobalSplitUWorkGroupMappingRoundRobin") ||
        field(&geometry::mapping, "WorkGroupMapping") != 0 ||
        field(&geometry::mapping_xcc, "WorkGroupMappingXCC") != -1 ||
        field(&geometry::mapping_group, "WorkGroupMappingXCCGroup") != -1 ||
        field(&geometry::stagger, "StaggerU") != 0 ||
        field(&geometry::stagger_stride, "StaggerUStride") != static_cast<int>(2 * config.depth_u) ||
        field(&geometry::stagger_mapping, "StaggerUMapping") != 1 ||
        supplied(&geometry::stagger_shift).value_or(0) != 0 ||
        supplied(&geometry::adaptive_gsu).value_or(0) != 0 ||
        supplied(&geometry::adaptive_ntab).value_or(0) != 0 ||
        !supplied(&geometry::custom_kernel).value_or("").empty())
        throw std::runtime_error("Stream-K row has an unverified v3 queue, workspace, or traversal contract");

    const auto packing = static_cast<int>(config.workspace_packing);
    const auto source_vector_width_b = match == profiles.end() ? 1 : match->source_vector_width_b;
    if (!field(&geometry::source_swap, "SourceSwap") ||
        !field(&geometry::activation_fused, "ActivationFused") ||
        supplied(&geometry::activation_func_call).value_or(false) ||
        field(&geometry::global_write_width, "GlobalWriteVectorWidth") != packing ||
        field(&geometry::store_width, "StoreVectorWidth") != packing ||
        supplied(&geometry::vector_width_a).value_or(1) != packing ||
        supplied(&geometry::vector_width_b).value_or(1) != source_vector_width_b ||
        field(&geometry::m_multiple, "AssertFree0ElementMultiple") != 1 ||
        field(&geometry::n_multiple, "AssertFree1ElementMultiple") != 1 ||
        field(&geometry::k_multiple, "AssertSummationElementMultiple") != 1 ||
        !std::ranges::equal(field(&geometry::packed_c0, "PackedC0IndicesX"), std::array{0}) ||
        !std::ranges::equal(field(&geometry::packed_c1, "PackedC1IndicesX"), std::array{1}) ||
        field(&geometry::prefetch, "PrefetchGlobalRead") != 2 ||
        supplied(&geometry::non_temporal_a).value_or(0) != 0 ||
        supplied(&geometry::non_temporal_b).value_or(0) != 0)
        throw std::runtime_error("Stream-K row requires the verified workspace packing and prefetch-2 profile");
    return {std::string(profile_name), *request};
}

struct gfx942_k1_native_alias {
    bool mi_arch_vgpr;
    int non_temporal_a, non_temporal_b;
};

struct gfx942_source_store_policy {
    int width, remap_width;
};

struct gfx942_typed_source_row {
    unsigned index;
    std::string_view uid;
    kernel::cd_format cd;
    int depth;
    int read_a;
    int read_b;
    std::array<int, 2> macro_tile{16, 16};
    kernel::contiguous_axis b = kernel::contiguous_axis::free;
    bool source_swap = false;
    bool multiple_buffer_accumulation = false;
    grouped_catalog_schedule schedule = grouped_catalog_schedule::ordinary;
    kernel::contiguous_axis a = kernel::contiguous_axis::free;
    std::optional<gfx942_k1_native_alias> native_alias = std::nullopt;
    const named_k1_request* fixed_request = nullptr;
    std::optional<int> source_single_lds_buffer = std::nullopt;
    std::optional<gfx942_source_store_policy> source_store_policy = std::nullopt;
};

constexpr gfx942_typed_source_row gfx942_fragmented_source(unsigned index, std::string_view uid,
    const named_k1_request& request, gfx942_k1_native_alias native_alias,
    std::array<int, 2> read_widths = {2, 8}, std::optional<int> source_single_lds_buffer = std::nullopt,
    bool source_multiple_buffer = true) {
    const auto& config = *request.request.options;
    return {.index = index, .uid = uid, .cd = config.cd, .depth = static_cast<int>(config.depth_u),
            .read_a = read_widths[0], .read_b = read_widths[1],
            .macro_tile = {static_cast<int>(config.macro_tile[0]), static_cast<int>(config.macro_tile[1])},
            .b = config.operands.b, .source_swap = true, .multiple_buffer_accumulation = source_multiple_buffer,
            .a = config.operands.a, .native_alias = native_alias, .fixed_request = &request,
            .source_single_lds_buffer = source_single_lds_buffer};
}

const gfx942_typed_source_row* find_gfx942_typed_row(const k0_yaml_library& library,
                                                    const k0_yaml_fields& selected) {
    if (library.target->processor != kernel::target::gfx942 || selected.uid.empty())
        return nullptr;
    const auto match_row = [&](std::span<const gfx942_typed_source_row> rows) {
        const auto row = std::ranges::find_if(rows, [&](const auto& candidate) {
            return candidate.index == selected.index && candidate.uid == selected.uid;
        });
        return row == rows.end() ? nullptr : &*row;
    };
    using kernel::cd_format;
    if (library.library_type == "GridBased") {
        using kernel::contiguous_axis;
        static constexpr gfx942_typed_source_row verified[]{
            {.index = 0, .uid = "0uR2wA8ZhsB9", .cd = cd_format::f32, .depth = 32, .read_a = 4, .read_b = 4,
             .b = contiguous_axis::reduction, .a = contiguous_axis::reduction,
             .native_alias = gfx942_k1_native_alias{false, 0, 0}},
            {.index = 0, .uid = "0uR2w9zQbxV3", .cd = cd_format::f16, .depth = 32, .read_a = 4, .read_b = 4,
             .b = contiguous_axis::reduction, .a = contiguous_axis::reduction,
             .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        };
        return match_row(verified);
    }
    if (library.library_type != "FreeSize")
        return nullptr;
    using gfx942_a_free_source_row = gfx942_typed_source_row;
    constexpr auto am_bk_depth32_source = [](unsigned index, std::string_view uid, int read_a,
                                               bool source_swap, gfx942_source_store_policy stores) {
        auto row = gfx942_fragmented_source(index, uid, k1_gfx942_16x192_hhs_am_bk_request,
                                           {false, 0, 0}, {read_a, 4}, 0, false);
        row.source_swap = source_swap;
        row.source_store_policy = stores;
        return row;
    };
    constexpr auto am_bn_source_alias = [](unsigned index, std::string_view uid, cd_format cd,
                                           int depth, int read_a, int read_b,
                                           std::array<int, 2> macro_tile = {16, 16}) {
        return gfx942_typed_source_row{.index = index, .uid = uid, .cd = cd, .depth = depth,
            .read_a = read_a, .read_b = read_b, .macro_tile = macro_tile, .source_swap = true,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}, .source_single_lds_buffer = 0,
            .source_store_policy = gfx942_source_store_policy{1, 0}};
    };
    constexpr auto unswapped_fragment = [](unsigned index, std::string_view uid,
                                           const named_k1_request& request, std::array<int, 2> reads,
                                           int source_single_lds_buffer) {
        auto row = gfx942_fragmented_source(index, uid, request, {false, 0, 0}, reads,
                                           source_single_lds_buffer, false);
        row.source_swap = false;
        row.source_store_policy = gfx942_source_store_policy{4, row.cd == kernel::cd_format::f16 ? 4 : 2};
        return row;
    };
    static constexpr gfx942_typed_source_row rows[]{
        unswapped_fragment(9, "0uR2vqcElFhY", k1_gfx942_64x48_hhs_kn_depth32_request, {4, 2}, 0),
        unswapped_fragment(13, "0uR2vqcFAz0J", k1_gfx942_32x96_hhs_kn_depth32_request, {4, 4}, 0),
        unswapped_fragment(21, "0uR2vqcEliWO", k1_gfx942_16x192_hhs_kn_request, {2, 8}, 0),
        unswapped_fragment(9, "0uR2vqd8VtPa", k1_gfx942_64x48_hss_kn_depth32_request, {4, 2}, 0),
        unswapped_fragment(13, "0uR2vqd8aPVD", k1_gfx942_32x96_hss_kn_depth32_request, {4, 4}, 0),
        unswapped_fragment(5, "0uR2vqwei7We", k1_gfx942_64x48_hhs_kk_depth32_request, {4, 2}, 0),
        unswapped_fragment(9, "0uR2vqwfQK1G", k1_gfx942_32x96_hhs_kk_depth32_request, {4, 4}, 0),
        unswapped_fragment(12, "0uR2vqwdabqW", k1_gfx942_16x128_hhs_kk_depth32_request, {2, 4}, 0),
        unswapped_fragment(18, "0uR2vqwe5pAJ", k1_gfx942_16x192_hhs_kk_request, {2, 4}, 0),
        unswapped_fragment(24, "0uR2vqweJQEN", k1_gfx942_16x256_hhs_kk_request, {2, 4}, 1),
        unswapped_fragment(38, "0uR2vqwbYw7u", k1_gfx942_16x128_hhs_kk_depth64_request, {4, 8}, 1),
        unswapped_fragment(5, "0uR2vqyDTXFC", k1_gfx942_64x48_hss_kk_depth32_request, {4, 2}, 0),
        unswapped_fragment(9, "0uR2vqyDFAHs", k1_gfx942_32x96_hss_kk_depth32_request, {4, 4}, 0),
        unswapped_fragment(12, "0uR2vqyDJjaN", k1_gfx942_16x128_hss_kk_depth32_request, {2, 4}, 0),
        unswapped_fragment(24, "0uR2vqyCT3vy", k1_gfx942_16x256_hss_kk_request, {2, 4}, 1),
        unswapped_fragment(38, "0uR2vqyBtq8l", k1_gfx942_16x128_hss_kk_depth64_request, {4, 8}, 1),
        gfx942_fragmented_source(515, "0uR2vqblQmDX", k1_gfx942_64x32_hhs_request, {true, 0, 0}),
        gfx942_fragmented_source(517, "0uR2vqblQ7jT", k1_gfx942_64x32_hhs_request, {true, 4, 0}),
        gfx942_fragmented_source(71, "0uR2vqVXSXUQ", k1_gfx942_64x32_bbs_request, {true, 0, 0}),
        gfx942_fragmented_source(73, "0uR2vqVXOtLP", k1_gfx942_64x32_bbs_request, {true, 4, 0}),
        gfx942_fragmented_source(1444, "0uR2vqb4ziYS", k1_gfx942_16x128_hhs_depth64_request, {true, 0, 0}),
        gfx942_fragmented_source(1450, "0uR2vqb5jFvf", k1_gfx942_16x128_hhs_depth64_request, {true, 0, 0}),
        gfx942_fragmented_source(1561, "0uR2vqb0Pi7P", k1_gfx942_16x128_hhs_depth64_request, {true, 0, 4}),
        gfx942_fragmented_source(1658, "0uR2vqaz7zpm", k1_gfx942_16x128_hhs_depth32_request, {true, 0, 0}),
        gfx942_fragmented_source(1000, "0uR2vqUrdPWg", k1_gfx942_16x128_bbs_depth64_request, {true, 0, 0}),
        gfx942_fragmented_source(1006, "0uR2vqUruoSX", k1_gfx942_16x128_bbs_depth64_request, {true, 0, 0}),
        gfx942_fragmented_source(1117, "0uR2vqUoA0Vy", k1_gfx942_16x128_bbs_depth64_request, {true, 0, 4}),
        gfx942_fragmented_source(1214, "0uR2vqUkQPhD", k1_gfx942_16x128_bbs_depth32_request, {true, 0, 0}),
        gfx942_fragmented_source(497, "0uR2vqbnAPfh", k1_gfx942_64x32_hhs_depth128_request,
                                    {true, 4, 0}, {8, 8}, 1),
        gfx942_fragmented_source(814, "0uR2vqbVO9nO", k1_gfx942_64x32_hhs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 0),
        gfx942_fragmented_source(896, "0uR2vqbRafIY", k1_gfx942_64x32_hhs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 1),
        gfx942_fragmented_source(751, "0uR2vqbYbv91", k1_gfx942_32x64_hhs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 1),
        gfx942_fragmented_source(813, "0uR2vqbV9CjI", k1_gfx942_32x64_hhs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 0),
        gfx942_fragmented_source(53, "0uR2vqVZBLQO", k1_gfx942_64x32_bbs_depth128_request,
                                    {true, 4, 0}, {8, 8}, 1),
        gfx942_fragmented_source(370, "0uR2vqVI5UMb", k1_gfx942_64x32_bbs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 0),
        gfx942_fragmented_source(452, "0uR2vqVDwUcy", k1_gfx942_64x32_bbs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 1),
        gfx942_fragmented_source(307, "0uR2vqVL86uZ", k1_gfx942_32x64_bbs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 1),
        gfx942_fragmented_source(369, "0uR2vqVI6Fi6", k1_gfx942_32x64_bbs_depth128_request,
                                    {true, 0, 0}, {8, 8}, 0),
        gfx942_fragmented_source(125, "0uR2vqc8bWmB", k1_gfx942_16x128_hhs_depth32_request,
                                 {false, 0, 0}, {2, 8}, 0, false),
        gfx942_fragmented_source(295, "0uR2vqby2OuY", k1_gfx942_16x128_hhs_depth64_request,
                                 {false, 0, 0}, {4, 8}, 1, false),
        gfx942_fragmented_source(125, "0uR2vqd55edw", k1_gfx942_16x128_hss_kn_depth32_request,
                                 {false, 0, 0}, {2, 8}, 0, false),
        gfx942_fragmented_source(295, "0uR2vqczaf7l", k1_gfx942_16x128_hss_kn_depth64_request,
                                 {false, 0, 0}, {4, 8}, 1, false),
        gfx942_fragmented_source(119, "0uR2vqwW1tzq", k1_gfx942_16x128_hhs_kk_depth32_request,
                                 {false, 0, 0}, {2, 4}, 0, false),
        gfx942_fragmented_source(281, "0uR2vqwI49FG", k1_gfx942_16x128_hhs_kk_depth64_request,
                                 {false, 0, 0}, {4, 8}, 1, false),
        gfx942_fragmented_source(119, "0uR2vqy8cxev", k1_gfx942_16x128_hss_kk_depth32_request,
                                 {false, 0, 0}, {2, 4}, 0, false),
        gfx942_fragmented_source(281, "0uR2vqy4UQhf", k1_gfx942_16x128_hss_kk_depth64_request,
                                 {false, 0, 0}, {4, 8}, 1, false),
        gfx942_fragmented_source(803, "0uR2vqvfaYm9", k1_gfx942_64x32_hhs_kk_depth128_request,
                                 {true, 0, 0}, {8, 8}, 0),
        gfx942_fragmented_source(359, "0uR2vqiBcpXf", k1_gfx942_64x32_bbs_kk_depth128_request,
                                 {true, 0, 0}, {8, 8}, 0),
        gfx942_fragmented_source(1548, "0uR2vqb2447H", k1_gfx942_16x256_hhs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(1562, "0uR2vqb1MSFN", k1_gfx942_16x256_hhs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(1665, "0uR2vqayY3Pu", k1_gfx942_16x256_hhs_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(1666, "0uR2vqayXjbj", k1_gfx942_16x256_hhs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(1673, "0uR2vqaxnsTR", k1_gfx942_16x256_hhs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(1104, "0uR2vqUngkDU", k1_gfx942_16x256_bbs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(1118, "0uR2vqUnbXoI", k1_gfx942_16x256_bbs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(1221, "0uR2vqUkjAoc", k1_gfx942_16x256_bbs_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(1222, "0uR2vqUkLWB1", k1_gfx942_16x256_bbs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(1229, "0uR2vqUkopBi", k1_gfx942_16x256_bbs_request,
                                 {true, 0, 4}, {2, 8}, 1),
        gfx942_fragmented_source(190, "0uR2vqc3YQxI", k1_gfx942_16x256_hhs_request,
                                 {false, 0, 0}, {2, 8}, 1, false),
        gfx942_fragmented_source(190, "0uR2vqd2aOOJ", k1_gfx942_16x256_hss_request,
                                 {false, 0, 0}, {2, 8}, 1, false),
        gfx942_fragmented_source(184, "0uR2vqwQDvl6", k1_gfx942_16x256_hhs_kk_request,
                                 {false, 0, 0}, {2, 4}, 1, false),
        gfx942_fragmented_source(184, "0uR2vqy7XTav", k1_gfx942_16x256_hss_kk_request,
                                 {false, 0, 0}, {2, 4}, 1, false),
        gfx942_fragmented_source(186, "0uR2vqwQ3PNw", k1_gfx942_48x256_hhs_kk_request,
                                 {false, 0, 0}, {2, 4}, 1, false),
        gfx942_fragmented_source(186, "0uR2vqy83a63", k1_gfx942_48x256_hss_kk_request,
                                 {false, 0, 0}, {2, 4}, 1, false),
        gfx942_fragmented_source(1226, "0uR2vqUkk9tx", k1_gfx942_48x256_bbs_kn_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(192, "0uR2vqc382Ld", k1_gfx942_48x256_hhs_kn_request,
                                 {false, 0, 0}, {2, 8}, 1, false),
        gfx942_fragmented_source(1670, "0uR2vqax5xKx", k1_gfx942_48x256_hhs_kn_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(192, "0uR2vqd3EgpU", k1_gfx942_48x256_hss_kn_request,
                                 {false, 0, 0}, {2, 8}, 1, false),
        gfx942_fragmented_source(152, "0uR2vqwS56uG", k1_gfx942_16x192_hhs_kk_request,
                                 {false, 0, 0}, {2, 4}, 0, false),
        am_bk_depth32_source(22, "0uR2vqP3u3wo", 2, false, {4, 4}),
        am_bk_depth32_source(23, "0uR2vqP3zkAE", 1, false, {4, 4}),
        am_bk_depth32_source(174, "0uR2vqOtDNJ1", 2, true, {1, 0}),
        am_bk_depth32_source(175, "0uR2vqOtnSDT", 1, true, {1, 0}),
        gfx942_fragmented_source(1007, "0uR2vqUrZtE8", k1_gfx942_16x192_bbs_kn_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(158, "0uR2vqc5uvS7", k1_gfx942_16x192_hhs_kn_request,
                                 {false, 0, 0}, {2, 8}, 0, false),
        gfx942_fragmented_source(1451, "0uR2vqb5haNg", k1_gfx942_16x192_hhs_kn_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(73, "0uR2vqwZuRdV", k1_gfx942_192x16_hhs_kk_request,
                                 {false, 0, 0}, {4, 2}, 0, false),
        gfx942_fragmented_source(75, "0uR2vqcBmAqh", k1_gfx942_192x16_hhs_kn_request,
                                 {false, 0, 0}, {4, 2}, 0, false),
        gfx942_fragmented_source(76, "0uR2vqcAlwSS", k1_gfx942_192x16_hhs_kn_request,
                                 {false, 0, 0}, {4, 1}, 0, false),
        gfx942_fragmented_source(121, "0uR2vqwV8rB2", k1_gfx942_48x128_hhs_kk_request,
                                 {false, 0, 0}, {2, 4}, 0, false),
        gfx942_fragmented_source(121, "0uR2vqy8ZmTM", k1_gfx942_48x128_hss_kk_request,
                                 {false, 0, 0}, {2, 4}, 0, false),
        gfx942_fragmented_source(1009, "0uR2vqUrXLdn", k1_gfx942_48x128_bbs_kn_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(127, "0uR2vqc8gBDw", k1_gfx942_48x128_hhs_kn_request,
                                 {false, 0, 0}, {2, 8}, 0, false),
        gfx942_fragmented_source(1453, "0uR2vqb5p5b4", k1_gfx942_48x128_hhs_kn_request,
                                 {true, 0, 0}, {2, 8}, 1),
        gfx942_fragmented_source(127, "0uR2vqd5IpDZ", k1_gfx942_48x128_hss_kn_request,
                                 {false, 0, 0}, {2, 8}, 0, false),
        gfx942_fragmented_source(109, "0uR2vqwVfGWl", k1_gfx942_96x96_hhs_kk_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(115, "0uR2vqc841mo", k1_gfx942_96x96_hhs_kn_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(239, "0uR2vqwM81Cz", k1_gfx942_96x32_hhs_kk_request,
                                 {false, 0, 0}, {8, 8}, 1, false),
        gfx942_fragmented_source(72, "0uR2vqVXSMMr", k1_gfx942_96x32_bbs_kn_request,
                                 {true, 4, 0}, {2, 8}, 1),
        gfx942_fragmented_source(251, "0uR2vqc0gesP", k1_gfx942_96x32_hhs_kn_request,
                                 {false, 0, 0}, {8, 8}, 1, false),
        gfx942_fragmented_source(516, "0uR2vqbl4mgU", k1_gfx942_96x32_hhs_kn_request,
                                 {true, 4, 0}, {2, 8}, 1),
        gfx942_fragmented_source(107, "0uR2vqwVnEld", k1_gfx942_32x96_hhs_kk_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(77, "0uR2vqwYv6Sp", k1_gfx942_96x32_hhs_kk_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(113, "0uR2vqc8OrGu", k1_gfx942_32x96_hhs_kn_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(81, "0uR2vqcAygi7", k1_gfx942_96x32_hhs_kn_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(107, "0uR2vqy9nQom", k1_gfx942_32x96_hss_kk_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(77, "0uR2vqyBXXJP", k1_gfx942_96x32_hss_kk_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(113, "0uR2vqd5Sn6g", k1_gfx942_32x96_hss_kn_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(81, "0uR2vqd6lZ2k", k1_gfx942_96x32_hss_kn_depth32_request,
                                 {false, 0, 0}, {4, 4}, 0, false),
        gfx942_fragmented_source(251, "0uR2vqwKaAY1", k1_gfx942_48x64_hhs_kk_depth64_request,
                                 {false, 0, 0}, {4, 8}, 1, false),
        gfx942_fragmented_source(83, "0uR2vqwXsVjw", k1_gfx942_64x48_hhs_kk_depth32_request,
                                 {false, 0, 0}, {4, 2}, 0, false),
        gfx942_fragmented_source(89, "0uR2vqwXzt2V", k1_gfx942_48x64_hhs_kk_depth32_request,
                                 {false, 0, 0}, {2, 4}, 0, false),
        gfx942_fragmented_source(265, "0uR2vqbzNU5e", k1_gfx942_48x64_hhs_kn_depth64_request,
                                 {false, 0, 0}, {4, 8}, 0, false),
        gfx942_fragmented_source(89, "0uR2vqcAmw0p", k1_gfx942_64x48_hhs_kn_depth32_request,
                                 {false, 0, 0}, {4, 2}, 0, false),
        gfx942_fragmented_source(95, "0uR2vqc9SzE9", k1_gfx942_48x64_hhs_kn_depth32_request,
                                 {false, 0, 0}, {2, 8}, 0, false),
        gfx942_fragmented_source(251, "0uR2vqy5gxIf", k1_gfx942_48x64_hss_kk_depth64_request,
                                 {false, 0, 0}, {4, 8}, 1, false),
        gfx942_fragmented_source(83, "0uR2vqyBMg3V", k1_gfx942_64x48_hss_kk_depth32_request,
                                 {false, 0, 0}, {4, 2}, 0, false),
        gfx942_fragmented_source(89, "0uR2vqyA3Qp9", k1_gfx942_48x64_hss_kk_depth32_request,
                                 {false, 0, 0}, {2, 4}, 0, false),
        gfx942_fragmented_source(265, "0uR2vqd0Azeb", k1_gfx942_48x64_hss_kn_depth64_request,
                                 {false, 0, 0}, {4, 8}, 0, false),
        gfx942_fragmented_source(89, "0uR2vqd6rKo0", k1_gfx942_64x48_hss_kn_depth32_request,
                                 {false, 0, 0}, {4, 2}, 0, false),
        gfx942_fragmented_source(95, "0uR2vqd51u5Y", k1_gfx942_48x64_hss_kn_depth32_request,
                                 {false, 0, 0}, {2, 8}, 0, false),
        gfx942_typed_source_row{.index = 2083, .uid = "0uR2vquY0TjY", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}, .fixed_request = &k1_gfx942_16x32_hhs_request},
        gfx942_typed_source_row{.index = 1639, .uid = "0uR2vqh4PlK5", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}, .fixed_request = &k1_gfx942_16x32_bbs_request},
        am_bn_source_alias(81, "0uR2vq5nfhky", cd_format::f16, 32, 8, 8),
        am_bn_source_alias(82, "0uR2vq5o8DRM", cd_format::f16, 32, 1, 8),
        am_bn_source_alias(83, "0uR2vq5nx0EN", cd_format::f16, 32, 8, 1),
        am_bn_source_alias(84, "0uR2vq5oMt55", cd_format::f16, 32, 1, 1),
        am_bn_source_alias(81, "0uR2vq6xFItL", cd_format::f32, 32, 8, 8),
        am_bn_source_alias(82, "0uR2vq6xtQRf", cd_format::f32, 32, 1, 8),
        am_bn_source_alias(83, "0uR2vq6xL9yG", cd_format::f32, 32, 8, 1),
        am_bn_source_alias(84, "0uR2vq6xdlmN", cd_format::f32, 32, 1, 1),
        am_bn_source_alias(259, "0uR2vq5eX8p9", cd_format::f16, 64, 8, 8),
        am_bn_source_alias(260, "0uR2vq5dTP8M", cd_format::f16, 64, 1, 8),
        am_bn_source_alias(261, "0uR2vq5cb40f", cd_format::f16, 64, 8, 1),
        am_bn_source_alias(262, "0uR2vq5d6Gup", cd_format::f16, 64, 1, 1),
        am_bn_source_alias(259, "0uR2vq6sdeD7", cd_format::f32, 64, 8, 8),
        am_bn_source_alias(260, "0uR2vq6ryd6o", cd_format::f32, 64, 1, 8),
        am_bn_source_alias(261, "0uR2vq6sUbKX", cd_format::f32, 64, 8, 1),
        am_bn_source_alias(262, "0uR2vq6rnvAD", cd_format::f32, 64, 1, 1),
        am_bn_source_alias(85, "0uR2vq5oVmqu", cd_format::f16, 32, 8, 4, {32, 16}),
        am_bn_source_alias(86, "0uR2vq5nxHRP", cd_format::f16, 32, 8, 1, {32, 16}),
        am_bn_source_alias(85, "0uR2vq6y9S3G", cd_format::f32, 32, 8, 4, {32, 16}),
        am_bn_source_alias(86, "0uR2vq6xYpsW", cd_format::f32, 32, 8, 1, {32, 16}),
        am_bn_source_alias(87, "0uR2vq5nx30b", cd_format::f16, 32, 8, 2, {64, 16}),
        am_bn_source_alias(88, "0uR2vq5ngzW8", cd_format::f16, 32, 8, 1, {64, 16}),
        am_bn_source_alias(87, "0uR2vq6xpTfm", cd_format::f32, 32, 8, 2, {64, 16}),
        am_bn_source_alias(88, "0uR2vq6y0dRw", cd_format::f32, 32, 8, 1, {64, 16}),
        am_bn_source_alias(263, "0uR2vq5cdNc4", cd_format::f16, 64, 8, 8, {32, 16}),
        am_bn_source_alias(264, "0uR2vq5d6WCq", cd_format::f16, 64, 8, 1, {32, 16}),
        am_bn_source_alias(263, "0uR2vq6rme9t", cd_format::f32, 64, 8, 8, {32, 16}),
        am_bn_source_alias(264, "0uR2vq6s3lNL", cd_format::f32, 64, 8, 1, {32, 16}),
        am_bn_source_alias(265, "0uR2vq5dBtzL", cd_format::f16, 64, 8, 4, {64, 16}),
        am_bn_source_alias(266, "0uR2vq5ckJbb", cd_format::f16, 64, 8, 1, {64, 16}),
        am_bn_source_alias(265, "0uR2vq6rjLrW", cd_format::f32, 64, 8, 4, {64, 16}),
        am_bn_source_alias(266, "0uR2vq6rm5dU", cd_format::f32, 64, 8, 1, {64, 16}),
        am_bn_source_alias(109, "0uR2vq5mMv3G", cd_format::f16, 32, 2, 8, {16, 64}),
        am_bn_source_alias(110, "0uR2vq5m9a4p", cd_format::f16, 32, 1, 8, {16, 64}),
        am_bn_source_alias(109, "0uR2vq6wItJL", cd_format::f32, 32, 2, 8, {16, 64}),
        am_bn_source_alias(110, "0uR2vq6wtJrx", cd_format::f32, 32, 1, 8, {16, 64}),
        am_bn_source_alias(287, "0uR2vq5cDX27", cd_format::f16, 64, 4, 8, {16, 64}),
        am_bn_source_alias(288, "0uR2vq5bx8Sb", cd_format::f16, 64, 1, 8, {16, 64}),
        am_bn_source_alias(287, "0uR2vq6qUiRF", cd_format::f32, 64, 4, 8, {16, 64}),
        am_bn_source_alias(288, "0uR2vq6qXPBb", cd_format::f32, 64, 1, 8, {16, 64}),
        am_bn_source_alias(95, "0uR2vq5nGcPN", cd_format::f16, 32, 4, 4, {32, 32}),
        am_bn_source_alias(95, "0uR2vq6w9kMP", cd_format::f32, 32, 4, 4, {32, 32}),
        am_bn_source_alias(273, "0uR2vq5cJzWE", cd_format::f16, 64, 8, 8, {32, 32}),
        am_bn_source_alias(273, "0uR2vq6r368f", cd_format::f32, 64, 8, 8, {32, 32}),
        am_bn_source_alias(414, "0uR2vq5Uv6vm", cd_format::f16, 128, 8, 8, {32, 32}),
        am_bn_source_alias(414, "0uR2vq6o3aaS", cd_format::f32, 128, 8, 8, {32, 32}),
        gfx942_a_free_source_row{0, "0uR2vq702kOO", cd_format::f32, 32, 8, 8},
        gfx942_a_free_source_row{1, "0uR2vq70CZS3", cd_format::f32, 32, 1, 8},
        gfx942_a_free_source_row{2, "0uR2vq6zhjKI", cd_format::f32, 32, 8, 1},
        gfx942_a_free_source_row{3, "0uR2vq6zrri3", cd_format::f32, 32, 1, 1},
        gfx942_a_free_source_row{0, "0uR2vq5tGqLF", cd_format::f16, 32, 8, 8},
        gfx942_a_free_source_row{1, "0uR2vq5tFwgP", cd_format::f16, 32, 1, 8},
        gfx942_a_free_source_row{2, "0uR2vq5swAbP", cd_format::f16, 32, 8, 1},
        gfx942_a_free_source_row{3, "0uR2vq5sw7of", cd_format::f16, 32, 1, 1},
        gfx942_a_free_source_row{32, "0uR2vq5s2XKI", cd_format::f16, 64, 8, 8},
        gfx942_a_free_source_row{33, "0uR2vq5rEhzt", cd_format::f16, 64, 1, 8},
        gfx942_a_free_source_row{34, "0uR2vq5s2MFB", cd_format::f16, 64, 8, 1},
        gfx942_a_free_source_row{35, "0uR2vq5rSz6T", cd_format::f16, 64, 1, 1},
        gfx942_a_free_source_row{61, "0uR2vq5pTBz9", cd_format::f16, 128, 8, 8},
        gfx942_a_free_source_row{62, "0uR2vq5oz5jG", cd_format::f16, 128, 1, 8},
        gfx942_a_free_source_row{63, "0uR2vq5prYrM", cd_format::f16, 128, 8, 1},
        gfx942_a_free_source_row{64, "0uR2vq5oqzPR", cd_format::f16, 128, 1, 1},
        gfx942_a_free_source_row{32, "0uR2vq6yxxZ4", cd_format::f32, 64, 8, 8},
        gfx942_a_free_source_row{33, "0uR2vq6z0CF0", cd_format::f32, 64, 1, 8},
        gfx942_a_free_source_row{34, "0uR2vq6yT57m", cd_format::f32, 64, 8, 1},
        gfx942_a_free_source_row{35, "0uR2vq6yPVvK", cd_format::f32, 64, 1, 1},
        gfx942_a_free_source_row{61, "0uR2vq6xg6aV", cd_format::f32, 128, 8, 8},
        gfx942_a_free_source_row{62, "0uR2vq6y8VFR", cd_format::f32, 128, 1, 8},
        gfx942_a_free_source_row{63, "0uR2vq6xnj5i", cd_format::f32, 128, 8, 1},
        gfx942_a_free_source_row{64, "0uR2vq6xSjyk", cd_format::f32, 128, 1, 1},
        gfx942_a_free_source_row{12, "0uR2vq5t9ozo", cd_format::f16, 32, 2, 8, {16, 64}},
        gfx942_a_free_source_row{13, "0uR2vq5sI7H4", cd_format::f16, 32, 1, 8, {16, 64}},
        gfx942_a_free_source_row{44, "0uR2vq5qQKqe", cd_format::f16, 64, 4, 8, {16, 64}},
        gfx942_a_free_source_row{45, "0uR2vq5qAQHj", cd_format::f16, 64, 1, 8, {16, 64}},
        gfx942_a_free_source_row{71, "0uR2vq5pNVgj", cd_format::f16, 128, 8, 8, {16, 64}},
        gfx942_a_free_source_row{72, "0uR2vq5oTpFt", cd_format::f16, 128, 1, 8, {16, 64}},
        gfx942_a_free_source_row{12, "0uR2vq6zlqOQ", cd_format::f32, 32, 2, 8, {16, 64}},
        gfx942_a_free_source_row{13, "0uR2vq6zVVTJ", cd_format::f32, 32, 1, 8, {16, 64}},
        gfx942_a_free_source_row{44, "0uR2vq6yM5n0", cd_format::f32, 64, 4, 8, {16, 64}},
        gfx942_a_free_source_row{45, "0uR2vq6zGvjd", cd_format::f32, 64, 1, 8, {16, 64}},
        gfx942_a_free_source_row{71, "0uR2vq6xazwO", cd_format::f32, 128, 8, 8, {16, 64}},
        gfx942_a_free_source_row{72, "0uR2vq6xDyTX", cd_format::f32, 128, 1, 8, {16, 64}},
        gfx942_a_free_source_row{4, "0uR2vq5t5Asb", cd_format::f16, 32, 8, 4, {32, 16}},
        gfx942_a_free_source_row{5, "0uR2vq5sSoyk", cd_format::f16, 32, 8, 1, {32, 16}},
        gfx942_a_free_source_row{36, "0uR2vq5qwxBs", cd_format::f16, 64, 8, 8, {32, 16}},
        gfx942_a_free_source_row{37, "0uR2vq5pyzxh", cd_format::f16, 64, 8, 1, {32, 16}},
        gfx942_a_free_source_row{65, "0uR2vq5oxaK4", cd_format::f16, 128, 8, 8, {32, 16}},
        gfx942_a_free_source_row{66, "0uR2vq5pcD3I", cd_format::f16, 128, 8, 1, {32, 16}},
        gfx942_a_free_source_row{4, "0uR2vq70O1zI", cd_format::f32, 32, 8, 4, {32, 16}},
        gfx942_a_free_source_row{5, "0uR2vq70FRSw", cd_format::f32, 32, 8, 1, {32, 16}},
        gfx942_a_free_source_row{36, "0uR2vq6z3rbH", cd_format::f32, 64, 8, 8, {32, 16}},
        gfx942_a_free_source_row{37, "0uR2vq6zALyw", cd_format::f32, 64, 8, 1, {32, 16}},
        gfx942_a_free_source_row{65, "0uR2vq6xb9uV", cd_format::f32, 128, 8, 8, {32, 16}},
        gfx942_a_free_source_row{66, "0uR2vq6xhDtp", cd_format::f32, 128, 8, 1, {32, 16}},
        gfx942_a_free_source_row{6, "0uR2vq5sc1Xt", cd_format::f16, 32, 8, 2, {64, 16}},
        gfx942_a_free_source_row{7, "0uR2vq5t6K2O", cd_format::f16, 32, 8, 1, {64, 16}},
        gfx942_a_free_source_row{38, "0uR2vq5qxloo", cd_format::f16, 64, 8, 4, {64, 16}},
        gfx942_a_free_source_row{39, "0uR2vq5qvZr3", cd_format::f16, 64, 8, 1, {64, 16}},
        gfx942_a_free_source_row{67, "0uR2vq5ph5LD", cd_format::f16, 128, 8, 8, {64, 16}},
        gfx942_a_free_source_row{68, "0uR2vq5p8skl", cd_format::f16, 128, 8, 1, {64, 16}},
        gfx942_a_free_source_row{6, "0uR2vq70QJ30", cd_format::f32, 32, 8, 2, {64, 16}},
        gfx942_a_free_source_row{7, "0uR2vq6zo7bl", cd_format::f32, 32, 8, 1, {64, 16}},
        gfx942_a_free_source_row{38, "0uR2vq6zQnQc", cd_format::f32, 64, 8, 4, {64, 16}},
        gfx942_a_free_source_row{39, "0uR2vq6zOcOs", cd_format::f32, 64, 8, 1, {64, 16}},
        gfx942_a_free_source_row{67, "0uR2vq6xuU39", cd_format::f32, 128, 8, 8, {64, 16}},
        gfx942_a_free_source_row{68, "0uR2vq6xMfia", cd_format::f32, 128, 8, 1, {64, 16}},
        gfx942_a_free_source_row{8, "0uR2vq5sDvcf", cd_format::f16, 32, 4, 4, {32, 32}},
        gfx942_a_free_source_row{40, "0uR2vq5qw04e", cd_format::f16, 64, 8, 8, {32, 32}},
        gfx942_a_free_source_row{69, "0uR2vq5p9Hh6", cd_format::f16, 128, 8, 8, {32, 32}},
        gfx942_a_free_source_row{8, "0uR2vq6zlrOn", cd_format::f32, 32, 4, 4, {32, 32}},
        gfx942_a_free_source_row{40, "0uR2vq6zRdYd", cd_format::f32, 64, 8, 8, {32, 32}},
        gfx942_a_free_source_row{69, "0uR2vq6xmScQ", cd_format::f32, 128, 8, 8, {32, 32}},
        gfx942_a_free_source_row{0, "0uR2vqRWi7hX", cd_format::f32, 32, 8, 4, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{1, "0uR2vqRWttMn", cd_format::f32, 32, 1, 4, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{0, "0uR2vqP4iTIY", cd_format::f16, 32, 8, 4, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{1, "0uR2vqP4QXlz", cd_format::f16, 32, 1, 4, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{2, "0uR2vqP48aMg", cd_format::f16, 32, 8, 4, {32, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{3, "0uR2vqP4cVJB", cd_format::f16, 32, 8, 2, {64, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{4, "0uR2vqP5FGDt", cd_format::f16, 32, 4, 4, {32, 32}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{7, "0uR2vqP47Qxh", cd_format::f16, 32, 2, 4, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{8, "0uR2vqP3OHTs", cd_format::f16, 32, 1, 4, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{33, "0uR2vqP22r5H", cd_format::f16, 64, 8, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{34, "0uR2vqP2xvQ6", cd_format::f16, 64, 1, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{35, "0uR2vqP2iaq4", cd_format::f16, 64, 8, 8, {32, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{36, "0uR2vqP2JErX", cd_format::f16, 64, 8, 4, {64, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{37, "0uR2vqP2uQSF", cd_format::f16, 64, 8, 8, {32, 32}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{40, "0uR2vqP2JttO", cd_format::f16, 64, 4, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{41, "0uR2vqP0mEI6", cd_format::f16, 64, 1, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{66, "0uR2vqOzhgWp", cd_format::f16, 128, 8, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{67, "0uR2vqP02w0r", cd_format::f16, 128, 1, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{68, "0uR2vqP0Jmbp", cd_format::f16, 128, 8, 8, {32, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{69, "0uR2vqP0FPBh", cd_format::f16, 128, 8, 8, {64, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{70, "0uR2vqOzwHRO", cd_format::f16, 128, 8, 8, {32, 32}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{72, "0uR2vqP0UUKc", cd_format::f16, 128, 8, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{73, "0uR2vqP0MsoF", cd_format::f16, 128, 1, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{2, "0uR2vqRXBriM", cd_format::f32, 32, 8, 4, {32, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{3, "0uR2vqRWeg0S", cd_format::f32, 32, 8, 2, {64, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{4, "0uR2vqRX4Do4", cd_format::f32, 32, 4, 4, {32, 32}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{7, "0uR2vqRXE2j5", cd_format::f32, 32, 2, 4, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{8, "0uR2vqRWg2NJ", cd_format::f32, 32, 1, 4, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{33, "0uR2vqRW06SU", cd_format::f32, 64, 8, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{34, "0uR2vqRW40yN", cd_format::f32, 64, 1, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{35, "0uR2vqRVYnRY", cd_format::f32, 64, 8, 8, {32, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{36, "0uR2vqRVI2PW", cd_format::f32, 64, 8, 4, {64, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{37, "0uR2vqRW5brQ", cd_format::f32, 64, 8, 8, {32, 32}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{40, "0uR2vqRVyge9", cd_format::f32, 64, 4, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{41, "0uR2vqRVcSWy", cd_format::f32, 64, 1, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{66, "0uR2vqRU9x4x", cd_format::f32, 128, 8, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{67, "0uR2vqRV7C8b", cd_format::f32, 128, 1, 8, {16, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{68, "0uR2vqRUaqkk", cd_format::f32, 128, 8, 8, {32, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{69, "0uR2vqRUof7q", cd_format::f32, 128, 8, 8, {64, 16}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{70, "0uR2vqRUAgob", cd_format::f32, 128, 8, 8, {32, 32}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{72, "0uR2vqRUUe8r", cd_format::f32, 128, 8, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{73, "0uR2vqRUQr2U", cd_format::f32, 128, 1, 8, {16, 64}, kernel::contiguous_axis::reduction},
        gfx942_a_free_source_row{88, "0uR2vqRSxy3E", cd_format::f32, 32, 1, 4, {16, 16}, kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{414, "0uR2vqOdaJb8", cd_format::f16, 128, 8, 8, {32, 32}, kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{586, "0uR2vqOUsIOo", cd_format::f16, 128, 8, 8, {32, 32}, kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{1806, "0uR2vqNcainu", cd_format::f16, 128, 1, 8, {16, 64}, kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{87, "0uR2vqRTmYLw", cd_format::f32, 32, 8, 4, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{89, "0uR2vqRTbzvo", cd_format::f32, 32, 8, 4, {32, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{90, "0uR2vqRTs33K", cd_format::f32, 32, 8, 2, {64, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{94, "0uR2vqRSykYR", cd_format::f32, 32, 4, 4, {32, 32},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{106, "0uR2vqRTAXXD", cd_format::f32, 32, 2, 4, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{107, "0uR2vqRSrIBc", cd_format::f32, 32, 1, 4, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{256, "0uR2vqROyk2q", cd_format::f32, 64, 8, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{257, "0uR2vqROPaOj", cd_format::f32, 64, 1, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{258, "0uR2vqROoJOu", cd_format::f32, 64, 8, 8, {32, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{259, "0uR2vqRNp6tR", cd_format::f32, 64, 8, 4, {64, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{263, "0uR2vqRNEAN9", cd_format::f32, 64, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{275, "0uR2vqRNNSYu", cd_format::f32, 64, 4, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{276, "0uR2vqRNJsri", cd_format::f32, 64, 1, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{408, "0uR2vqRKp1qd", cd_format::f32, 128, 8, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{409, "0uR2vqRJqqDq", cd_format::f32, 128, 1, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{410, "0uR2vqRK7Zl6", cd_format::f32, 128, 8, 8, {32, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{411, "0uR2vqRKXpgf", cd_format::f32, 128, 8, 8, {64, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{414, "0uR2vqRKCjWV", cd_format::f32, 128, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{422, "0uR2vqRIj3XV", cd_format::f32, 128, 8, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{423, "0uR2vqRJI2u5", cd_format::f32, 128, 1, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{87, "0uR2vqOzBEev", cd_format::f16, 32, 8, 4, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{88, "0uR2vqOyUuAA", cd_format::f16, 32, 1, 4, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{89, "0uR2vqOyZyQx", cd_format::f16, 32, 8, 4, {32, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{90, "0uR2vqOyYVZT", cd_format::f16, 32, 8, 2, {64, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{94, "0uR2vqOxh7V6", cd_format::f16, 32, 4, 4, {32, 32},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{106, "0uR2vqOyMXeA", cd_format::f16, 32, 2, 4, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{107, "0uR2vqOyJsxr", cd_format::f16, 32, 1, 4, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{256, "0uR2vqOnOWwm", cd_format::f16, 64, 8, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{257, "0uR2vqOnaItY", cd_format::f16, 64, 1, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{258, "0uR2vqOo5BTC", cd_format::f16, 64, 8, 8, {32, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{259, "0uR2vqOnTgf6", cd_format::f16, 64, 8, 4, {64, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{263, "0uR2vqOntlBU", cd_format::f16, 64, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{275, "0uR2vqOmjSLa", cd_format::f16, 64, 4, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{276, "0uR2vqOmtYS3", cd_format::f16, 64, 1, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{408, "0uR2vqOe2DLO", cd_format::f16, 128, 8, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{409, "0uR2vqOeH5R8", cd_format::f16, 128, 1, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{410, "0uR2vqOebNDj", cd_format::f16, 128, 8, 8, {32, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{411, "0uR2vqOeIBmg", cd_format::f16, 128, 8, 8, {64, 16},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{422, "0uR2vqOdyB5p", cd_format::f16, 128, 8, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{423, "0uR2vqOdYGW8", cd_format::f16, 128, 1, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true},
        gfx942_a_free_source_row{674, "0uR2vqOOvtl3", cd_format::f16, 128, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{676, "0uR2vqOOUc14", cd_format::f16, 128, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{1740, "0uR2vqNdcgOx", cd_format::f16, 128, 8, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{1809, "0uR2vqNcxXCK", cd_format::f16, 64, 1, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{1810, "0uR2vqNdY57M", cd_format::f16, 64, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{1811, "0uR2vqNdDxJ9", cd_format::f16, 128, 8, 8, {16, 64},
                                 kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{1817, "0uR2vqNbQ4Fv", cd_format::f16, 64, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true, true},
        gfx942_a_free_source_row{1866, "0uR2vqNbCWOQ", cd_format::f16, 128, 8, 8, {32, 16},
                                 kernel::contiguous_axis::reduction, true, true, grouped_catalog_schedule::wgm8_stagger8},
        gfx942_a_free_source_row{1873, "0uR2vqNaxMcN", cd_format::f16, 128, 8, 8, {16, 16},
                                 kernel::contiguous_axis::reduction, true, true, grouped_catalog_schedule::wgm8_stagger8},
        gfx942_a_free_source_row{1879, "0uR2vqNaC1EC", cd_format::f16, 128, 8, 8, {32, 32},
                                 kernel::contiguous_axis::reduction, true, true, grouped_catalog_schedule::wgm8_stagger8},
        gfx942_typed_source_row{.index = 0, .uid = "0uR2vqyDO6OU", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 1, .uid = "0uR2vqyDP6i3", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 2, .uid = "0uR2vqyDb0ia", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 3, .uid = "0uR2vqyDzx6w", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 6, .uid = "0uR2vqyDTYIa", .cd = cd_format::f32,
            .depth = 32, .read_a = 2, .read_b = 4, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 26, .uid = "0uR2vqyCDYCN", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 27, .uid = "0uR2vqyCad6U", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 28, .uid = "0uR2vqyCq8Ko", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 29, .uid = "0uR2vqyBwi89", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 32, .uid = "0uR2vqyCiBoq", .cd = cd_format::f32,
            .depth = 64, .read_a = 4, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 52, .uid = "0uR2vqyAo33b", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 53, .uid = "0uR2vqyAiUHu", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 54, .uid = "0uR2vqyBWamB", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 55, .uid = "0uR2vqyB0op0", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 57, .uid = "0uR2vqyAiFI9", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 0, .uid = "0uR2vqwf8v4V", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 1, .uid = "0uR2vqwec85g", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 2, .uid = "0uR2vqwfF5vU", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 3, .uid = "0uR2vqwfNeij", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 6, .uid = "0uR2vqwfKNjH", .cd = cd_format::f16,
            .depth = 32, .read_a = 2, .read_b = 4, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 26, .uid = "0uR2vqwcx2wW", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 27, .uid = "0uR2vqwdJRpw", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 28, .uid = "0uR2vqwcvpL8", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 29, .uid = "0uR2vqwdFL0W", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 32, .uid = "0uR2vqwcfMiJ", .cd = cd_format::f16,
            .depth = 64, .read_a = 4, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 52, .uid = "0uR2vqwa5UNC", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 53, .uid = "0uR2vqwaMgf3", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 54, .uid = "0uR2vqwaS5Cy", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 55, .uid = "0uR2vqwaWpx7", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 57, .uid = "0uR2vqwa6Skd", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .a = kernel::contiguous_axis::reduction},
        gfx942_typed_source_row{.index = 69, .uid = "0uR2vqwZrtZU", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 70, .uid = "0uR2vqwZDJH8", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 71, .uid = "0uR2vqwZKZ5f", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 75, .uid = "0uR2vqwZ9GOr", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 87, .uid = "0uR2vqwYHBzW", .cd = cd_format::f16,
            .depth = 32, .read_a = 2, .read_b = 4, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 231, .uid = "0uR2vqwNMGgZ", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 232, .uid = "0uR2vqwNAyAZ", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 233, .uid = "0uR2vqwMDwH3", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 237, .uid = "0uR2vqwLVsBd", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 249, .uid = "0uR2vqwK4i5l", .cd = cd_format::f16,
            .depth = 64, .read_a = 4, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 389, .uid = "0uR2vqwADaFU", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 390, .uid = "0uR2vqwAMfTw", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 391, .uid = "0uR2vqwA7rYi", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 394, .uid = "0uR2vqw9iA7g", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 402, .uid = "0uR2vqw9TupF", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 453, .uid = "0uR2vqw54gvp", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 454, .uid = "0uR2vqw4YfQz", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 457, .uid = "0uR2vqw4uE29", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 458, .uid = "0uR2vqw545kO", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 460, .uid = "0uR2vqw4a9FX", .cd = cd_format::f16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 461, .uid = "0uR2vqw4Hv7b", .cd = cd_format::f16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 463, .uid = "0uR2vqw4ndA8", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 465, .uid = "0uR2vqw4WyOh", .cd = cd_format::f16,
            .depth = 64, .read_a = 2, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 1620, .uid = "0uR2vqutLQYS", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 1626, .uid = "0uR2vqusjet4", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 4}},
        gfx942_typed_source_row{.index = 1682, .uid = "0uR2vquqGuNx", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 4}},
        gfx942_typed_source_row{.index = 1686, .uid = "0uR2vqupcxT3", .cd = cd_format::f16,
            .depth = 64, .read_a = 2, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 1687, .uid = "0uR2vqupCAxI", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 4}},
        gfx942_typed_source_row{.index = 2398, .uid = "0uR2vquMqi4f", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 2399, .uid = "0uR2vquMwxaK", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 2401, .uid = "0uR2vquMnsr6", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 2402, .uid = "0uR2vquMuJoP", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 69, .uid = "0uR2vqyBRPRe", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 70, .uid = "0uR2vqyB2hZG", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 71, .uid = "0uR2vqyBcevo", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 75, .uid = "0uR2vqyBY0Is", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 4, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 87, .uid = "0uR2vqyAU9xo", .cd = cd_format::f32,
            .depth = 32, .read_a = 2, .read_b = 4, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 231, .uid = "0uR2vqy5Mafb", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 232, .uid = "0uR2vqy5T4pK", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 233, .uid = "0uR2vqy5HGMq", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 237, .uid = "0uR2vqy54xnJ", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 249, .uid = "0uR2vqy5PGvW", .cd = cd_format::f32,
            .depth = 64, .read_a = 4, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 389, .uid = "0uR2vqy0Ul9U", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 390, .uid = "0uR2vqy0ZGOp", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 391, .uid = "0uR2vqy1HRyS", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 394, .uid = "0uR2vqy0hSn1", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 402, .uid = "0uR2vqy15TZD", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true,
            .a = kernel::contiguous_axis::reduction, .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 2084, .uid = "0uR2vquXzjYw", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 2182, .uid = "0uR2vquTa248", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 2266, .uid = "0uR2vquS5kJg", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 9, .uid = "0uR2vqiccVku", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 10, .uid = "0uR2vqicJIJ4", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 13, .uid = "0uR2vqiagTyT", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 14, .uid = "0uR2vqiaYvue", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 16, .uid = "0uR2vqibXKSt", .cd = cd_format::bf16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 17, .uid = "0uR2vqiaWjIN", .cd = cd_format::bf16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 19, .uid = "0uR2vqib96zM", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 21, .uid = "0uR2vqibBIRT", .cd = cd_format::bf16,
            .depth = 64, .read_a = 2, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 1176, .uid = "0uR2vqhQZrxt", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 1182, .uid = "0uR2vqhP7XOK", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 4}},
        gfx942_typed_source_row{.index = 1238, .uid = "0uR2vqhMQ8lF", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 4}},
        gfx942_typed_source_row{.index = 1242, .uid = "0uR2vqhMOWG8", .cd = cd_format::bf16,
            .depth = 64, .read_a = 2, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 1243, .uid = "0uR2vqhMqZO3", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 2, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 4}},
        gfx942_typed_source_row{.index = 1954, .uid = "0uR2vqgskxuK", .cd = cd_format::bf16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 1955, .uid = "0uR2vqgsJz3J", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 1957, .uid = "0uR2vqgsF7Ps", .cd = cd_format::bf16,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 1640, .uid = "0uR2vqh4IGXE", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 1738, .uid = "0uR2vqh0ai96", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 1822, .uid = "0uR2vqgwtPZl", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::reduction, .source_swap = true, .multiple_buffer_accumulation = true,
            .schedule = grouped_catalog_schedule::wgm8, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 71, .uid = "0uR2vqcByGDB", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 72, .uid = "0uR2vqcBI0aD", .cd = cd_format::f16,
            .depth = 32, .read_a = 4, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 93, .uid = "0uR2vqcADY7D", .cd = cd_format::f16,
            .depth = 32, .read_a = 2, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 237, .uid = "0uR2vqc19y7q", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 238, .uid = "0uR2vqc1D3d8", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 1, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 239, .uid = "0uR2vqc1Sk1p", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 240, .uid = "0uR2vqc1RlzA", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 241, .uid = "0uR2vqc03ehY", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 242, .uid = "0uR2vqc00RC2", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 249, .uid = "0uR2vqc0R5qz", .cd = cd_format::f16,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 263, .uid = "0uR2vqbzJvPv", .cd = cd_format::f16,
            .depth = 64, .read_a = 4, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 391, .uid = "0uR2vqbsgTLC", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 392, .uid = "0uR2vqbsdtM5", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 393, .uid = "0uR2vqbrsIu9", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 394, .uid = "0uR2vqbsDOGv", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 395, .uid = "0uR2vqbsOt50", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 396, .uid = "0uR2vqbskhfk", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 401, .uid = "0uR2vqbrIjX2", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 409, .uid = "0uR2vqbrTf8H", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 71, .uid = "0uR2vqd6rQ47", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 2, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 72, .uid = "0uR2vqd6Libg", .cd = cd_format::f32,
            .depth = 32, .read_a = 4, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 93, .uid = "0uR2vqd6HhA1", .cd = cd_format::f32,
            .depth = 32, .read_a = 2, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 237, .uid = "0uR2vqd0jOFb", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 238, .uid = "0uR2vqd19eN4", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 1, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 239, .uid = "0uR2vqd0trm2", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 240, .uid = "0uR2vqd0wlQO", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 241, .uid = "0uR2vqd0NaoH", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 4, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 242, .uid = "0uR2vqd0GVRo", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 249, .uid = "0uR2vqd0Rtwx", .cd = cd_format::f32,
            .depth = 64, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 263, .uid = "0uR2vqd0vzmd", .cd = cd_format::f32,
            .depth = 64, .read_a = 4, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 391, .uid = "0uR2vqcxqHGZ", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 392, .uid = "0uR2vqcxdDdR", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {16, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 393, .uid = "0uR2vqcx5OR1", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 394, .uid = "0uR2vqcwx5fh", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 395, .uid = "0uR2vqcwGrbK", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 396, .uid = "0uR2vqcwdzOM", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 401, .uid = "0uR2vqcw0ZHD", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 409, .uid = "0uR2vqcwWplj", .cd = cd_format::f32,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {16, 64},
            .b = kernel::contiguous_axis::free, .source_swap = true, .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{false, 0, 0}},
        gfx942_typed_source_row{.index = 451, .uid = "0uR2vqbp6lvj", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 452, .uid = "0uR2vqbpDuEQ", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 455, .uid = "0uR2vqboUsOv", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 456, .uid = "0uR2vqbof2av", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 459, .uid = "0uR2vqbnJpoF", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 464, .uid = "0uR2vqbntnsQ", .cd = cd_format::f16,
            .depth = 64, .read_a = 2, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 473, .uid = "0uR2vqbnTEG1", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 474, .uid = "0uR2vqbo44co", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 477, .uid = "0uR2vqbmkdqu", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 478, .uid = "0uR2vqbm6mRw", .cd = cd_format::f16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 482, .uid = "0uR2vqbmWUBN", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 749, .uid = "0uR2vqbZRe9r", .cd = cd_format::f16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 750, .uid = "0uR2vqbYVDeR", .cd = cd_format::f16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 7, .uid = "0uR2vqVaSzjU", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 8, .uid = "0uR2vqVbL8nW", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 11, .uid = "0uR2vqVbOoJN", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 12, .uid = "0uR2vqVaqQ04", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 15, .uid = "0uR2vqVaKjN8", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 20, .uid = "0uR2vqVaNzbJ", .cd = cd_format::bf16,
            .depth = 64, .read_a = 2, .read_b = 1, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 29, .uid = "0uR2vqVZJm1c", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 30, .uid = "0uR2vqVZFbe6", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 33, .uid = "0uR2vqVaCcRx", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 34, .uid = "0uR2vqVa4CCQ", .cd = cd_format::bf16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 38, .uid = "0uR2vqVZXSOL", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {64, 16},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 4, 0}},
        gfx942_typed_source_row{.index = 305, .uid = "0uR2vqVKxPA6", .cd = cd_format::bf16,
            .depth = 128, .read_a = 8, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
        gfx942_typed_source_row{.index = 306, .uid = "0uR2vqVKUMJP", .cd = cd_format::bf16,
            .depth = 128, .read_a = 2, .read_b = 8, .macro_tile = {32, 32},
            .b = kernel::contiguous_axis::free, .source_swap = true, .multiple_buffer_accumulation = true,
            .a = kernel::contiguous_axis::reduction,
            .native_alias = gfx942_k1_native_alias{true, 0, 0}},
    };
    return match_row(rows);
}

catalog_request map_gfx1250_equality_solution(const k0_yaml_library& library, const k0_yaml_fields& selected,
                                                const gfx1250_equality_route& route) {
    const auto& source = route.solution;
    const auto expected_index = std::to_string(source.index);
    if (!std::ranges::equal(library.index_order, std::array{2, 3, 0, 1}))
        throw std::runtime_error("gfx1250 StaticGrid YAML requires Equality IndexOrder [2, 3, 0, 1]");
    if (selected.index != source.index || selected.uid != source.uid)
        throw std::runtime_error("gfx1250 StaticGrid Grid" +
            std::to_string(route.profile.request.options->static_stream_k.workgroups) +
            " requires Equality solution " + expected_index + " and UID " + std::string(source.uid));

    std::array<std::string, 4> exact_fields;
    std::ranges::transform(source.exact_problem, exact_fields.begin(), [](unsigned value) {
        return std::to_string(value);
    });
    const auto matches = [&](const equality_record& record) {
        return record.size() == 2 && std::ranges::equal(record[0], exact_fields);
    };
    const auto row = std::ranges::find_if(library.exact_logic, matches);
    if (row == library.exact_logic.end() || std::ranges::count_if(library.exact_logic, matches) != 1 ||
        (*row)[1].size() != 2 || (*row)[1][0] != expected_index)
        throw std::runtime_error("gfx1250 Equality must map the exact problem uniquely to row " + expected_index);
    return {std::string(route.profile.name), route.profile.request};
}

struct gfx90a_grouped_source_contract {
    int read_width_a, read_width_b, m_multiple;
    std::optional<int> store_width;
    int non_temporal;
    bool source_swap;
};

gfx90a_grouped_source_contract default_gfx90a_grouped_contract(const kernel::configuration& config) {
    const bool deep = config.depth_u == 128;
    const bool compact = config.epilogue == kernel::epilogue_fields::alpha_beta;
    const int read_width = config.mfma[0] == 32 ? 1 : static_cast<int>(config.depth_u / 16);
    const auto store_width = deep || config.wave_fragments.size() > 1
        ? std::optional{deep && compact ? 4 : 1} : std::nullopt;
    return {read_width, read_width, deep ? 8 : 1, store_width, deep ? 3 : 0, !(deep && compact)};
}

struct gfx90a_grouped_source_row {
    unsigned index;
    std::string_view uid;
    unsigned configuration;
    std::optional<gfx90a_grouped_source_contract> source_contract = std::nullopt;
};

const gfx90a_grouped_source_row* find_gfx90a_fixed_grouped_row(const k0_yaml_library& library,
                                                              const k0_yaml_fields& selected) {
    if (library.target->processor != kernel::target::gfx90a || library.library_type != "GridBased" || selected.uid.empty())
        return nullptr;
    using source_row = gfx90a_grouped_source_row;
    constexpr gfx90a_grouped_source_contract unrestricted_m{
        .read_width_a = 8, .read_width_b = 8, .m_multiple = 1,
        .store_width = 1, .non_temporal = 0, .source_swap = true};
    constexpr gfx90a_grouped_source_contract m_multiple_of_eight{
        .read_width_a = 8, .read_width_b = 8, .m_multiple = 8,
        .store_width = 4, .non_temporal = 3, .source_swap = false};
    static constexpr source_row rows[]{
        source_row{13, "0uTnqGlsyiwe", 80},
        source_row{138, "0uTnqGlvdeKF", 81},
        source_row{13, "0uTnqGnIVAy8", 76},
        source_row{138, "0uTnqGnKS5H3", 77},
        source_row{13, "0uTnqGnPWMkH", 82},
        source_row{138, "0uTnqGnSJUGX", 83},
        source_row{13, "0uTnqGonbbFG", 78},
        source_row{138, "0uTnqGoqUaoC", 79},
        source_row{12, "0uTnqGaUp2AP", 96},
        source_row{95, "0uTnqGaWBBXf", 97},
        source_row{12, "0uTnqGbpRTtT", 92},
        source_row{95, "0uTnqGbsSyIr", 93},
        source_row{12, "0uTnqGbuu3Bl", 98},
        source_row{95, "0uTnqGbxFc3y", 99},
        source_row{12, "0uTnqGdGwr6U", 94},
        source_row{95, "0uTnqGdH3XAx", 95},
        source_row{11, "0uTnqGg7Sz7E", 88},
        source_row{93, "0uTnqGg9isuN", 89},
        source_row{11, "0uTnqGhTXUXI", 84},
        source_row{93, "0uTnqGhVI0tb", 85},
        source_row{11, "0uTnqGhYuax3", 90},
        source_row{93, "0uTnqGhawaYh", 91},
        source_row{11, "0uTnqGitlXGM", 86},
        source_row{93, "0uTnqGiw3Pgh", 87},
        source_row{0, "0uTnqGkWnKxx", 104},
        source_row{0, "0uTnqGkXUjiu", 102},
        source_row{0, "0uTnqGkWxYyG", 105},
        source_row{0, "0uTnqGkYsT9T", 103},
        source_row{236, "0uTnqGlxIVJ5", 100},
        source_row{236, "0uTnqGnTfKr3", 101},
        source_row{236, "0uTnqGnNTUu6", 106},
        source_row{236, "0uTnqGosWf8g", 107},
        source_row{0, "0uTnqGlsplrY", 110},
        source_row{123, "0uTnqGlvyGfn", 114},
        source_row{0, "0uTnqGnHmuur", 108},
        source_row{123, "0uTnqGnL8KbM", 112},
        source_row{0, "0uTnqGnPPa5K", 111},
        source_row{123, "0uTnqGnRZigP", 115},
        source_row{0, "0uTnqGonqgvD", 109},
        source_row{123, "0uTnqGopdZaG", 113},
        source_row{45, "0uTnqGlu6UIc", 118},
        source_row{170, "0uTnqGlwOAOP", 122},
        source_row{45, "0uTnqGnIxDvv", 116},
        source_row{170, "0uTnqGnLjDXw", 120},
        source_row{45, "0uTnqGnPJtNG", 119},
        source_row{170, "0uTnqGnTEW98", 123},
        source_row{45, "0uTnqGop9vgP", 117},
        source_row{170, "0uTnqGorkzTb", 121},
        source_row{88, "0uTnqGg9SNAg", 125, unrestricted_m},
        source_row{176, "0uTnqGgAd5DT", 125, m_multiple_of_eight},
        source_row{88, "0uTnqGhUWjC9", 124, unrestricted_m},
        source_row{176, "0uTnqGhX6Ifi", 124, m_multiple_of_eight},
        source_row{88, "0uTnqGhaa2V4", 127, unrestricted_m},
        source_row{176, "0uTnqGhcySUF", 127, m_multiple_of_eight},
        source_row{88, "0uTnqGiumASw", 126, unrestricted_m},
        source_row{176, "0uTnqGixPoPk", 126, m_multiple_of_eight},
    };
    const auto row = std::ranges::find_if(rows, [&](const auto& entry) {
        return entry.index == selected.index && entry.uid == selected.uid;
    });
    return row == std::ranges::end(rows) ? nullptr : row;
}

catalog_request map_solution(const k0_yaml_library& library, const k0_yaml_fields& selected, catalog_mode mode) {
    if (const auto& requests = library.pinned_gridbased_grouped) {
        const auto* profile = requests->at(selected.index);
        if (!profile)
            throw std::runtime_error("gfx1250 grouped GridBased source row is outside the verified set");
        return {std::string(profile->name), profile->request};
    }
    if (const auto* route = gfx1250_equality_route_for(mode))
        return map_gfx1250_equality_solution(library, selected, *route);
    if (stream_k_catalog(mode))
        return map_stream_k_solution(library, selected, mode);
    const bool grouped = mode == catalog_mode::grouped;
    const bool narrow_split = split_workspace_catalog(mode);
    const bool four_planes = mode == catalog_mode::narrow_split_workspace_four;
    const auto required_splits = four_planes ? 4 : narrow_split ? 2 : 1;
    const std::string name = grouped ? "K1" : "K0";
    const bool gfx90a_grouped = grouped && library.target->processor == kernel::target::gfx90a;
    const auto* gfx90a_row = gfx90a_grouped ? find_gfx90a_fixed_grouped_row(library, selected) : nullptr;
    const auto* gfx90a_fixed_grouped = gfx90a_row ? k1_gfx90a_grouped_request(gfx90a_row->configuration) : nullptr;
    const bool gfx942_bbs_anchor = grouped && library.target->processor == kernel::target::gfx942 &&
        library.library_type == "FreeSize" && selected.index == 1958 && selected.uid == "0uR2vqgsDkaF";
    const auto* gfx942_typed = grouped ? find_gfx942_typed_row(library, selected) : nullptr;
    const bool gfx942_grouped_bbs = gfx942_bbs_anchor || (gfx942_typed && gfx942_typed->cd == kernel::cd_format::bf16);
    const auto* fixed_gfx942_request = gfx942_typed ? gfx942_typed->fixed_request : nullptr;
    const auto* fixed_grouped = fixed_gfx942_request ? fixed_gfx942_request : gfx90a_fixed_grouped;
    const auto* fixed_geometry = fixed_grouped ? &*fixed_grouped->request.options : nullptr;
    const bool gfx942_kn_alias = gfx942_typed && gfx942_typed->a == kernel::contiguous_axis::reduction &&
        gfx942_typed->b == kernel::contiguous_axis::free;
    const auto typed_name = gfx942_kn_alias ? "gfx942 K/N" :
        gfx942_typed && gfx942_typed->a == kernel::contiguous_axis::reduction
            ? "gfx942 K/K" : "gfx942 K1 with A contiguous along M";
    const auto* gfx90a_geometry = gfx90a_fixed_grouped ? &*gfx90a_fixed_grouped->request.options : nullptr;
    const auto gfx90a_contract = gfx90a_geometry
        ? std::optional{gfx90a_row->source_contract.value_or(default_gfx90a_grouped_contract(*gfx90a_geometry))}
        : std::nullopt;
    const auto variant = gfx90a_geometry ? grouped_catalog_variant::gfx90a_fixed :
        gfx942_grouped_bbs ? grouped_catalog_variant::gfx942_bbs :
        gfx942_typed ? grouped_catalog_variant::gfx942_typed : grouped_catalog_variant::existing;
    if (grouped && !gfx90a_grouped && library.target->processor != kernel::target::gfx942)
        throw std::runtime_error("K1 catalog ArchitectureName must be gfx90a or gfx942");
    const auto& isa = selected.isa ? selected.isa : library.defaults.isa;
    if (grouped && !isa)
        throw std::runtime_error("K1 catalog requires ISA");
    const bool gfx942_narrow_split = narrow_split && library.target->processor == kernel::target::gfx942;
    if (narrow_split &&
        ((!gfx942_narrow_split && (four_planes || library.target->processor != kernel::target::gfx90a)) || !isa))
        throw std::runtime_error("K0 narrow split workspace requires a native gfx90a or gfx942 catalog with ISA");
    if (isa && !std::ranges::equal(*isa, library.target->isa))
        throw std::runtime_error(name + " Solution ISA does not match ArchitectureName " + library.architecture);
    if (selected.stream_k.value_or(library.defaults.stream_k.value_or(0)) != 0)
        throw std::runtime_error(name + " catalog entries require StreamK: 0");
    const auto& matrix = selected.matrix_instruction ? selected.matrix_instruction : library.defaults.matrix_instruction;
    const bool gfx90a_mfma32 = mode == catalog_mode::ordinary && library.target->processor == kernel::target::gfx90a &&
        matrix && std::ranges::equal(*matrix, std::array{32, 32, 8, 1});
    const bool gfx942_hhs_depth128 = mode == catalog_mode::ordinary &&
        library.target->processor == kernel::target::gfx942 && is_gfx942_hhs_depth128_shape(selected, library.defaults);
    std::optional<problem_contract> contract;
    const std::optional<k0_yaml_problem>* const declarations[]{
        &library.problem, &library.defaults.problem, &selected.problem
    };
    for (const auto* problem : declarations) {
        if (!*problem) continue;
        const auto expected_axes = gfx90a_geometry ? gfx90a_geometry->operands :
            gfx942_typed ? kernel::operand_layout{gfx942_typed->a, gfx942_typed->b}
            : gfx942_bbs_anchor ? kernel::operand_layout{kernel::contiguous_axis::reduction, kernel::contiguous_axis::reduction}
                                : kernel::operand_layout{};
        auto checked = verify_problem(**problem, grouped, library.target->processor, variant, expected_axes);
        if (gfx90a_mfma32)
            require_gfx90a_mfma32_problem(**problem, checked);
        if (four_planes && gfx942_narrow_split && checked.ab == kernel::ab_format::bf16)
            checked.epilogue = gfx942_bbs_epilogue(**problem, checked);
        else if (gfx942_hhs_depth128 || gfx942_narrow_split)
            checked.epilogue = gfx942_hhs_epilogue(**problem, checked, gfx942_narrow_split);
        if (contract && *contract != checked)
            throw std::runtime_error("Conflicting " + name + " ProblemType operand layout or numeric formats");
        contract = checked;
    }
    const auto global_split = selected.global_split.value_or(library.defaults.global_split.value_or(0));
    if (grouped && !contract)
        throw std::runtime_error("K1 catalog requires ProblemType");
    if (grouped && global_split != 1)
        throw std::runtime_error("K1 catalog entries require GlobalSplitU: 1");
    const bool bbs_four = four_planes && contract && contract->ab == kernel::ab_format::bf16;
    const bool round_robin = four_planes && !bbs_four;
    if (narrow_split) {
        if (!contract || global_split != required_splits)
            throw std::runtime_error("K0 narrow split workspace requires ProblemType and GlobalSplitU: " +
                                     std::to_string(required_splits));
        require_narrow_split_schedule(selected, library.defaults, four_planes, round_robin);
    } else if (!grouped && contract && contract->cd != kernel::cd_format::f32 && global_split != 1) {
        throw std::runtime_error("K0 FP16 or BF16 C/D catalog entries require GlobalSplitU: 1");
    }
    const bool compact_grouped = grouped && contract->epilogue == kernel::epilogue_fields::alpha_beta;
    const bool gfx942_compact = compact_grouped && library.target->processor == kernel::target::gfx942;
    const auto depth = selected.depth_u.value_or(library.defaults.depth_u.value_or(0));
    const auto tile_m = selected.tile_m.value_or(library.defaults.tile_m.value_or(0));
    const auto tile_n = selected.tile_n.value_or(library.defaults.tile_n.value_or(0));
    if (gfx90a_geometry) {
        const auto& expected = *gfx90a_geometry;
        const auto& defaults = library.defaults;
        const auto& native = *gfx90a_contract;
        if (!std::cmp_equal(tile_m, expected.macro_tile[0]) || !std::cmp_equal(tile_n, expected.macro_tile[1]) ||
            !std::cmp_equal(depth, expected.depth_u) ||
            contract->operands != expected.operands || contract->cd != expected.cd ||
            contract->epilogue != expected.epilogue ||
            required_geometry(selected.global_read_width_a, defaults.global_read_width_a,
                              "GlobalReadVectorWidthA", name) != native.read_width_a ||
            required_geometry(selected.global_read_width_b, defaults.global_read_width_b,
                              "GlobalReadVectorWidthB", name) != native.read_width_b ||
            required_geometry(selected.global_write_width, defaults.global_write_width,
                              "GlobalWriteVectorWidth", name) != 1 ||
            (native.store_width && required_geometry(selected.store_width, defaults.store_width,
                                                      "StoreVectorWidth", name) != *native.store_width) ||
            selected.mi_arch_vgpr.value_or(defaults.mi_arch_vgpr.value_or(false)) ||
            selected.non_temporal_a.value_or(defaults.non_temporal_a.value_or(0)) != native.non_temporal ||
            selected.non_temporal_b.value_or(defaults.non_temporal_b.value_or(0)) != native.non_temporal ||
            selected.activation_func_call.value_or(defaults.activation_func_call.value_or(false)) == compact_grouped)
            throw std::runtime_error("gfx90a K1 requires the verified source geometry, packet, read widths and tuning fields");
    }
    const bool rectangular = is_k1_gfx942_rectangular_tile(
        {static_cast<unsigned>(tile_m), static_cast<unsigned>(tile_n)});
    if (gfx942_bbs_anchor && (tile_m != 32 || tile_n != 16 || depth != 128 || compact_grouped))
        throw std::runtime_error("gfx942 BBS K1 source row requires 32x16 DepthU128 and the full v3 packet");
    if (gfx942_bbs_anchor &&
        (required_geometry(selected.global_read_width_a, library.defaults.global_read_width_a,
                           "GlobalReadVectorWidthA", name) != 8 ||
         required_geometry(selected.global_read_width_b, library.defaults.global_read_width_b,
                           "GlobalReadVectorWidthB", name) != 8))
        throw std::runtime_error("gfx942 BBS K1 source row requires A/B read widths 8/8");
    if (gfx942_typed && (std::array{tile_m, tile_n} != gfx942_typed->macro_tile ||
        depth != gfx942_typed->depth || compact_grouped || contract->cd != gfx942_typed->cd))
        throw std::runtime_error(std::string(typed_name) + " requires the source row's tile, DepthU and full typed packet");
    if (gfx942_typed &&
        (required_geometry(selected.global_read_width_a, library.defaults.global_read_width_a,
                           "GlobalReadVectorWidthA", name) != gfx942_typed->read_a ||
         required_geometry(selected.global_read_width_b, library.defaults.global_read_width_b,
                           "GlobalReadVectorWidthB", name) != gfx942_typed->read_b ||
         required_geometry(selected.global_write_width, library.defaults.global_write_width,
                           "GlobalWriteVectorWidth", name) != 1))
        throw std::runtime_error(std::string(typed_name) + " requires the source row's A/B read widths and scalar output");
    if (gfx942_typed && library.library_type == "GridBased" &&
        required_geometry(selected.store_width, library.defaults.store_width, "StoreVectorWidth", name) != 4)
        throw std::runtime_error("gfx942 GridBased K/K aliases require source StoreVectorWidth: 4");
    const auto source_stores = gfx942_typed ? gfx942_typed->source_store_policy : std::nullopt;
    if (fixed_gfx942_request || source_stores) {
        const int width = source_stores ? source_stores->width : 1;
        if (required_geometry(selected.store_width, library.defaults.store_width, "StoreVectorWidth", name) != width)
            throw std::runtime_error(std::string(fixed_gfx942_request
                ? "Fixed gfx942 K1 profiles require source StoreVectorWidth: "
                : "gfx942 K1 source alias requires StoreVectorWidth: ") + std::to_string(width));
        if (source_stores && required_geometry(selected.store_remap_width, library.defaults.store_remap_width,
                                               "StoreRemapVectorWidth", name) != source_stores->remap_width)
            throw std::runtime_error(fixed_gfx942_request
                ? "Fixed gfx942 K1 profile requires the verified source store remap width"
                : "gfx942 K1 source alias requires the verified store remap width");
    }
    if (gfx942_typed && gfx942_typed->source_single_lds_buffer &&
        required_geometry(selected.single_lds_buffer, library.defaults.single_lds_buffer, "1LDSBuffer", name) !=
            *gfx942_typed->source_single_lds_buffer)
        throw std::runtime_error("gfx942 K1 requires the verified source 1LDSBuffer setting");
    if (gfx942_typed && gfx942_typed->native_alias) {
        const auto& expected = *gfx942_typed->native_alias;
        const auto& defaults = library.defaults;
        const bool a_free_b_free = gfx942_typed->a == kernel::contiguous_axis::free &&
                                  gfx942_typed->b == kernel::contiguous_axis::free;
        if (selected.mi_arch_vgpr.value_or(defaults.mi_arch_vgpr.value_or(false)) != expected.mi_arch_vgpr ||
            selected.non_temporal_a.value_or(defaults.non_temporal_a.value_or(0)) != expected.non_temporal_a ||
            selected.non_temporal_b.value_or(defaults.non_temporal_b.value_or(0)) != expected.non_temporal_b ||
            !selected.activation_fused.value_or(defaults.activation_fused.value_or(false)) ||
            !selected.activation_func_call.value_or(defaults.activation_func_call.value_or(false)))
            throw std::runtime_error(gfx942_kn_alias
                ? "gfx942 K/N alias requires the native register, non-temporal and activation settings"
                : a_free_b_free ? "gfx942 M/N alias requires the native register, non-temporal and activation settings"
                                : "gfx942 K/K alias requires the native register, non-temporal and activation settings");
    }
    const bool gfx942_full_typed = grouped && library.target->processor == kernel::target::gfx942 &&
        !gfx942_compact && (gfx942_typed || depth == 64 || depth == 128 || rectangular);
    if (gfx942_full_typed) {
        for (const auto* declaration : declarations) {
            if (!*declaration) continue;
            const auto& problem = **declaration;
            if (!problem.universal_args.value_or(true) || !problem.use_beta ||
                !problem.high_precision_accumulation || problem.stochastic_rounding ||
                problem.bias_mode != 1 ||
                !std::ranges::equal(problem.bias_types, std::array{0u, gfx942_grouped_bbs ? 7u : 4u}) ||
                problem.bias_source != "D" || problem.beta_only_bias != (contract->cd == kernel::cd_format::f32) ||
                problem.scale_alpha_vector != 1 || !problem.activation || problem.activation_type != "hipblaslt_all" ||
                problem.activation_compute_type != 0 || problem.activation_no_guard)
                throw std::runtime_error("gfx942 full K1 deep prefetch requires the verified v3 bias, scale and activation epilogue");
        }
    }
    const auto grouped_profile = gfx942_typed ? grouped_catalog_profile::gfx942_typed :
        gfx942_full_typed ? grouped_catalog_profile::gfx942_full_typed :
        gfx942_compact ? grouped_catalog_profile::gfx942_compact : grouped_catalog_profile::gfx90a;
    const auto grouped_schedule = gfx942_typed ? gfx942_typed->schedule : grouped_catalog_schedule::ordinary;
    if (gfx90a_grouped || gfx942_compact || gfx942_full_typed)
        require_grouped_catalog_geometry(selected, library.defaults, grouped_profile, grouped_schedule, fixed_geometry,
                                         gfx90a_contract ? gfx90a_contract->m_multiple : 1,
                                         library.library_type == "GridBased");
    const bool gfx90a_grouped_hhs = gfx90a_grouped && contract->cd == kernel::cd_format::f16;
    const bool gfx90a_grouped_a_free = gfx90a_grouped &&
        contract->operands.a == kernel::contiguous_axis::free;
    if ((gfx90a_grouped_a_free || compact_grouped) &&
        required_geometry(selected.global_write_width, library.defaults.global_write_width,
                          "GlobalWriteVectorWidth", "K1") != 1)
        throw std::runtime_error("Compact K1 or A contiguous along M requires scalar output stores");
    const bool compact_source_swap = gfx942_compact && gfx942_compact_source_swap(
        library, selected, contract->cd, {tile_m, tile_n}, depth);
    if (gfx942_compact || gfx942_full_typed || (gfx90a_grouped &&
        (gfx90a_fixed_grouped || gfx90a_grouped_hhs || gfx90a_grouped_a_free || compact_grouped ||
         selected.depth_u.value_or(library.defaults.depth_u.value_or(0)) == 64)))
        require_grouped_catalog_source(library, selected, grouped_profile,
            gfx942_grouped_bbs || (gfx942_typed && gfx942_typed->multiple_buffer_accumulation),
            gfx90a_grouped ? !gfx90a_contract || gfx90a_contract->source_swap
                           : compact_source_swap || (gfx942_typed && gfx942_typed->source_swap), grouped_schedule);
    const bool preshuffled_a = contract && contract->operands.preshuffled();
    if (preshuffled_a &&
        (library.target->processor != kernel::target::gfx942 || !isa || global_split != 1 ||
         required_geometry(selected.stream_k, library.defaults.stream_k, "StreamK", name) != 0 ||
         required_geometry(selected.local_split, library.defaults.local_split, "LocalSplitU", name) != 1 ||
         !(selected.wave_tile || library.defaults.wave_tile) ||
         !(selected.wave_group || library.defaults.wave_group) ||
         !(selected.threads || library.defaults.threads)))
        throw std::runtime_error("SwizzleTensorA requires native gfx942, explicit wave geometry, GSU 1 and StreamK 0");
    if (preshuffled_a) {
        const auto& defaults = library.defaults;
        if (required_geometry(selected.mapping, defaults.mapping, "WorkGroupMapping", name) != 6 ||
            required_geometry(selected.mapping_xcc, defaults.mapping_xcc, "WorkGroupMappingXCC", name) != 8 ||
            required_geometry(selected.mapping_group, defaults.mapping_group, "WorkGroupMappingXCCGroup", name) != -1 ||
            !std::ranges::equal(required_geometry(selected.packed_c0, defaults.packed_c0, "PackedC0IndicesX", name),
                                std::array{0}) ||
            !std::ranges::equal(required_geometry(selected.packed_c1, defaults.packed_c1, "PackedC1IndicesX", name),
                                std::array{1}))
            throw std::runtime_error("SwizzleTensorA requires WorkGroupMapping=6, WorkGroupMappingXCC=8, "
                                     "WorkGroupMappingXCCGroup=-1 and C axes [0] and [1]");
    }
    std::optional<named_request> fp8;
    if (contract && contract->operands.mixed_fp8()) {
        if (mode != catalog_mode::ordinary)
            throw std::runtime_error("Mixed FP8 requires ordinary K0 catalog intake");
        fp8 = select_fp8_request(*contract, required_geometry(selected.tile_m, library.defaults.tile_m, "MacroTile0", name));
        require_fp8_source(library, selected, global_split, *fp8->second->options, contract->fp8_user_args);
    }
    std::optional<kernel::request> gfx90a_request;
    if (gfx90a_mfma32) {
        if (!contract)
            throw std::runtime_error("gfx90a MFMA 32x32x8 requires ProblemType");
        gfx90a_request = gfx90a_mfma32_source(library, selected, contract->cd);
    }
    if (gfx942_hhs_depth128 || gfx942_narrow_split) {
        if (!contract)
            throw std::runtime_error("gfx942 HHS requires ProblemType");
        require_gfx942_narrow_source(library, selected, required_splits, bbs_four);
        if (four_planes) {
            const bool compact = contract->epilogue == kernel::epilogue_fields::alpha_beta;
            const auto [index, uid] = bbs_four ? std::pair{32u, "0uR2vpfNfhVx"}
                : compact ? std::pair{95u, "0uR2vpl0tAqV"} : std::pair{303u, "0uR2vpka1qgE"};
            if (selected.index != index || selected.uid != uid)
                throw std::runtime_error("gfx942 four-plane workspace requires the verified source row and UID");
            const auto& defaults = library.defaults;
            if (required_geometry(selected.store_width, defaults.store_width, "StoreVectorWidth", name) != 4 ||
                required_geometry(selected.vector_width_a, defaults.vector_width_a, "VectorWidthA", name) != 4 ||
                required_geometry(selected.vector_width_b, defaults.vector_width_b, "VectorWidthB", name) != 4 ||
                selected.non_temporal_a.value_or(defaults.non_temporal_a.value_or(0)) != 0 ||
                selected.non_temporal_b.value_or(defaults.non_temporal_b.value_or(0)) != 0)
                throw std::runtime_error("gfx942 four-plane workspace requires the verified source vector widths");
        }
    }
    auto mapped = select_geometry(selected, library.defaults, grouped, preshuffled_a, fp8,
                                  library.target->processor, gfx90a_request, gfx942_compact || gfx942_full_typed,
                                  fixed_grouped);
    if (gfx942_grouped_bbs && !fixed_gfx942_request) {
        const auto tile = mapped.request.options->macro_tile;
        const auto profile = std::ranges::find_if(k1_gfx942_bbs_requests, [&](const auto& entry) {
            return entry.request.options->macro_tile == tile &&
                entry.request.options->depth_u == static_cast<unsigned>(depth) &&
                entry.request.options->operands == contract->operands;
        });
        if (profile == k1_gfx942_bbs_requests.end())
            throw std::runtime_error("No typed gfx942 BBS configuration matches the selected tile and DepthU");
        mapped = {std::string(profile->name), profile->request};
    } else if (gfx942_typed && !fixed_gfx942_request && !gfx942_kn_alias) {
        const auto tile = mapped.request.options->macro_tile;
        const auto profile = std::ranges::find_if(k1_gfx942_typed_requests, [&](const auto& entry) {
            return entry.request.options->macro_tile == tile && entry.request.options->cd == contract->cd &&
                entry.request.options->operands == contract->operands;
        });
        if (profile == k1_gfx942_typed_requests.end())
            throw std::runtime_error(gfx942_typed->a == kernel::contiguous_axis::free
                ? "No gfx942 K1 request with A contiguous along M matches the selected tile, C/D type and B layout"
                : "No typed gfx942 K/K request matches the selected tile and C/D type");
        mapped = {std::string(profile->name), profile->request};
        mapped.request.options->depth_u = static_cast<unsigned>(gfx942_typed->depth);
    } else if (gfx942_compact) {
        const auto tile = mapped.request.options->macro_tile;
        const auto depth = mapped.request.options->depth_u;
        const auto profile = std::ranges::find_if(k1_gfx942_compact_requests, [&](const auto& entry) {
            return entry.request.options->macro_tile == tile && entry.request.options->cd == contract->cd;
        });
        if (profile == k1_gfx942_compact_requests.end())
            throw std::runtime_error("No gfx942 compact K1 request matches the selected tile and C/D type");
        mapped = {std::string(profile->name), profile->request};
        mapped.request.options->depth_u = depth;
    } else if (compact_grouped && !gfx90a_fixed_grouped) {
        const auto depth = mapped.request.options->depth_u;
        mapped = contract->cd == kernel::cd_format::f16
            ? catalog_request{"k1-32x32-mfma16-hhs-compact", k1_gfx90a_hhs_compact_request}
            : catalog_request{"k1-32x32-mfma16-compact", k1_gfx90a_hss_compact_request};
        mapped.request.options->depth_u = depth;
    } else if (gfx90a_grouped_hhs && !gfx90a_fixed_grouped) {
        const auto depth = mapped.request.options->depth_u;
        mapped = {"k1-32x32-mfma16-hhs", k1_gfx90a_hhs_request};
        mapped.request.options->depth_u = depth;
    }
    mapped.request.processor = library.target->processor;
    if (contract) {
        mapped.request.options->operands = contract->operands;
        mapped.request.options->ab = contract->ab;
        mapped.request.options->cd = contract->cd;
    }
    if (gfx942_full_typed && !gfx942_grouped_bbs)
        mapped.request.options->launch_layout = k1_full_launch_layout(contract->cd);
    if (narrow_split) {
        auto& config = *mapped.request.options;
        config.narrow_split_workspace = kernel::split_workspace_layout{
            four_planes ? kernel::split_workspace_planes::four : kernel::split_workspace_planes::two,
            round_robin ? kernel::split_workgroup_order::round_robin : kernel::split_workgroup_order::interleaved};
        config.epilogue = contract->epilogue;
        config.launch_layout = config.epilogue == kernel::epilogue_fields::alpha_beta
            ? k0_compact_split_layout(config.ab) : k0_narrow_split_layout(config.ab);
    }
    return mapped;
}

void count(llvm::json::Object& counts, llvm::StringRef key) {
    const auto previous = counts.getInteger(key).value_or(0);
    counts[key.str()] = previous + 1;
}

k0_yaml_launch_abi required_catalog_abi(const kernel::request& request) {
    const auto& config = *request.options;
    if (request.processor == kernel::target::gfx1250 && config.static_stream_k.compact_batch_strides)
        return k0_yaml_launch_abi::v3_216;
    if (request.processor == kernel::target::gfx942 && request.id == kernel::configuration_id::k0 &&
        is_gfx942_hhs_depth128_solution(request.solution_index))
        return k0_yaml_launch_abi::v3_176;
    if (config.narrow_split_workspace && config.epilogue == kernel::epilogue_fields::alpha_beta)
        return k0_yaml_launch_abi::v3_136;
    if (config.narrow_split_workspace && config.narrow_split_workspace->planes == kernel::split_workspace_planes::four)
        return k0_yaml_launch_abi::v3_176;
    if (config.operands.mixed_fp8())
        return config.epilogue == kernel::epilogue_fields::scalar_ab
            ? k0_yaml_launch_abi::v3_192 : k0_yaml_launch_abi::v3_136;
    if (request.id == kernel::configuration_id::k0 && config.mfma == std::array{32u, 32u, 8u} &&
        config.epilogue == kernel::epilogue_fields::alpha_beta)
        return k0_yaml_launch_abi::v3_136;
    return k0_yaml_launch_abi::ordinary;
}

kernel::request load_catalog_request(const char* path, unsigned solution_index, catalog_mode mode,
                                     k0_yaml_launch_abi abi = k0_yaml_launch_abi::ordinary) {
    unsigned warnings = 0;
    const auto library = read_catalog(path, warnings, mode);
    const auto has_index = [solution_index](const k0_yaml_fields& fields) {
        return fields.index == solution_index;
    };
    if (std::ranges::count_if(library.solutions, has_index) != 1)
        throw std::runtime_error("Solution YAML must contain exactly one solution with index " +
                                 std::to_string(solution_index));
    const auto request = map_solution(library, *std::ranges::find_if(library.solutions, has_index), mode).request;
    const auto required_abi = required_catalog_abi(request);
    if (abi != required_abi) {
        if (required_abi == k0_yaml_launch_abi::ordinary)
            throw std::runtime_error("The explicit launch ABI option requires a verified launch schema for that catalog row");
        throw std::runtime_error("This catalog row requires --launch-abi " +
                                 std::string(k0_yaml_abi_name(required_abi)));
    }
    if (warnings)
        llvm::errs() << (mode == catalog_mode::grouped ? "K1" : "K0") << " catalog reader skipped "
                  << warnings << " YAML keys\n";
    return request;
}

std::string inspect_catalog(const char* path, catalog_mode mode) {
    const bool grouped = mode == catalog_mode::grouped;
    unsigned warnings = 0;
    const auto library = read_catalog(path, warnings, mode);
    std::map<unsigned, unsigned> occurrences;
    for (const auto& selected : library.solutions)
        ++occurrences[selected.index];
    llvm::json::Array solutions;
    llvm::json::Object configurations, capabilities, rejection_reasons;
    unsigned accepted = 0, rejected = 0;
    for (const auto& selected : library.solutions) {
        llvm::json::Object row{{"solution_index", selected.index}};
        std::string reason;
        const char* stage = "catalog-mapping";
        try {
            if (occurrences.at(selected.index) != 1)
                throw std::runtime_error("Duplicate SolutionIndex");
            const auto mapped = map_solution(library, selected, mode);
            const auto& config = *mapped.request.options;
            const char* a_axis = config.operands.a == kernel::contiguous_axis::free ? "M" : "K";
            const char* b_axis = config.operands.b == kernel::contiguous_axis::free ? "N" : "K";
            const char* ab = config.ab == kernel::ab_format::bf16 ? "bf16" : "f16";
            const char* cd = "f32";
            if (config.cd == kernel::cd_format::f16) cd = "f16";
            if (config.cd == kernel::cd_format::bf16) cd = "bf16";
            row["configuration"] = mapped.configuration;
            row["configuration_index"] = mapped.request.solution_index;
            row["macro_tile"] = llvm::json::Array{config.macro_tile[0], config.macro_tile[1]};
            row["workgroup_size"] = config.max_workgroup_size;
            row["depth_u"] = config.depth_u;
            row["matrix_instruction"] = llvm::json::Array{config.mfma[0], config.mfma[1], config.mfma[2]};
            row["prefetch_global_read"] = static_cast<unsigned>(config.prefetch_global_read.value_or(k1_prefetch));
            row["a_contiguous_axis"] = a_axis;
            row["b_contiguous_axis"] = b_axis;
            const auto required_abi = required_catalog_abi(mapped.request);
            if (config.operands.mixed_fp8()) {
                const bool fp8_a = config.operands.encodings[0] == kernel::operand_encoding::fp8_fnuz;
                row["a_format"] = fp8_a ? "fp8-fnuz" : "f16";
                row["b_format"] = fp8_a ? "f16" : "fp8-fnuz";
            } else if (!grouped) {
                row["ab_format"] = ab;
            }
            const bool stream_k = stream_k_catalog(mode);
            const bool compact_grouped = grouped && config.epilogue == kernel::epilogue_fields::alpha_beta;
            if (stream_k || compact_grouped || required_abi != k0_yaml_launch_abi::ordinary) {
                row["launch_abi"] = stream_k ? "standalone-v3-216" :
                    compact_grouped ? k1_compact_yaml_launch_abi.data() : k0_yaml_abi_name(required_abi).data();
                row["kernarg_abi_version"] = 3;
                row["kernarg_bytes"] = config.launch_layout.segment_bytes;
                row["argument_fields"] = config.launch_layout.slots.size();
                row["requires_explicit_launch_abi"] = !stream_k;
            }
            if (stream_k) {
                row["stream_k_parts"] = static_cast<unsigned>(*config.stream_k_parts);
                row["stream_k_schedule"] = "all-split";
                if (config.workspace_packing != kernel::stream_k_workspace_packing::scalar)
                    row["workspace_vector_width"] = static_cast<unsigned>(config.workspace_packing);
            }
            if (const auto* route = gfx1250_equality_route_for(mode)) {
                const auto [m, n, batches, k] = route->solution.exact_problem;
                row["static_grid"] = config.static_stream_k.workgroups;
                row["exact_problem"] = llvm::json::Array{m, n, batches, k};
                row["workgroup_size"] = 128;
                row["matrix_instruction"] = llvm::json::Array{16, 16, 32};
                row["workspace_bytes"] = route->workspace_bytes;
            }
            row["cd_format"] = cd;
            if (config.operands.preshuffled()) {
                row["a_storage"] = "COL16_4R8";
                row["b_storage"] = "strided";
            }
            if (config.narrow_split_workspace) {
                const auto split = *config.narrow_split_workspace;
                row["workspace_planes"] = static_cast<unsigned>(split.planes);
                if (split.planes == kernel::split_workspace_planes::four)
                    row["workspace_workgroups"] = split.order == kernel::split_workgroup_order::round_robin
                        ? "round-robin" : "interleaved";
                row["workspace_element_type"] = "f32";
                row["requires_conversion"] = true;
            }
            if (const auto failure = kernel::validate_request(mapped.request)) {
                stage = "request-validation";
                reason = failure->message;
            } else {
                ++accepted;
                row["status"] = "accepted";
                count(configurations, mapped.configuration);
                const char* input_format = config.ab == kernel::ab_format::bf16 ? "bf16 A/B, " : "";
                if (config.operands.mixed_fp8())
                    input_format = config.operands.encodings[0] == kernel::operand_encoding::fp8_fnuz
                        ? "FP8 FNUZ A, FP16 B, " : "FP16 A, FP8 FNUZ B, ";
                count(capabilities, std::string(input_format) + cd + " C/D, A contiguous along " +
                                    a_axis + ", B contiguous along " + b_axis +
                                    (config.operands.preshuffled() ? ", A stored as COL16_4R8" : ""));
            }
        } catch (const std::runtime_error& error) {
            reason = error.what();
        }
        if (!reason.empty()) {
            ++rejected;
            row["status"] = "rejected";
            row["stage"] = stage;
            row["reason"] = reason;
            count(rejection_reasons, reason);
        }
        solutions.push_back(std::move(row));
    }
    llvm::json::Object summary{
        {"accepted", accepted}, {"rejected", rejected},
        {"by_configuration", std::move(configurations)}, {"by_capability", std::move(capabilities)},
        {"rejection_reasons", std::move(rejection_reasons)}
    };
    std::string output;
    llvm::raw_string_ostream stream(output);
    llvm::json::OStream json(stream, 2);
    llvm::json::Object report{
        {"version", 1}, {"architecture", library.architecture}, {"skipped_yaml_keys", warnings},
        {"summary", std::move(summary)}, {"solutions", std::move(solutions)}
    };
    if (grouped)
        report["launch_abi"] = k1_yaml_launch_abi.data();
    json.value(std::move(report));
    stream << '\n';
    return output;
}

catalog_mode k0_catalog_mode(k0_yaml_output output) {
    switch (output) {
    case k0_yaml_output::narrow_split_workspace: return catalog_mode::narrow_split_workspace;
    case k0_yaml_output::narrow_split_workspace_four: return catalog_mode::narrow_split_workspace_four;
    case k0_yaml_output::stream_k_two: return catalog_mode::stream_k_two;
    case k0_yaml_output::stream_k_three: return catalog_mode::stream_k_three;
    case k0_yaml_output::stream_k_four: return catalog_mode::stream_k_four;
    case k0_yaml_output::gfx1250_static_grid85: return catalog_mode::gfx1250_static_grid85;
    case k0_yaml_output::gfx1250_static_grid128: return catalog_mode::gfx1250_static_grid128;
    case k0_yaml_output::gfx1250_static_grid256: return catalog_mode::gfx1250_static_grid256;
    case k0_yaml_output::ordinary: return catalog_mode::ordinary;
    }
    throw std::invalid_argument("Unknown K0 catalog output");
}

}

kernel::request load_k0_yaml(const char* path, unsigned solution_index, k0_yaml_output output,
                             k0_yaml_launch_abi abi) {
    return load_catalog_request(path, solution_index, k0_catalog_mode(output), abi);
}

kernel::request load_k1_yaml(const char* path, std::optional<unsigned> solution_index, std::string_view launch_abi) {
    const auto request = load_catalog_request(path, solution_index.value_or(0), catalog_mode::grouped);
    if (!solution_index && request.processor == kernel::target::gfx1250 &&
        request.solution_index == k1_gfx1250_gridbased_kn_row0_hss.request.solution_index)
        throw std::runtime_error("The gfx1250 256x128 grouped catalog requires --solution-index 0");
    const auto expected = request.options->epilogue == kernel::epilogue_fields::alpha_beta
        ? k1_compact_yaml_launch_abi : k1_yaml_launch_abi;
    if (launch_abi != expected)
        throw std::runtime_error("This catalog row requires --launch-abi " + std::string(expected));
    return request;
}

std::string inspect_k0_yaml(const char* path, k0_yaml_output output) {
    return inspect_catalog(path, k0_catalog_mode(output));
}

std::string inspect_k1_yaml(const char* path) {
    return inspect_catalog(path, catalog_mode::grouped);
}

}
