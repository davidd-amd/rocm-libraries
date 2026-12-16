// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-inputs.hpp"

#include <hip/hip_runtime.h>
#include <hip/hip_ext.h>
#include <hipblaslt/hipblaslt.h>
#include <hipblaslt/hipblaslt-ext.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>

namespace {

void check(hipError_t status, const char* operation) {
    if (status != hipSuccess)
        throw std::runtime_error(std::string(operation) + " failed: " + hipGetErrorString(status));
}

void check(hipblasStatus_t status, const char* operation) {
    if (status != HIPBLAS_STATUS_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed with hipBLASLt status "
                                 + std::to_string(status));
}

struct buffer {
    void* address{};
    explicit buffer(std::size_t bytes) {
        if (bytes) check(hipMalloc(&address, bytes), "hipMalloc");
    }
    ~buffer() {
        if (address) (void)hipFree(address);
    }
    buffer(const buffer&) = delete;
    buffer& operator=(const buffer&) = delete;
};

struct launch_context {
    hipStream_t stream{};
    hipEvent_t start{}, stop{};
    std::vector<hipModule_t> modules;
    ~launch_context() {
        if (stream) (void)hipStreamSynchronize(stream);
        for (auto module : modules) (void)hipModuleUnload(module);
        if (start) (void)hipEventDestroy(start);
        if (stop) (void)hipEventDestroy(stop);
        if (stream) (void)hipStreamDestroy(stream);
    }
};

struct kernel {
    std::string_view label;
    hipFunction_t function{};
};

struct hipblaslt_operation {
    hipblasLtHandle_t handle{};
    hipblasLtMatmulDesc_t descriptor{};
    hipblasLtMatmulPreference_t preference{};
    std::array<hipblasLtMatrixLayout_t, 4> layouts{};
    hipblasLtMatmulHeuristicResult_t choice{};
    std::optional<buffer> workspace;

    void initialize(const k0_bench::launch_args& args);
    void launch(const k0_bench::launch_args& args, hipStream_t stream);

