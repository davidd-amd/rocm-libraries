// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-configuration.hpp"

#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/YAMLTraits.h>
#include <llvm/Support/raw_ostream.h>

#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace tensilelite::app {

struct k0_yaml_fields {
    unsigned index{}, tile_m{}, tile_n{}, depth_u{}, wavefront{}, prefetch{};
    std::vector<unsigned> workgroup, matrix_instruction;
};

struct k0_yaml_library {
    std::string architecture;
    std::vector<k0_yaml_fields> solutions;
};

}

LLVM_YAML_IS_SEQUENCE_VECTOR(tensilelite::app::k0_yaml_fields)

namespace llvm::yaml {

template<> struct MappingTraits<tensilelite::app::k0_yaml_fields> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_fields& fields) {
        io.mapRequired("SolutionIndex", fields.index);
        io.mapRequired("MacroTile0", fields.tile_m);
        io.mapRequired("MacroTile1", fields.tile_n);
        io.mapRequired("DepthU", fields.depth_u);
        io.mapRequired("WavefrontSize", fields.wavefront);
        io.mapRequired("PrefetchGlobalRead", fields.prefetch);
        io.mapRequired("WorkGroup", fields.workgroup);
        io.mapRequired("MatrixInstruction", fields.matrix_instruction);
    }
};

template<> struct MappingTraits<tensilelite::app::k0_yaml_library> {
    static void mapping(IO& io, tensilelite::app::k0_yaml_library& library) {
        io.mapRequired("ArchitectureName", library.architecture);
        io.mapRequired("Solutions", library.solutions);
    }
};

}

namespace tensilelite::app {
namespace {

kernel::request load_k0_yaml(const char* path) {
    auto file = llvm::MemoryBuffer::getFile(path);
    if (!file)
        throw std::runtime_error("Cannot read solution YAML");
    unsigned warnings = 0;
    llvm::yaml::Input input((*file)->getBuffer(), nullptr,
        [](const llvm::SMDiagnostic& diagnostic, void* context) {
            if (diagnostic.getKind() == llvm::SourceMgr::DK_Warning)
                ++*static_cast<unsigned*>(context);
            else
                diagnostic.print("llvm-k0-yaml-probe", llvm::errs());
        }, &warnings);
    input.setAllowUnknownKeys(true);
    k0_yaml_library library;
    input >> library;
    if (input.error())
        throw std::runtime_error("Invalid solution YAML");
    if (library.architecture != "gfx950")
        throw std::runtime_error("K0 requires gfx950");
    const auto is_k0 = [](const k0_yaml_fields& fields) { return fields.index == 0; };
    if (std::ranges::count_if(library.solutions, is_k0) != 1)
        throw std::runtime_error("Solution YAML must contain exactly one solution with index 0");
    const auto& fields = *std::ranges::find_if(library.solutions, is_k0);
    if (fields.workgroup.size() != 3 || fields.matrix_instruction.size() != 4 ||
        fields.matrix_instruction[3] != 1 || fields.wavefront != 64)
        throw std::runtime_error("Unsupported K0 workgroup, matrix instruction, or wavefront");

    unsigned threads = 1;
    for (const unsigned extent : fields.workgroup) {
        if (extent == 0 || threads > std::numeric_limits<unsigned>::max() / extent)
            throw std::runtime_error("Invalid K0 workgroup dimensions");
        threads *= extent;
    }
    if (warnings)
        std::cerr << "K0 geometry and PrefetchGlobalRead probe skipped "
                  << warnings << " YAML keys\n";

    // The probe uses the application's launch ABI and the selected solution's geometry.
    const kernel::configuration config{
        {fields.tile_m, fields.tile_n},
        fields.depth_u,
        {fields.workgroup[0], fields.workgroup[1], fields.workgroup[2]},
        {fields.matrix_instruction[0], fields.matrix_instruction[1], fields.matrix_instruction[2]},
        threads,
        k0_launch_argument_layout,
        static_cast<kernel::global_read_prefetch>(fields.prefetch)
    };
    return {kernel::target::gfx950, fields.index, config, kernel::configuration_id::k0};
}

}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: llvm-k0-yaml-probe SOLUTION_YAML\n";
        return 2;
    }
    try {
        const auto result = tensilelite::kernel::generate(tensilelite::app::load_k0_yaml(argv[1]));
        if (const auto* error = std::get_if<tensilelite::kernel::diagnostic>(&result))
            throw std::runtime_error(error->message);
        std::cout << std::get<tensilelite::kernel::generated>(result).source.text;
        return std::cout ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
