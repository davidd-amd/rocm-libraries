// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-yaml.hpp"
#include "k0-configuration.hpp"

#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/YAMLTraits.h>
#include <llvm/Support/raw_ostream.h>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tensilelite::app {

struct k0_yaml_problem {
    std::string operation, scale_ab;
    unsigned data_type{}, compute_type{}, destination_type{}, sparse{};
    std::optional<unsigned> data_type_a, data_type_b;
    std::vector<unsigned> indices_a, indices_b, mirror_a, mirror_b;
    bool batched{}, strided{}, grouped{}, gradient{}, aux_output{}, amax_output{}, scale_cd{};
    bool initial_strides_ab{}, initial_strides_cd{}, swizzle_a{}, swizzle_b{};
    bool transpose_a = true, transpose_b = true;
};

struct k0_yaml_geometry {
    std::optional<int> tile_m, tile_n, depth_u, wavefront, prefetch, threads, local_split;
    std::optional<std::vector<int>> workgroup, matrix_instruction, wave_tile, wave_group;
    std::optional<k0_yaml_problem> problem;
};

struct k0_yaml_fields : k0_yaml_geometry {
    unsigned index{};
};

struct k0_yaml_library {
    std::string architecture;
    std::optional<k0_yaml_problem> problem;
    k0_yaml_geometry defaults;
    std::vector<k0_yaml_fields> solutions;
};

}

LLVM_YAML_IS_SEQUENCE_VECTOR(tensilelite::app::k0_yaml_fields)

namespace llvm::yaml {

template<> struct MappingTraits<tensilelite::app::k0_yaml_problem> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_problem& problem) {
        io.mapRequired("OperationType", problem.operation);
        io.mapRequired("DataType", problem.data_type);
        io.mapOptional("DataTypeA", problem.data_type_a);
        io.mapOptional("DataTypeB", problem.data_type_b);
        io.mapRequired("ComputeDataType", problem.compute_type);
        io.mapRequired("DestDataType", problem.destination_type);
        io.mapRequired("IndexAssignmentsA", problem.indices_a);
        io.mapRequired("IndexAssignmentsB", problem.indices_b);
        io.mapOptional("TransposeA", problem.transpose_a, true);
        io.mapOptional("TransposeB", problem.transpose_b, true);
        io.mapOptional("MirrorDimsA", problem.mirror_a);
        io.mapOptional("MirrorDimsB", problem.mirror_b);
        io.mapRequired("Batched", problem.batched);
        io.mapRequired("StridedBatched", problem.strided);
        io.mapOptional("GroupedGemm", problem.grouped, false);
        io.mapOptional("Sparse", problem.sparse, 0u);
        io.mapOptional("Gradient", problem.gradient, false);
        io.mapOptional("UseE", problem.aux_output, false);
        io.mapOptional("OutputAmaxD", problem.amax_output, false);
        io.mapOptional("UseScaleAB", problem.scale_ab);
        io.mapOptional("UseScaleCD", problem.scale_cd, false);
        io.mapOptional("UseInitialStridesAB", problem.initial_strides_ab, false);
        io.mapOptional("UseInitialStridesCD", problem.initial_strides_cd, false);
        io.mapOptional("SwizzleTensorA", problem.swizzle_a, false);
        io.mapOptional("SwizzleTensorB", problem.swizzle_b, false);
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
        io.mapOptional("ProblemType", fields.problem);
    }
};

template<> struct MappingTraits<tensilelite::app::k0_yaml_fields> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_fields& fields) {
        io.mapRequired("SolutionIndex", fields.index);
        MappingTraits<tensilelite::app::k0_yaml_geometry>::mapping(io, fields);
    }
};

template<> struct MappingTraits<tensilelite::app::k0_yaml_library> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_library& library) {
        io.mapRequired("ArchitectureName", library.architecture);
        io.mapOptional("ProblemType", library.problem);
        io.mapOptional("DefaultSolution", library.defaults);
        io.mapRequired("Solutions", library.solutions);
    }
};

}