    ~hipblaslt_operation() {
        for (auto layout : layouts)
            if (layout) (void)hipblasLtMatrixLayoutDestroy(layout);
        if (preference) (void)hipblasLtMatmulPreferenceDestroy(preference);
        if (descriptor) (void)hipblasLtMatmulDescDestroy(descriptor);
        if (handle) (void)hipblasLtDestroy(handle);
    }
};

void hipblaslt_operation::initialize(const k0_bench::launch_args& args) {
    check(hipblasLtCreate(&handle), "create hipBLASLt handle");
    check(hipblasLtMatmulDescCreate(&descriptor, HIPBLAS_COMPUTE_32F, HIP_R_32F),
          "create hipBLASLt matmul descriptor");
    // K0 stores A and B row-major. Column-major views with transpose flags reuse those buffers.
    constexpr std::int32_t transpose = HIPBLAS_OP_T;
    check(hipblasLtMatmulDescSetAttribute(descriptor, HIPBLASLT_MATMUL_DESC_TRANSA,
                                         &transpose, sizeof(transpose)), "set hipBLASLt transpose A");
    check(hipblasLtMatmulDescSetAttribute(descriptor, HIPBLASLT_MATMUL_DESC_TRANSB,
                                         &transpose, sizeof(transpose)), "set hipBLASLt transpose B");
    auto& [a, b, c, d] = layouts;
    check(hipblasLtMatrixLayoutCreate(&a, HIP_R_16F, args.k, args.m, args.stride_a), "describe hipBLASLt A");
    check(hipblasLtMatrixLayoutCreate(&b, HIP_R_16F, args.n, args.k, args.stride_b), "describe hipBLASLt B");
    check(hipblasLtMatrixLayoutCreate(&c, HIP_R_32F, args.m, args.n, args.stride_c), "describe hipBLASLt C");
    check(hipblasLtMatrixLayoutCreate(&d, HIP_R_32F, args.m, args.n, args.stride_d), "describe hipBLASLt D");
    if (args.batches > 1) {
        const auto batches = static_cast<std::int32_t>(args.batches);
        const std::array<std::int64_t, 4> strides{args.batch_a, args.batch_b, args.batch_c, args.batch_d};
        for (std::size_t i = 0; i < strides.size(); ++i) {
            check(hipblasLtMatrixLayoutSetAttribute(layouts[i], HIPBLASLT_MATRIX_LAYOUT_BATCH_COUNT,
                                                   &batches, sizeof(batches)), "set hipBLASLt batch count");
            check(hipblasLtMatrixLayoutSetAttribute(layouts[i], HIPBLASLT_MATRIX_LAYOUT_STRIDED_BATCH_OFFSET,
                                                   &strides[i], sizeof(strides[i])), "set hipBLASLt batch stride");
        }
    }

    constexpr std::uint64_t workspace_limit = 128 * 1024 * 1024;
    check(hipblasLtMatmulPreferenceCreate(&preference), "create hipBLASLt preference");
    check(hipblasLtMatmulPreferenceSetAttribute(preference, HIPBLASLT_MATMUL_PREF_MAX_WORKSPACE_BYTES,
                                               &workspace_limit, sizeof(workspace_limit)),
          "set hipBLASLt workspace limit");
    int version{};
    std::array<char, 128> revision{};
    check(hipblasLtGetVersion(handle, &version), "read hipBLASLt version");
    check(hipblasLtGetGitRevision(handle, revision.data()), "read hipBLASLt revision");
    int count{};
    check(hipblasLtMatmulAlgoGetHeuristic(handle, descriptor, a, b, c, d,
                                          preference, 1, &choice, &count),
          "query installed hipBLASLt for this workload");
    if (count != 1 || choice.state != HIPBLAS_STATUS_SUCCESS || choice.workspaceSize > workspace_limit)
        throw std::runtime_error("No installed hipBLASLt solution for this workload with a 128 MiB workspace limit");
    std::cout << "hipblaslt\t" << version << '\t' << revision.data() << '\t'
              << hipblaslt_ext::getIndexFromAlgo(choice.algo) << '\t'
              << hipblaslt_ext::getSolutionNameFromAlgo(handle, choice.algo) << '\t'
              << hipblaslt_ext::getKernelNameFromAlgo(handle, choice.algo) << '\t'
              << workspace_limit << '\t' << choice.workspaceSize << '\n';
    workspace.emplace(choice.workspaceSize);
}

void hipblaslt_operation::launch(const k0_bench::launch_args& args, hipStream_t stream) {
    const auto& [a, b, c, d] = layouts;
    check(hipblasLtMatmul(handle, descriptor, &args.alpha,
                          reinterpret_cast<const void*>(args.a), a, reinterpret_cast<const void*>(args.b), b,
                          &args.beta, reinterpret_cast<const void*>(args.c), c, reinterpret_cast<void*>(args.d), d,
                          &choice.algo, workspace->address, choice.workspaceSize, stream), "launch installed hipBLASLt");
}

int run(int argc, char** argv) {
    using clock = std::chrono::steady_clock;
    if (argc == 2 && std::string_view(argv[1]) == "--list") {
        for (const auto& item : k0_bench::workloads)
            std::cout << item.name << '\n';
        return 0;
    }
    std::string_view target = "gfx90a";
    if (argc >= 3 && std::string_view(argv[1]) == "--target") {
        target = argv[2];
        argc -= 2;
        argv += 2;
    }
    if (target != "gfx90a" && target != "gfx942" && target != "gfx950" && target != "gfx1100")
        throw std::invalid_argument("expected --target gfx90a, gfx942, gfx950, or gfx1100");
    const auto threads = target == "gfx1100" ? k0_bench::threads / 2 : k0_bench::threads;
    const bool batch_timing = argc > 1 && std::string_view(argv[argc - 1]) == "--batch-timing";
    const int timing_args_end = argc - batch_timing;
    const bool time_hipblaslt = timing_args_end > 1
        && std::string_view(argv[timing_args_end - 1]) == "--time-hipblaslt";
    const int image_args_end = timing_args_end - time_hipblaslt;
    if (image_args_end < 8 || (image_args_end - 6) % 2)
        throw std::invalid_argument(
            "expected [--target TARGET] DEVICE WARMUPS ROUNDS WORKLOAD SYMBOL LABEL IMAGE [LABEL IMAGE...] "
            "[--time-hipblaslt] [--batch-timing]");
    const int device = std::stoi(argv[1]);
    const int warmups = std::stoi(argv[2]);
    const int rounds = std::stoi(argv[3]);
    const auto* spec = std::ranges::find(k0_bench::workloads, std::string_view(argv[4]),
                                        &k0_bench::workload::name);
    if (spec == std::end(k0_bench::workloads) || device < 0 || warmups < 0 || rounds < 0)
        throw std::invalid_argument("unknown workload, device, or repetition count");
    if (batch_timing && rounds == 0)
        throw std::invalid_argument("--batch-timing requires at least one timing round");
    if (time_hipblaslt) {
        if (rounds == 0)
            throw std::invalid_argument("--time-hipblaslt requires at least one timing round");
        for (int index = 6; index < image_args_end; index += 2)
            if (std::string_view(argv[index]) == "hipblaslt")
                throw std::invalid_argument("hipblaslt is reserved for the installed library timing profile");
    }

    check(hipSetDevice(device), "hipSetDevice");
    hipDeviceProp_t props{};
    check(hipGetDeviceProperties(&props, device), "hipGetDeviceProperties");
    const std::string_view arch(props.gcnArchName);
    if (arch.substr(0, arch.find(':')) != target)
        throw std::runtime_error("This K0 benchmark requires " + std::string(target) + ", found "
                                 + props.gcnArchName);
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "hipDriverGetVersion");
    check(hipRuntimeGetVersion(&runtime), "hipRuntimeGetVersion");
    std::cout << "device\t" << props.name << '\t' << props.gcnArchName << '\t'
              << props.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';

