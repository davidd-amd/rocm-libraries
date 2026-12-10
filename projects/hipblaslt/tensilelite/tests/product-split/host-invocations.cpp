// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT
#include <Tensile/AMDGPU.hpp>
#include <Tensile/ContractionProblem.hpp>
#include <Tensile/ContractionSolution.hpp>
#include <Tensile/SolutionLibrary.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace TensileLite;

namespace
{
    constexpr uint64_t A = 0x100000, B = 0x200000, C = 0x300000, D = 0x400000;
    constexpr uint64_t W = 0x500000, Bias = 0x600000, Scale = 0x700000;
    constexpr size_t M = 64, N = 32, K = 256, Batch = 2, CUCount = 256;
    constexpr float Alpha = 2.0f, Beta = 0.5f;
    bool reading_library = false;
    size_t queries = 0;

    void* pointer(uint64_t value)
    {
        return reinterpret_cast<void*>(static_cast<uintptr_t>(value));
    }

    ContractionProblemGemm problem_for(const ContractionSolution::ProblemType& type, int split)
    {
        auto problem = ContractionProblemGemm::GEMM_Strides(
            type.transA, type.transB, type.aType, type.bType, type.cType, type.dType,
            M, N, K, Batch, K, K * M, N, N * K, M + 4, (M + 4) * N, M + 8, (M + 8) * N, Beta);
        problem.setAlphaType(type.computeType);
        problem.setBetaType(type.computeType);
        problem.setComputeInputTypeA(type.computeInputTypeA);
        problem.setComputeInputTypeB(type.computeInputTypeB);
        problem.setHighPrecisionAccumulate(type.highPrecisionAccumulate);
        problem.setStridedBatched(type.stridedBatched);
        problem.setBatchMode(ContractionProblemGemm::BATCHMODE::STRIDED);
        problem.setUseBias(type.useBias);
        problem.setBias(rocisa::DataType::Float, M, M);
        problem.setUseScaleAlphaVec(type.useScaleAlphaVec);
        problem.setScaleAlphaVec(rocisa::DataType::Float, M);
        problem.setActivationType(type.activationType);
        problem.setActivationComputeType(type.activationComputeDataType);
        problem.setParams().setActivationEnum(ActivationType::Relu);
        problem.setParams().setGSU(split);
        problem.setWorkspaceSize(1 << 20);
        return problem;
    }

    ContractionInputs inputs_for()
    {
        ContractionInputs inputs(pointer(A), pointer(B), pointer(C), pointer(D), Alpha, Beta);
        inputs.ws            = pointer(W);
        inputs.bias          = pointer(Bias);
        inputs.scaleAlphaVec = pointer(Scale);
        inputs.workspaceSize = 1 << 20;
        return inputs;
    }

    std::string hex_args(const KernelArguments& args)
    {
        const auto* bytes = static_cast<const uint8_t*>(args.data());
        std::ostringstream out;
        for(size_t i = 0; i < args.size(); ++i)
            out << std::hex << std::setfill('0') << std::setw(2) << unsigned(bytes[i]);
        return out.str();
    }

    void vector_json(TensileLite::dim3 vec)
    {
        std::cout << '[' << vec.x << ',' << vec.y << ',' << vec.z << ']';
    }

    void fixture(std::string const& file, int solution_index, int split, bool log)
    {
        const AMDGPU hardware(AMDGPU::Processor::gfx950, CUCount, "gfx950 CPU fixture");

        queries = 0;
        reading_library = true;
        auto library = LoadLibraryFile<ContractionProblemGemm, ContractionSolution>(file);
        reading_library = false;
        if(!library)
            throw std::runtime_error("pinned MessagePack library failed to load");
        auto solution = library->getSolutionByIndex(hardware, solution_index);
        if(!solution || solution->kernelName.empty())
            throw std::runtime_error("requested solution or kernel name is missing");
        const auto& type = solution->problemType;
        if(type.groupedGemm || !type.stridedBatched || !type.transA || !type.transB
           || solution->sizeMapping.isStreamK())
            throw std::runtime_error("expected strided, nongrouped, transposed A/B with StreamK off");
        auto problem = problem_for(type, split);
        const auto inputs = inputs_for();
        solution->kernelArgsLog = log;
        const auto launches = solution->solve(problem, inputs, hardware);
        std::cout << "{\"split\":" << split
                  << ",\"resolved_accumulation\":"
                  << problem.getAccumulation(hardware, solution->sizeMapping, split)
                  << ",\"static_accumulation\":" << solution->sizeMapping.globalAccumulation
                  << ",\"compiled_split\":" << solution->sizeMapping.globalSplitU
                  << ",\"adaptive_gsua\":" << solution->sizeMapping.adaptiveGemmGSUA
                  << ",\"cpu_library_profile_queries\":" << queries
                  << ",\"workspace_bytes\":" << solution->requiredWorkspaceSize(problem, hardware)
                  << ",\"input_workspace_bytes\":" << inputs.workspaceSize
                  << ",\"gemm_symbol\":" << std::quoted(solution->kernelName)
                  << ",\"invocations\":[";
        for(size_t i = 0; i < launches.size(); ++i)
        {
            const auto& launch = launches[i];
            if(i)
                std::cout << ',';
            std::cout << "{\"symbol\":" << std::quoted(launch.kernelName)
                      << ",\"code_object_file\":" << std::quoted(launch.codeObjectFile)
                      << ",\"group_size\":";
            vector_json(launch.workGroupSize);
            std::cout << ",\"groups\":";
            vector_json(launch.numWorkGroups);
            std::cout << ",\"work_items\":";
            vector_json(launch.numWorkItems);
            std::cout << ",\"shared_bytes\":" << launch.sharedMemBytes
                      << ",\"arguments_hex\":" << std::quoted(hex_args(launch.args))
                      << '}';
            if(log)
                std::cerr << "\nArguments for " << launch.kernelName << ":\n" << launch.args;
        }
        std::cout << "]}\n";
    }
}

// The real WorkgroupMappingXCCCheck reader asks for the current profile while
// reconstructing the predicate. Supply a CPU profile for that read only. The
// HIP API guard still aborts any actual attempt at discovery or dispatch.
std::shared_ptr<Hardware> cpu_device_for_library() asm("__wrap__ZN11TensileLite3hip16GetCurrentDeviceEv");

std::shared_ptr<Hardware> cpu_device_for_library()
{
    if(!reading_library)
    {
        std::fputs("TL-22 unexpected current device query outside library loading\n", stderr);
        std::abort();
    }
    ++queries;
    return std::make_shared<AMDGPU>(AMDGPU::Processor::gfx950, CUCount, "gfx950 CPU fixture");
}

int main(int argc, char** argv)
{
    try
    {
        if(argc < 3 || argc > 4 || (argc == 4 && std::string_view(argv[3]) != "--log"))
            throw std::runtime_error("usage: fixture library.dat solution-index [--log]");
        for(int split : {1, 2})
            fixture(argv[1], std::stoi(argv[2]), split, argc == 4);
        return 0;
    }
    catch(const std::exception& error)
    {
        std::cerr << "TL-22 host fixture: " << error.what() << '\n';
        return 1;
    }
}