namespace tensilelite::app {
namespace {

void verify_problem(const k0_yaml_problem& problem) {
    if (problem.operation != "GEMM")
        throw std::runtime_error("Unsupported K0 ProblemType.OperationType");
    constexpr unsigned fp16 = 4, fp32 = 0;
    if (problem.data_type != fp16 || problem.data_type_a.value_or(problem.data_type) != fp16 ||
        problem.data_type_b.value_or(problem.data_type) != fp16 ||
        problem.compute_type != fp32 || problem.destination_type != fp32)
        throw std::runtime_error("K0 ProblemType requires FP16 A/B and FP32 accumulation/output");
    if (problem.indices_a != std::vector<unsigned>{3, 0, 2} ||
        problem.indices_b != std::vector<unsigned>{1, 3, 2})
        throw std::runtime_error("Unsupported K0 ProblemType.IndexAssignmentsA or IndexAssignmentsB");
    if (!problem.batched || !problem.strided || problem.grouped)
        throw std::runtime_error("K0 ProblemType requires strided batching with GroupedGemm disabled");
    const std::pair<bool, const char*> unsupported[] = {
        {!problem.transpose_a, "TransposeA"}, {!problem.transpose_b, "TransposeB"},
        {!problem.mirror_a.empty(), "MirrorDimsA"}, {!problem.mirror_b.empty(), "MirrorDimsB"},
        {problem.sparse != 0, "Sparse"}, {problem.gradient, "Gradient"},
        {problem.aux_output, "UseE"}, {problem.amax_output, "OutputAmaxD"},
        {!problem.scale_ab.empty(), "UseScaleAB"}, {problem.scale_cd, "UseScaleCD"},
        {problem.initial_strides_ab, "UseInitialStridesAB"}, {problem.initial_strides_cd, "UseInitialStridesCD"},
        {problem.swizzle_a, "SwizzleTensorA"}, {problem.swizzle_b, "SwizzleTensorB"},
    };
    for (const auto& [requested, field] : unsupported) {
        if (requested)
            throw std::runtime_error(std::string("Unsupported K0 ProblemType.") + field);
    }
}

template<class Value>
const Value& required_geometry(const std::optional<Value>& selected,
                               const std::optional<Value>& defaults, const char* field) {
    if (selected) return *selected;
    if (defaults) return *defaults;
    throw std::runtime_error(std::string("Missing K0 YAML field ") + field);
}

kernel::request select_geometry(const k0_yaml_geometry& selected, const k0_yaml_geometry& defaults) {
    const auto tile_m = required_geometry(selected.tile_m, defaults.tile_m, "MacroTile0");
    const auto tile_n = required_geometry(selected.tile_n, defaults.tile_n, "MacroTile1");
    const auto depth = required_geometry(selected.depth_u, defaults.depth_u, "DepthU");
    const auto wavefront = required_geometry(selected.wavefront, defaults.wavefront, "WavefrontSize");
    const auto prefetch = required_geometry(selected.prefetch, defaults.prefetch, "PrefetchGlobalRead");
    const auto& workgroup = required_geometry(selected.workgroup, defaults.workgroup, "WorkGroup");
    const auto& instruction = required_geometry(selected.matrix_instruction, defaults.matrix_instruction,
                                                 "MatrixInstruction");
    if (workgroup.size() != 3 || instruction.size() != 4 || instruction[3] != 1 || wavefront != 64)
        throw std::runtime_error("Unsupported K0 workgroup, matrix instruction, or wavefront");
    if (prefetch < 0 || prefetch > static_cast<int>(kernel::global_read_prefetch::two_blocks_ahead))
        throw std::runtime_error("Unsupported K0 PrefetchGlobalRead");
    if (selected.local_split.value_or(defaults.local_split.value_or(1)) != 1)
        throw std::runtime_error("Unsupported K0 LocalSplitU");

    // A catalog index only identifies its record. Geometry selects an application configuration.
    constexpr std::array candidates{
        &k0_request, &k0_32x64_request, &k0_32x64_256_request,
        &k0_32x64_256_mfma32_request, &k0_64x32_256_mfma32_request, &k0_64x64_256_mfma32_request,
        &k0_128x64_512_mfma32_request, &k0_64x128_512_mfma32_request, &k0_128x128_512_mfma32_request,
        &k0_256x128_512_mfma32_request, &k0_256x256_1024_mfma32_request
    };
    const auto matches = [&](const kernel::request* request) {
        const auto& config = *request->options;
        return std::cmp_equal(tile_m, config.macro_tile[0]) && std::cmp_equal(tile_n, config.macro_tile[1]) &&
            std::ranges::equal(workgroup, config.workgroup, std::cmp_equal<int, unsigned>) &&
            std::ranges::equal(instruction | std::views::take(3), config.mfma, std::cmp_equal<int, unsigned>);
    };
    const auto geometry = std::ranges::find_if(candidates, matches);
    if (geometry == candidates.end())
        throw std::runtime_error("Unsupported K0 YAML macro tile, workgroup, or matrix instruction");
    auto request = **geometry;
    auto& config = *request.options;
    if (!std::cmp_equal(depth, config.depth_u))
        throw std::runtime_error("Unsupported K0 depth_u");
    config.prefetch_global_read = static_cast<kernel::global_read_prefetch>(prefetch);
    const auto& wave_tile = selected.wave_tile ? selected.wave_tile : defaults.wave_tile;
    const auto& wave_group = selected.wave_group ? selected.wave_group : defaults.wave_group;
    const std::array fragments{config.wave_fragments.rows, config.wave_fragments.columns};
    const std::array waves{config.macro_tile[0] / (config.mfma[0] * fragments[0]),
                           config.macro_tile[1] / (config.mfma[1] * fragments[1])};
    if (wave_tile && !std::ranges::equal(*wave_tile, fragments, std::cmp_equal<int, unsigned>))
        throw std::runtime_error("Unsupported K0 MIWaveTile");
    if (wave_group && !std::ranges::equal(*wave_group, waves, std::cmp_equal<int, unsigned>))
        throw std::runtime_error("Unsupported K0 MIWaveGroup");
    if (const auto threads = selected.threads ? selected.threads : defaults.threads;
        threads && !std::cmp_equal(*threads, config.max_workgroup_size))
        throw std::runtime_error("Unsupported K0 NumThreads");
    return request;
}

}

kernel::request load_k0_yaml(const char* path, unsigned solution_index) {
    auto file = llvm::MemoryBuffer::getFile(path);
    if (!file)
        throw std::runtime_error("Cannot read solution YAML");
    unsigned warnings = 0;
    llvm::yaml::Input input((*file)->getBuffer(), nullptr,
        [](const llvm::SMDiagnostic& diagnostic, void* context) {
            if (diagnostic.getKind() == llvm::SourceMgr::DK_Warning)
                ++*static_cast<unsigned*>(context);
            else
                diagnostic.print("K0 solution", llvm::errs());
        }, &warnings);
    input.setAllowUnknownKeys(true);
    k0_yaml_library library;
    input >> library;
    if (input.error())
        throw std::runtime_error("Invalid solution YAML");
    if (library.architecture != "gfx950")
        throw std::runtime_error("K0 requires gfx950");
    const auto has_index = [solution_index](const k0_yaml_fields& fields) {
        return fields.index == solution_index;
    };
    if (std::ranges::count_if(library.solutions, has_index) != 1)
        throw std::runtime_error("Solution YAML must contain exactly one solution with index " +
                                 std::to_string(solution_index));
    const auto& selected = *std::ranges::find_if(library.solutions, has_index);
    if (library.problem) verify_problem(*library.problem);
    if (library.defaults.problem) verify_problem(*library.defaults.problem);
    if (selected.problem) verify_problem(*selected.problem);
    const auto request = select_geometry(selected, library.defaults);
    if (warnings)
        llvm::errs() << "K0 catalog reader skipped "
                  << warnings << " YAML keys\n";
    return request;
}

}