    k0_bench::problem data(*spec);
    auto& args = data.args;
    const auto bytes_a = data.a.size() * sizeof(data.a[0]);
    const auto bytes_b = data.b.size() * sizeof(data.b[0]);
    const auto bytes_c = data.c.size() * sizeof(data.c[0]);
    const auto bytes_d = data.expected.size() * sizeof(data.expected[0]);
    buffer a(bytes_a + 2 * spec->shift_a), b(bytes_b + 2 * spec->shift_b), c(bytes_c), d(bytes_d);
    auto* matrix_a = static_cast<std::uint16_t*>(a.address) + spec->shift_a;
    auto* matrix_b = static_cast<std::uint16_t*>(b.address) + spec->shift_b;
    args.a = reinterpret_cast<std::uintptr_t>(matrix_a);
    args.b = reinterpret_cast<std::uintptr_t>(matrix_b);
    args.c = reinterpret_cast<std::uintptr_t>(c.address);
    args.d = reinterpret_cast<std::uintptr_t>(d.address);
    if (args.a % 8 != 2 * spec->shift_a || args.b % 8 != 2 * spec->shift_b)
        throw std::runtime_error("HIP allocation did not provide the requested input alignment");
    check(hipMemcpy(matrix_a, data.a.data(), bytes_a, hipMemcpyHostToDevice), "upload A");
    check(hipMemcpy(matrix_b, data.b.data(), bytes_b, hipMemcpyHostToDevice), "upload B");
    check(hipMemcpy(c.address, data.c.data(), bytes_c, hipMemcpyHostToDevice), "upload C");
    std::cout << "problem\t" << spec->name << '\t' << args.m << '\t' << args.n << '\t' << args.k
              << '\t' << args.batches << '\t' << args.stride_a << '\t' << args.stride_b
              << '\t' << args.beta << '\t' << 2 * spec->shift_a << '\t' << 2 * spec->shift_b
              << '\t' << args.groups << '\n';

    std::optional<hipblaslt_operation> production;
    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create benchmark stream");
    std::vector<kernel> kernels;
    for (int index = 6; index < image_args_end; index += 2) {
        hipModule_t module{};
        check(hipModuleLoad(&module, argv[index + 1]), "load AOT code object");
        hip.modules.push_back(module);
        auto& current = kernels.emplace_back(kernel{argv[index]});
        check(hipModuleGetFunction(&current.function, module, argv[5]), "look up K0 symbol");
    }
    std::size_t size = sizeof(args);
    void* extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, &args,
                  HIP_LAUNCH_PARAM_BUFFER_SIZE, &size, HIP_LAUNCH_PARAM_END};
    auto enqueue = [&](const kernel& current, bool direct_events) {
        if (current.function) {
            check(hipExtModuleLaunchKernel(current.function, args.groups * threads, 1, 1, threads, 1, 1,
                                           0, hip.stream, nullptr, extra,
                                           direct_events ? hip.start : nullptr, direct_events ? hip.stop : nullptr, 0),
                  "launch K0");
        } else {
            production->launch(args, hip.stream);
        }
    };
    auto launch = [&](const kernel& current, bool timed, int count = 1) {
        const bool stream_events = timed && (time_hipblaslt || batch_timing);
        const bool direct_events = timed && !stream_events;
        if (stream_events) check(hipEventRecord(hip.start, hip.stream), "record start event");
        for (int iteration = 0; iteration < count; ++iteration) enqueue(current, direct_events);
        if (stream_events) check(hipEventRecord(hip.stop, hip.stream), "record stop event");
        check(hipStreamSynchronize(hip.stream), "synchronize GEMM");
    };
    const std::vector<float> pristine(data.expected.size(), k0_bench::unwritten);
    std::vector<float> result(data.expected.size());
    auto reset = [&] {
        check(hipMemcpy(d.address, pristine.data(), bytes_d, hipMemcpyHostToDevice), "reset D");
    };
    std::string_view reference = "CPU GEMM";
    auto compare_output = [&](std::string_view name) {
        check(hipMemcpy(result.data(), d.address, bytes_d, hipMemcpyDeviceToHost), "read D");
        const auto diff = std::mismatch(result.begin(), result.end(), data.expected.begin());
        if (diff.first != result.end())
            throw std::runtime_error(std::string(name) + " differs from " + std::string(reference)
                                     + " at output slot " + std::to_string(diff.first - result.begin())
                                     + ", got " + std::to_string(*diff.first) + ", expected "
                                     + std::to_string(*diff.second));
    };
    auto verify = [&](const kernel& current) {
        reset();
        launch(current, false);
        compare_output(current.function ? current.label : "installed hipBLASLt");
    };
    const kernel installed{"hipblaslt"};
    if (rounds == 0 || time_hipblaslt) {
        production.emplace().initialize(args);
        verify(installed);
        data.expected.swap(result);
        reference = "installed hipBLASLt";
        if (!time_hipblaslt) production.reset();
    }
    for (const auto& current : kernels) verify(current);

    if (rounds == 0) {
        std::cout << "verified\t" << kernels.size() << '\n';
        return 0;
    }
    if (time_hipblaslt) kernels.push_back(installed);

    check(hipEventCreate(&hip.start), "create start event");
    check(hipEventCreate(&hip.stop), "create stop event");
    auto elapsed_ms = [&] {
        float batch_ms{};
        check(hipEventElapsedTime(&batch_ms, hip.start, hip.stop), "measure device events");
        if (!std::isfinite(batch_ms) || batch_ms < 0)
            throw std::runtime_error("invalid device elapsed time");
        return batch_ms;
    };
    int launches = 1;
    if (batch_timing) {
        constexpr float target_ms = 1.0f;
        constexpr int max_launches = 1024;
        while (true) {
            launch(kernels.front(), true, launches);
            if (elapsed_ms() >= target_ms || launches == max_launches) break;
            launches *= 2;
        }
        std::cout << "launches_per_sample\t" << launches << '\n';
    }
    std::vector<std::size_t> order(kernels.size());
    std::iota(order.begin(), order.end(), 0);
    std::mt19937 random(950);
    std::cout << std::setprecision(10);
    for (int round = -warmups; round < rounds; ++round) {
        std::shuffle(order.begin(), order.end(), random);
        for (std::size_t position = 0; position < order.size(); ++position) {
            const auto& current = kernels[order[position]];
            const auto begin = clock::now();
            launch(current, round >= 0, launches);
            const auto host_us = std::chrono::duration<double, std::micro>(clock::now() - begin).count();
            if (round < 0) continue;
            std::cout << "sample\t" << round << '\t' << position << '\t' << current.label
                      << '\t' << 1000.0 * elapsed_ms() / launches << '\t' << host_us / launches << '\n';
        }
    }
    for (const auto& current : kernels) verify(current);
    std::cout << "verified\t" << kernels.size() << '\n';
    return 0;
}

}

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
