// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k1-catalog-inputs.hpp"
#include "k1-fp8-inputs.hpp"

#include <hip/hip_ext.h>
#include <hip/hip_runtime.h>
#include <hipblaslt/hipblaslt-ext.hpp>
#include <hipblaslt/hipblaslt.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstring>
#include <cmath>
#include <deque>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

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
    const std::size_t bytes;

    explicit buffer(std::size_t size) : bytes(size) {
        if (bytes) check(hipMalloc(&address, bytes), "allocate device buffer");
    }
    ~buffer() {
        if (address) (void)hipFree(address);
    }
    buffer(const buffer&) = delete;
    buffer& operator=(const buffer&) = delete;

    void upload(const void* source) const {
        check(hipMemcpy(address, source, bytes, hipMemcpyHostToDevice), "upload device buffer");
    }
    void download(void* destination) const {
        check(hipMemcpy(destination, address, bytes, hipMemcpyDeviceToHost), "download device buffer");
    }
};

struct launch_context {
    hipStream_t stream{};
    std::vector<hipModule_t> modules;
    hipblasLtHandle_t handle{};

    ~launch_context() {
        if (stream) (void)hipStreamSynchronize(stream);
        if (handle) (void)hipblasLtDestroy(handle);
        for (const auto module : modules) (void)hipModuleUnload(module);
        if (stream) (void)hipStreamDestroy(stream);
    }
};

struct device_problem {
    std::string_view name;
    k0_bench::problem problem;
    buffer a, b, c, d;
    std::vector<float> pristine, production, actual;

    explicit device_problem(const k0_bench::workload& workload)
        : name(workload.name), problem(workload), a(problem.a.size() * sizeof(problem.a.front())),
          b(problem.b.size() * sizeof(problem.b.front())),
          c(problem.c.size() * sizeof(problem.c.front())),
          d(problem.expected.size() * sizeof(problem.expected.front())),
          pristine(problem.expected.size(), k0_bench::unwritten),
          production(problem.expected.size()), actual(problem.expected.size()) {
        a.upload(problem.a.data());
        b.upload(problem.b.data());
        c.upload(problem.c.data());
        problem.args.a = reinterpret_cast<std::uintptr_t>(a.address);
        problem.args.b = reinterpret_cast<std::uintptr_t>(b.address);
        problem.args.c = reinterpret_cast<std::uintptr_t>(c.address);
        problem.args.d = reinterpret_cast<std::uintptr_t>(d.address);
        problem.args.groups = k1_bench::workgroups(problem.args);
    }

    void compare(std::string_view implementation, std::string_view reference,
                 const std::vector<float>& observed, const std::vector<float>& expected) const {
        const auto diff = std::mismatch(observed.begin(), observed.end(), expected.begin());
        if (diff.first != observed.end())
            throw std::runtime_error(std::string(name) + ": " + std::string(implementation)
                                     + " differs from " + std::string(reference) + " at output slot "
                                     + std::to_string(diff.first - observed.begin()) + ", got "
                                     + std::to_string(*diff.first) + ", expected " + std::to_string(*diff.second));
    }
};

using problems = std::deque<device_problem>;

struct matrix_layouts {
    std::vector<std::int64_t> leading_dimensions, batch_strides;

    void add(std::uint32_t leading_dimension, std::uint32_t batch_stride) {
        leading_dimensions.push_back(leading_dimension);
        batch_strides.push_back(batch_stride);
    }
};

struct production_gemm {
    std::optional<buffer> workspace, user_arguments;
    hipblaslt_ext::GroupedGemm gemm;

    production_gemm(const launch_context& hip, const problems& data)
        : gemm(hip.handle, HIPBLAS_OP_T, HIPBLAS_OP_T, HIP_R_16F, HIP_R_16F,
               HIP_R_32F, HIP_R_32F, HIPBLAS_COMPUTE_32F) {
        // Transposed column-major views preserve the physical A and B buffers used by K1.
        hipblaslt_ext::GemmProblemType type(HIPBLAS_OP_T, HIPBLAS_OP_T, HIP_R_16F, HIP_R_16F,
                                           HIP_R_32F, HIP_R_32F, HIPBLAS_COMPUTE_32F);
        std::vector<std::int64_t> m, n, k, batches;
        matrix_layouts a, b, c, d;
        std::vector<hipblaslt_ext::GemmEpilogue> epilogues(data.size());
        std::vector<hipblaslt_ext::GemmInputs> inputs;
        inputs.reserve(data.size());
        for (const auto& item : data) {
            const auto& args = item.problem.args;
            m.push_back(args.m);
            n.push_back(args.n);
            k.push_back(args.k);
            batches.push_back(args.batches);
            a.add(args.stride_a, args.batch_a);
            b.add(args.stride_b, args.batch_b);
            c.add(args.stride_c, args.batch_c);
            d.add(args.stride_d, args.batch_d);
            auto& input = inputs.emplace_back();
            input.setA(item.a.address);
            input.setB(item.b.address);
            input.setC(item.c.address);
            input.setD(item.d.address);
            input.setAlpha(&args.alpha);
            input.setBeta(&args.beta);
        }
        check(gemm.setProblem(m, n, k, batches, a.leading_dimensions, b.leading_dimensions,
                              c.leading_dimensions, d.leading_dimensions, a.batch_strides, b.batch_strides,
                              c.batch_strides, d.batch_strides, epilogues, inputs, type),
              "configure installed hipBLASLt grouped GEMM");

        constexpr std::uint64_t workspace_limit = 128 * 1024 * 1024;
        hipblaslt_ext::GemmPreference preference;
        preference.setMaxWorkspaceBytes(workspace_limit);
        std::vector<hipblasLtMatmulHeuristicResult_t> choices;
        check(gemm.algoGetHeuristic(1, preference, choices), "query installed hipBLASLt grouped GEMM");
        if (choices.size() != 1 || choices.front().state != HIPBLAS_STATUS_SUCCESS
            || choices.front().workspaceSize > workspace_limit)
            throw std::runtime_error("No installed hipBLASLt solution for this grouped workload");
        auto& choice = choices.front();
        workspace.emplace(choice.workspaceSize);
        gemm.setMaxWorkspaceBytes(choice.workspaceSize);
        std::vector<hipblaslt_ext::UserArguments> records(data.size());
        check(gemm.getDefaultValueForDeviceUserArguments(records.data()),
              "pack installed hipBLASLt device user arguments");
        user_arguments.emplace(records.size() * sizeof(records.front()));
        user_arguments->upload(records.data());
        check(gemm.initialize(choice.algo, workspace->address, true, hip.stream),
              "prepare installed hipBLASLt grouped GEMM");
        int version{};
        std::array<char, 128> revision{};
        check(hipblasLtGetVersion(hip.handle, &version), "read hipBLASLt version");
        check(hipblasLtGetGitRevision(hip.handle, revision.data()), "read hipBLASLt revision");
        std::cout << "hipblaslt\t" << version << '\t' << revision.data() << '\t'
                  << hipblaslt_ext::getIndexFromAlgo(choice.algo) << '\t'
                  << gemm.getSolutionName() << '\t' << gemm.getKernelName() << '\t'
                  << workspace_limit << '\t' << choice.workspaceSize << '\n';
    }

    void launch(hipStream_t stream) {
        check(gemm.run(user_arguments->address, stream), "launch installed hipBLASLt grouped GEMM");
    }
};

using k1_bench::catalog_d_guard_bytes;
constexpr std::byte catalog_d_guard{0xa5};

std::vector<std::byte> guard_catalog_bytes(std::span<const std::byte> payload) {
    std::vector<std::byte> bytes(payload.size() + 2 * catalog_d_guard_bytes, catalog_d_guard);
    std::ranges::copy(payload, bytes.begin() + catalog_d_guard_bytes);
    return bytes;
}

struct grouped_kernel {
    const std::size_t record_guard_bytes;
    buffer records;
    k1_bench::launch_args args;
    const std::size_t packet_size;
    const unsigned dispatch_groups;

    explicit grouped_kernel(const k1_bench::grouped_launch& launch, unsigned prefix_groups = 0)
        : record_guard_bytes(launch.packet_format == k1_bench::argument_packet::release_v2 ||
                             launch.packet_format == k1_bench::argument_packet::scaled_fp8
                                 ? catalog_d_guard_bytes : 0),
          records(launch.records.size() + 2 * record_guard_bytes),
          args(launch.arguments(reinterpret_cast<std::uintptr_t>(records.address) + record_guard_bytes)),
          packet_size(k1_bench::packet_bytes(launch.packet_format)),
          dispatch_groups(prefix_groups ? prefix_groups : launch.groups) {
        if (record_guard_bytes)
            records.upload(guard_catalog_bytes(launch.records).data());
        else
            records.upload(launch.records.data());
    }

    void verify_records(std::span<const std::byte> expected) const {
        std::vector<std::byte> observed(records.bytes);
        records.download(observed.data());
        const std::span<const std::byte> bytes(observed);
        if (!std::ranges::equal(bytes.subspan(record_guard_bytes, expected.size()), expected))
            throw std::runtime_error("catalog GEMM modified its argument records");
        const auto intact = [](std::byte byte) { return byte == catalog_d_guard; };
        if (!std::ranges::all_of(bytes.first(record_guard_bytes), intact) ||
            !std::ranges::all_of(bytes.last(record_guard_bytes), intact))
            throw std::runtime_error("catalog GEMM modified its argument record guards");
    }

    void launch(hipStream_t stream, hipFunction_t function, unsigned threads,
                const char* operation = "launch LLVM K1") {
        const auto submit = [&](void* packet) {
            auto bytes = packet_size;
            void* extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, packet,
                          HIP_LAUNCH_PARAM_BUFFER_SIZE, &bytes, HIP_LAUNCH_PARAM_END};
            check(hipExtModuleLaunchKernel(function, dispatch_groups * threads, 1, 1, threads, 1, 1,
                                           0, stream, nullptr, extra, nullptr, nullptr, 0), operation);
        };
        if (packet_size == sizeof(k1_bench::scaled_fp8_launch_args)) {
            k1_bench::scaled_fp8_launch_args scaled{args};
            submit(&scaled);
        } else {
            submit(&args);
        }
    }
};

struct timing_events {
    hipEvent_t start{}, stop{};
    ~timing_events() {
        if (start) (void)hipEventDestroy(start);
        if (stop) (void)hipEventDestroy(stop);
    }
};

std::size_t sample_index(std::size_t round, std::size_t position, std::size_t count, bool balanced) {
    if (!balanced)
        return (round + position) % count;
    if (count % 2 && (round / count) % 2)
        position = count - position - 1;
    const auto offset = position % 2 ? (position + 1) / 2 : count - position / 2;
    return (round + offset) % count;
}

using catalog_output_format = tensilelite::codegen::k0_output_format;

std::vector<std::byte> catalog_output_values(std::span<const float> values, catalog_output_format format) {
    if (format == catalog_output_format::f32) {
        const auto bytes = std::as_bytes(values);
        return {bytes.begin(), bytes.end()};
    }

    std::vector<std::byte> bytes(values.size() * sizeof(std::uint16_t));
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto value = k0_bench::encode_narrow(values[i], format);
        std::memcpy(bytes.data() + i * sizeof(value), &value, sizeof(value));
    }
    return bytes;
}

struct catalog_record {
    k0_bench::problem problem;
    std::optional<k0_bench::epilogue_fixture> output;
    k0_bench::launch_args args;
    const std::size_t offset_a, offset_b;
    std::vector<std::byte> expected, pristine, observed;
    buffer a, b, c, d, scale, bias;

    catalog_record(const k0_bench::workload& workload, const k1_bench::catalog_profile& selection,
                   bool writer, unsigned index, bool device_alpha = false,
                   bool keep_zero_device_operands = false)
        : problem([&] {
            k0_bench::problem data(workload);
            k0_bench::pack_operands(data, workload, selection.operands);
            if (selection.bf16_matrices)
                k0_bench::encode_bf16_inputs(data);
            // Both products are absent when alpha and beta are zero.
            if (workload.alpha == 0 && workload.beta == 0)
                for (auto& value : data.expected)
                    if (value != k0_bench::unwritten) value = 0.0f;
            return data;
          }()),
          output(selection.packet == k1_bench::argument_packet::full && selection.use_epilogue
              ? std::optional<k0_bench::epilogue_fixture>(
                    std::in_place, problem,
                    k1_bench::grouped_activations[index % k1_bench::grouped_activations.size()],
                    index % 2 == 0 ? catalog_output_format::f32 :
                        selection.bf16_matrices ? catalog_output_format::bf16 : catalog_output_format::f16,
                    0, 0, index)
              : std::nullopt),
          args(problem.args),
          offset_a(workload.shift_a * sizeof(std::uint16_t) + (writer ? selection.writer_slack.prefix : 0)),
          offset_b(workload.shift_b * sizeof(std::uint16_t) + (writer ? selection.writer_slack.prefix : 0)),
          expected(guard_output(output ? output->expected : problem.expected, selection.output_format())),
          pristine(guard_output(std::vector<float>(problem.expected.size(), k0_bench::unwritten), selection.output_format())),
          observed(expected.size()),
          a(problem.a.size() * sizeof(problem.a[0]) + offset_a + (writer ? selection.writer_slack.suffix : 0)),
          b(problem.b.size() * sizeof(problem.b[0]) + offset_b + (writer ? selection.writer_slack.suffix : 0)),
          c(problem.c.size() * (selection.output_format() == catalog_output_format::f32
              ? sizeof(float) : sizeof(std::uint16_t))),
          d(expected.size()),
          scale(device_alpha ? sizeof(float) : output ? output->scale.size() * sizeof(output->scale[0]) : 0),
          bias(!output ? 0 : output->args.bias_type != 0 ? output->half_bias.size() * sizeof(output->half_bias[0])
                                                        : output->bias.size() * sizeof(output->bias[0])) {
        upload_operand(a, problem.a, offset_a);
        upload_operand(b, problem.b, offset_b);
        const auto c_values = catalog_output_values(problem.c, selection.output_format());
        c.upload(c_values.data());
        // The host must supply A/B when alpha is a device value it cannot read.
        const bool reads_operands = args.k && (args.alpha != 0 || (device_alpha && keep_zero_device_operands));
        args.a = reads_operands ? reinterpret_cast<std::uintptr_t>(a.address) + offset_a : 0;
        args.b = reads_operands ? reinterpret_cast<std::uintptr_t>(b.address) + offset_b : 0;
        args.c = args.beta != 0 ? reinterpret_cast<std::uintptr_t>(c.address) : 0;
        args.d = reinterpret_cast<std::uintptr_t>(d.address) + catalog_d_guard_bytes;
        if (device_alpha) {
            scale.upload(&args.alpha);
            auto epilogue = k0_bench::read_epilogue(args);
            epilogue.scale = reinterpret_cast<std::uintptr_t>(scale.address);
            k0_bench::store_epilogue(args, epilogue);
            // A correct launch uses the uploaded scalar even when the host alpha differs.
            args.alpha = 55.0f;
        } else if (output) {
            if (scale.address)
                scale.upload(output->scale.data());
            if (output->args.bias_type != 0)
                bias.upload(output->half_bias.data());
            else
                bias.upload(output->bias.data());
            output->args.scale = reinterpret_cast<std::uintptr_t>(scale.address);
            output->args.bias = reinterpret_cast<std::uintptr_t>(bias.address);
            k0_bench::store_epilogue(args, output->args);
        }
    }

    static void upload_operand(const buffer& device, std::span<const std::uint16_t> values, std::size_t offset) {
        if (device.bytes == values.size_bytes()) {
            device.upload(values.data());
            return;
        }
        std::vector<std::byte> storage(device.bytes);
        std::ranges::copy(std::as_bytes(values), storage.begin() + offset);
        device.upload(storage.data());
    }

    static std::vector<std::byte> guard_output(std::span<const float> values, catalog_output_format format) {
        return guard_catalog_bytes(catalog_output_values(values, format));
    }
};

void reset_catalog_output(std::deque<catalog_record>& records) {
    for (auto& record : records)
        record.d.upload(record.pristine.data());
}

void verify_catalog_output_record(std::string_view arm, std::string_view route_name, std::size_t index,
                                  const buffer& d, std::span<std::byte> observed,
                                  std::span<const std::byte> expected) {
    d.download(observed.data());
    const auto diff = std::ranges::mismatch(observed, expected);
    if (diff.in1 != observed.end() || diff.in2 != expected.end())
        throw std::runtime_error(std::string(arm) + " " + std::string(route_name) +
            " D or allocation guard mismatch at record " +
            std::to_string(index) + ", byte " +
            std::to_string(diff.in1 - observed.begin()));
}

std::size_t verify_catalog_output(std::string_view arm, std::string_view route_name,
                                  std::deque<catalog_record>& records,
                                  const k1_bench::grouped_launch& layout, grouped_kernel& dispatch,
                                  unsigned launched_prefix_records = 0) {
    dispatch.verify_records(layout.records);
    std::size_t cells = 0;
    for (std::size_t index = 0; index < records.size(); ++index) {
        auto& record = records[index];
        const bool launched = !launched_prefix_records || index < launched_prefix_records;
        verify_catalog_output_record(arm, route_name, index, record.d, record.observed,
                                     launched ? record.expected : record.pristine);
        if (launched)
            cells += std::size_t{record.args.m} * record.args.n * record.args.batches;
    }
    return cells;
}

void launch_catalog_kernel(hipStream_t stream, hipFunction_t function, unsigned threads,
                           std::string_view arm, std::string_view route_name, grouped_kernel& dispatch) {
    const auto context = " catalog GEMM for " + std::string(arm) + " " + std::string(route_name);
    dispatch.launch(stream, function, threads, ("launch" + context).c_str());
    check(hipStreamSynchronize(stream), ("synchronize" + context).c_str());
}

std::size_t verify_catalog_launch(hipStream_t stream, hipFunction_t function, unsigned threads,
                                  std::string_view arm, std::string_view route_name,
                                  std::deque<catalog_record>& records,
                                  const k1_bench::grouped_launch& layout, grouped_kernel& dispatch,
                                  unsigned launched_prefix_records = 0) {
    reset_catalog_output(records);
    launch_catalog_kernel(stream, function, threads, arm, route_name, dispatch);
    return verify_catalog_output(arm, route_name, records, layout, dispatch, launched_prefix_records);
}

void verify_catalog_cases(hipStream_t stream, hipFunction_t function, const k1_bench::catalog_profile& selection,
                          std::uint32_t workgroup_word, bool writer) {
    const std::string_view arm = writer ? "original" : "llvm";
    const auto verified = selection.packet == k1_bench::argument_packet::compact
        ? "compact_verified" : "free64_verified";
    for (const auto workloads : selection.cases) {
        std::deque<catalog_record> records;
        std::vector<k0_bench::launch_args> inputs;
        for (const auto& workload : workloads) {
            const auto& record = records.emplace_back(workload, selection, writer,
                                                      static_cast<unsigned>(records.size()));
            inputs.push_back(record.args);
        }
        for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
            const std::string_view route_name = route == k1_bench::route::packed ? "packed" : "external";
            const k1_bench::grouped_launch layout(inputs, route, selection.tile, selection.packet);
            grouped_kernel dispatch(layout);
            dispatch.args.mapping = workgroup_word;
            const auto cells = verify_catalog_launch(stream, function, selection.threads, arm, route_name,
                                                      records, layout, dispatch);
            std::cout << verified << '\t' << arm << '\t' << route_name << '\t'
                      << records.size() << '\t' << dispatch.args.workgroups << '\t' << cells << '\n';
        }
    }
}

enum class catalog_mode { gfx90a_full, gfx90a_compact, gfx90a_16x64_hhs_compact, gfx942_compact };

int run_catalog(int argc, char** argv, catalog_mode mode) {
    const bool compact = mode != catalog_mode::gfx90a_full;
    const bool gfx942 = mode == catalog_mode::gfx942_compact;
    const bool mi210_16x64 = mode == catalog_mode::gfx90a_16x64_hhs_compact;
    const auto cd_index = mode == catalog_mode::gfx90a_compact ? 3 : 4;
    const auto first_image = mi210_16x64 ? 3 : cd_index + 1;
    if (argc != first_image + 4 || std::string_view(argv[2]) != "verify") {
        if (mi210_16x64)
            throw std::invalid_argument(
                "expected --gfx90a-16x64-hhs-compact verify ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL");
        if (gfx942)
            throw std::invalid_argument(
                "expected --gfx942-compact verify 4 f16|f32 ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL");
        if (compact)
            throw std::invalid_argument(
                "expected --gfx90a-compact verify f16|f32 ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL");
        throw std::invalid_argument(
            "expected --gfx90a-free64 verify 86|90 f16|f32 ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL");
    }
    const std::string_view cd = mi210_16x64 ? "f16" : argv[cd_index];
    const auto selection = mi210_16x64 ? std::optional{k1_bench::gfx90a_16x64_hhs_compact}
        : gfx942 ? k1_bench::find_gfx942_compact_profile(argv[3], cd)
        : compact ? k1_bench::find_compact_profile(cd) : k1_bench::find_free64_profile(argv[3], cd);
    if (!selection) {
        if (gfx942)
            throw std::invalid_argument("gfx942-compact requires row 4 and C/D f16 or f32");
        throw std::invalid_argument(compact ? "gfx90a-compact requires C/D f16 or f32"
                                            : "gfx90a-free64 requires row 86 or 90 and C/D f16 or f32");
    }
    if (std::string_view(argv[first_image + 1]).empty() || std::string_view(argv[first_image + 3]).empty()) {
        if (mi210_16x64)
            throw std::invalid_argument("gfx90a-16x64-hhs-compact requires both kernel symbols");
        if (gfx942)
            throw std::invalid_argument("gfx942-compact requires both kernel symbols");
        throw std::invalid_argument(compact ? "gfx90a-compact requires both kernel symbols"
                                            : "gfx90a-free64 requires both kernel symbols");
    }

    check(hipSetDevice(0), "select catalog device");
    hipDeviceProp_t properties{};
    check(hipGetDeviceProperties(&properties, 0), "read catalog device");
    const auto arch = std::string_view(properties.gcnArchName);
    const std::string_view target = selection->architecture == tensilelite::kernel::target::gfx942 ? "gfx942" : "gfx90a";
    if (arch.substr(0, arch.find(':')) != target)
        throw std::runtime_error("catalog verification requires " + std::string(target));
    const auto workgroup_word = selection->workgroup_word(static_cast<unsigned>(properties.multiProcessorCount));
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << properties.name << '\t' << arch << '\t'
              << properties.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';
    if (mi210_16x64)
        std::cout << "gfx90a_16x64_profile\t138\tf16\tcompact\t" << workgroup_word << '\n';
    else if (gfx942)
        std::cout << "compact_profile\t" << argv[3] << '\t' << cd << '\t' << workgroup_word << '\n';
    else if (compact)
        std::cout << "compact_profile\t2\t" << cd << '\n';
    else
        std::cout << "free64_profile\t" << argv[3] << '\t' << argv[4] << '\n';

    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create catalog stream");
    const auto verify = [&](const char* image, const char* symbol, bool writer) {
        auto& module = hip.modules.emplace_back();
        check(hipModuleLoad(&module, image), "load catalog code object");
        hipFunction_t function{};
        check(hipModuleGetFunction(&function, module, symbol), "look up catalog symbol");
        verify_catalog_cases(hip.stream, function, *selection, workgroup_word, writer);
    };
    verify(argv[first_image], argv[first_image + 1], true);
    verify(argv[first_image + 2], argv[first_image + 3], false);
    return 0;
}

struct register128_launch {
    k1_bench::grouped_launch layout;
    grouped_kernel dispatch;

    register128_launch(std::span<const k0_bench::launch_args> inputs, k1_bench::route route,
                       const k1_bench::catalog_profile& profile, std::uint32_t workgroup_word,
                       unsigned prefix_groups, bool device_alpha)
        : layout(inputs, route, profile.tile, profile.packet),
          dispatch(layout, prefix_groups) {
        dispatch.args.mapping = workgroup_word;
        dispatch.args.gsu |= profile.stagger_word << 16;
        if (device_alpha)
            dispatch.args.gsu |= 1u << 11;
    }

    std::string_view route() const {
        return layout.argument_route == k1_bench::route::packed ? "packed" : "external";
    }
};

struct register128_trial {
    const k1_bench::register128_case& fixture;
    std::deque<catalog_record> records;
    std::deque<register128_launch> launches;

    register128_trial(const k1_bench::register128_case& fixture,
                      const k1_bench::catalog_profile& profile, std::uint32_t workgroup_word)
        : fixture(fixture) {
        std::vector<k0_bench::launch_args> inputs;
        auto records_profile = profile;
        records_profile.use_epilogue |= fixture.mixed_epilogue;
        for (const auto& workload : fixture.workloads)
            inputs.push_back(records.emplace_back(workload, records_profile, true,
                                                  static_cast<unsigned>(records.size()), fixture.device_alpha,
                                                  fixture.keep_zero_device_operands).args);
        const auto prefix_groups = k1_bench::register128_prefix_groups(fixture, inputs, profile);
        for (const auto route : {k1_bench::route::packed, k1_bench::route::external})
            launches.emplace_back(inputs, route, profile, workgroup_word, prefix_groups, fixture.device_alpha);
    }
};

struct register128_comparison {
    std::span<const char* const> arms;
    std::string_view arguments;
    std::string_view image_count;
    std::string_view round_multiple;
    std::string_view sample_order;
    std::size_t order_cycle;
    std::size_t default_rounds;
    std::size_t (*arm_at)(std::size_t round, std::size_t position);
    bool verify_timed_samples = false;
    bool verify_only = false;
    std::optional<std::uint32_t> fixed_workgroup_word{};
};

constexpr std::array gridbased_names{"native", "llvm"};
constexpr register128_comparison gridbased_comparison{
    gridbased_names, " NATIVE NATIVE_SYMBOL LLVM LLVM_SYMBOL", "two", "two",
    "alternating-native-llvm", 2, 20, nullptr, true,
};

constexpr auto gfx1250_row0_hhs_comparison = [] {
    auto comparison = gridbased_comparison;
    comparison.verify_only = true;
    return comparison;
}();

constexpr auto gfx950_release_v2_comparison = [] {
    auto comparison = gridbased_comparison;
    comparison.verify_only = true;
    comparison.fixed_workgroup_word = k1_bench::gfx950_release_v2.kernel.workgroup_word(0);
    return comparison;
}();

constexpr std::array register128_three_names{"original", "scalar", "wide"};
constexpr std::array register128_four_names{"original", "scalar", "b-only", "a+b"};
constexpr std::array register128_five_names{"original", "scalar", "a-only", "b-only", "a+b"};
static_assert(register128_four_names.size() == k1_bench::register128_four_arm_count);
static_assert(register128_five_names.size() == k1_bench::register128_five_arm_count);
constexpr register128_comparison register128_three{
    register128_three_names, " ORIGINAL ORIGINAL_SYMBOL SCALAR SCALAR_SYMBOL WIDE WIDE_SYMBOL",
    "three", "six", "all-six-permutations", 6, 18, nullptr,
};
constexpr std::array mi210_lds_names{"native", "default", "single-bank"};
constexpr auto mi210_lds_comparison = [] {
    auto comparison = register128_three;
    comparison.arms = mi210_lds_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL SINGLE_BANK SINGLE_BANK_SYMBOL";
    comparison.verify_timed_samples = true;
    return comparison;
}();
constexpr std::array gfx942_row281_paired_names{"native", "default", "paired-read128"};
constexpr auto gfx942_row281_paired_comparison = [] {
    auto comparison = mi210_lds_comparison;
    comparison.arms = gfx942_row281_paired_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL PAIRED_READ128 PAIRED_READ128_SYMBOL";
    return comparison;
}();

constexpr std::array gfx942_row245_paired_names{"native", "paired-read128", "offset32"};
constexpr auto gfx942_row245_paired_comparison = [] {
    auto comparison = gfx942_row281_paired_comparison;
    comparison.arms = gfx942_row245_paired_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL PAIRED PAIRED_SYMBOL OFFSET32 OFFSET32_SYMBOL";
    return comparison;
}();

constexpr std::array gfx942_row399_paired_names{"native", "paired-read128"};
constexpr auto gfx942_row399_paired_comparison = [] {
    auto comparison = gridbased_comparison;
    comparison.arms = gfx942_row399_paired_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL PAIRED PAIRED_SYMBOL";
    return comparison;
}();

constexpr std::array register128_rotation_names{"native", "pgr2-ab", "pgr2-ab-rotate"};
constexpr auto register128_rotation = [] {
    auto comparison = register128_three;
    comparison.arms = register128_rotation_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL AB AB_SYMBOL ROTATE ROTATE_SYMBOL";
    return comparison;
}();
constexpr register128_comparison register128_four{
    register128_four_names, " ORIGINAL ORIGINAL_SYMBOL SCALAR SCALAR_SYMBOL B_ONLY B_ONLY_SYMBOL AB AB_SYMBOL",
    "four", "twelve", "four-arm-12-round-cycle", k1_bench::register128_four_round_cycle,
    k1_bench::register128_four_round_cycle, k1_bench::register128_four_arm_at,
};
constexpr std::array gfx942_row281_offset_names{"native", "paired-read128", "offset32", "offset32-unroll"};
constexpr auto gfx942_row281_offset_comparison = [] {
    auto comparison = register128_four;
    comparison.arms = gfx942_row281_offset_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL PAIRED PAIRED_SYMBOL OFFSET32 OFFSET32_SYMBOL UNROLL UNROLL_SYMBOL";
    comparison.verify_timed_samples = true;
    return comparison;
}();
constexpr std::array mi210_lds_write64_names{"native", "default", "single-bank", "write64"};
constexpr auto mi210_lds_write64_comparison = [] {
    auto comparison = register128_four;
    comparison.arms = mi210_lds_write64_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL SINGLE_BANK SINGLE_BANK_SYMBOL WRITE64 WRITE64_SYMBOL";
    comparison.verify_timed_samples = true;
    return comparison;
}();

constexpr std::array mi210_lds_wide_a_names{"native", "default", "write64", "wide-a"};
constexpr auto mi210_lds_wide_a_comparison = [] {
    auto comparison = mi210_lds_write64_comparison;
    comparison.arms = mi210_lds_wide_a_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL WRITE64 WRITE64_SYMBOL WIDE_A WIDE_A_SYMBOL";
    return comparison;
}();

constexpr std::array mi210_lds_k_major_b_names{"native", "default", "wide-a", "k-major-b"};
constexpr auto mi210_lds_k_major_b_comparison = [] {
    auto comparison = mi210_lds_write64_comparison;
    comparison.arms = mi210_lds_k_major_b_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL WIDE_A WIDE_A_SYMBOL K_MAJOR_B K_MAJOR_B_SYMBOL";
    return comparison;
}();

constexpr std::array mi210_lds_paired_read128_names{"native", "default", "k-major-b", "paired-read128"};
constexpr auto mi210_lds_paired_read128_comparison = [] {
    auto comparison = mi210_lds_k_major_b_comparison;
    comparison.arms = mi210_lds_paired_read128_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL K_MAJOR_B K_MAJOR_B_SYMBOL"
                           " PAIRED_READ128 PAIRED_READ128_SYMBOL";
    return comparison;
}();

constexpr std::array mi210_lds_paired_offset32_names{"native", "default", "paired-read128", "paired-offset32"};
constexpr auto mi210_lds_paired_offset32_comparison = [] {
    auto comparison = mi210_lds_paired_read128_comparison;
    comparison.arms = mi210_lds_paired_offset32_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL PAIRED_READ128 PAIRED_READ128_SYMBOL"
                           " PAIRED_OFFSET32 PAIRED_OFFSET32_SYMBOL";
    return comparison;
}();

constexpr std::array mi210_lds_unrolled_offset32_names{"native", "default", "paired-offset32", "unrolled-offset32"};
constexpr auto mi210_lds_unrolled_offset32_comparison = [] {
    auto comparison = mi210_lds_paired_offset32_comparison;
    comparison.arms = mi210_lds_unrolled_offset32_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL PAIRED_OFFSET32 PAIRED_OFFSET32_SYMBOL"
                           " UNROLLED_OFFSET32 UNROLLED_OFFSET32_SYMBOL";
    return comparison;
}();

constexpr std::array mi210_lds_fragment_phi_names{"native", "default", "unrolled-offset32", "fragment-phi"};
constexpr auto mi210_lds_fragment_phi_comparison = [] {
    auto comparison = mi210_lds_unrolled_offset32_comparison;
    comparison.arms = mi210_lds_fragment_phi_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL UNROLLED_OFFSET32 UNROLLED_OFFSET32_SYMBOL"
                           " FRAGMENT_PHI FRAGMENT_PHI_SYMBOL";
    return comparison;
}();

constexpr std::array mi210_lds_rotate_queue_names{"native", "default", "fragment-phi", "rotate-queue"};
constexpr auto mi210_lds_rotate_queue_comparison = [] {
    auto comparison = mi210_lds_fragment_phi_comparison;
    comparison.arms = mi210_lds_rotate_queue_names;
    comparison.arguments = " NATIVE NATIVE_SYMBOL DEFAULT DEFAULT_SYMBOL FRAGMENT_PHI FRAGMENT_PHI_SYMBOL"
                           " ROTATE_QUEUE ROTATE_QUEUE_SYMBOL";
    return comparison;
}();

constexpr register128_comparison register128_five{
    register128_five_names, " ORIGINAL ORIGINAL_SYMBOL SCALAR SCALAR_SYMBOL A_ONLY A_ONLY_SYMBOL B_ONLY B_ONLY_SYMBOL AB AB_SYMBOL",
    "five", "twenty", "five-arm-20-round-cycle", k1_bench::register128_five_round_cycle,
    k1_bench::register128_five_round_cycle, k1_bench::register128_five_arm_at,
};

hipFunction_t load_grouped_comparison(launch_context& hip, std::string_view arm,
                                      const char* image, const char* symbol, bool print_loaded) {
    auto& module = hip.modules.emplace_back();
    const std::string description = std::string(arm) + " grouped experiment";
    check(hipModuleLoad(&module, image), ("load " + description + " image").c_str());
    hipFunction_t function{};
    check(hipModuleGetFunction(&function, module, symbol), ("look up " + description + " symbol").c_str());
    if (print_loaded)
        std::cout << "module_loaded\t" << arm << '\t' << image << '\t' << symbol << '\n';
    return function;
}

int run_register128(int argc, char** argv, const k1_bench::register128_experiment& experiment,
                    const register128_comparison& comparison = register128_three) {
    const std::string usage = "expected " + std::string(argv[1]) +
        (comparison.verify_only ? " verify" : " verify|time") + std::string(comparison.arguments) +
        (comparison.verify_only ? "" : " [WARMUPS ROUNDS LAUNCHES]");
    const auto arms = comparison.arms;
    const auto parameter_end = 3 + 2 * static_cast<int>(arms.size());
    const bool custom_timing = argc == parameter_end + 3;
    if (argc != parameter_end && !custom_timing)
        throw std::invalid_argument(usage);
    const std::string_view mode = argv[2];
    const bool timed = mode == "time";
    if ((comparison.verify_only && timed) || (!timed && mode != "verify") || (!timed && custom_timing))
        throw std::invalid_argument(usage);
    for (int i = 3; i < parameter_end; ++i)
        if (std::string_view(argv[i]).empty())
            throw std::invalid_argument("register128 requires " + std::string(comparison.image_count) +
                                        " images and all kernel symbols");

    const auto number = [](std::string_view value) {
        unsigned result{};
        const auto end = value.data() + value.size();
        const auto [last, error] = std::from_chars(value.data(), end, result);
        if (error != std::errc{} || last != end)
            throw std::invalid_argument("warmups, rounds and launches require unsigned integers");
        return result;
    };
    const auto warmups = custom_timing ? number(argv[parameter_end]) : 6u;
    const auto rounds = custom_timing ? number(argv[parameter_end + 1]) : comparison.default_rounds;
    const auto launches_per_sample = custom_timing ? number(argv[parameter_end + 2]) : 20u;
    const auto order_cycle = comparison.order_cycle;
    if (timed && (rounds < order_cycle || rounds % order_cycle || !launches_per_sample))
        throw std::invalid_argument("use a positive multiple of " + std::string(comparison.round_multiple) +
                                    " rounds and at least one launch per sample");

    check(hipSetDevice(0), "select register128 device");
    hipDeviceProp_t props{};
    check(hipGetDeviceProperties(&props, 0), "read register128 device");
    const std::string_view arch = props.gcnArchName;
    if (arch.substr(0, arch.find(':')) != experiment.target)
        throw std::runtime_error("register128 comparison requires " + std::string(experiment.target));
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << props.name << '\t' << arch << '\t'
              << props.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';
    const auto& profile = experiment.kernel;
    const auto mapping = comparison.fixed_workgroup_word.value_or(
        profile.workgroup_word(static_cast<unsigned>(props.multiProcessorCount)));
    const auto packed_bytes = profile.packet == k1_bench::argument_packet::compact
        ? k1_bench::compact_packed_bytes : k1_bench::packed_layout.size;
    std::cout << experiment.profile_label << '\t' << experiment.source_row << '\t' << mapping
              << '\t' << k1_bench::packet_bytes(profile.packet) << '\t' << packed_bytes
              << '\t' << k1_bench::external_layout.stride << '\n';

    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create grouped experiment stream");
    std::array<hipFunction_t, register128_five_names.size()> functions{};
    for (std::size_t arm = 0; arm < arms.size(); ++arm)
        functions[arm] = load_grouped_comparison(hip, arms[arm], argv[3 + 2 * arm], argv[4 + 2 * arm],
                                                 comparison.verify_only);

    std::deque<register128_trial> trials;
    for (const auto& fixture : experiment.cases)
        trials.emplace_back(fixture, profile, mapping);
    std::ostringstream pending_verification;
    auto& verification = comparison.verify_only ? static_cast<std::ostream&>(pending_verification) : std::cout;
    const auto verify = [&](std::string_view phase) {
        for (auto& trial : trials)
            for (auto& launch : trial.launches)
                for (std::size_t arm = 0; arm < arms.size(); ++arm) {
                    const auto cells = verify_catalog_launch(hip.stream, functions[arm], profile.threads, arms[arm],
                        launch.route(), trial.records, launch.layout, launch.dispatch, trial.fixture.launched_prefix_records);
                    verification << phase << '\t' << trial.fixture.name << '\t' << launch.route() << '\t' << arms[arm]
                              << '\t' << trial.records.size() << '\t' << launch.dispatch.dispatch_groups << '\t' << cells << '\n';
                }
    };
    verify("verified");
    if (comparison.verify_only)
        std::cout << pending_verification.str();
    std::cout << "verification_complete\n";
    if (!timed)
        return 0;

    const auto warmup_start = comparison.arm_at ? (order_cycle - warmups % order_cycle) % order_cycle : 0;
    const auto sample_arm = [&](std::size_t round, std::size_t position) {
        return comparison.arm_at ? comparison.arm_at(round, position)
                                 : sample_index(round, position, arms.size(), true);
    };
    std::cout << "sample-order\t" << comparison.sample_order
              << "\nlaunches-per-sample\t" << launches_per_sample << '\n';
    std::ostringstream pending_samples;
    auto& sample_log = comparison.verify_timed_samples ? static_cast<std::ostream&>(pending_samples) : std::cout;
    timing_events events;
    check(hipEventCreate(&events.start), "create grouped start event");
    check(hipEventCreate(&events.stop), "create grouped stop event");
    for (auto& trial : trials) {
        if (!trial.fixture.time)
            continue;
        for (auto& launch : trial.launches) {
            const auto dispatch = [&](std::size_t arm) {
                launch.dispatch.launch(hip.stream, functions[arm], profile.threads, "launch timed grouped GEMM");
            };
            for (unsigned lap = 0; lap < warmups; ++lap)
                for (std::size_t position = 0; position < arms.size(); ++position)
                    dispatch(sample_arm(warmup_start + lap, position));
            check(hipStreamSynchronize(hip.stream), "finish grouped warmups");
            for (unsigned round = 0; round < rounds; ++round)
                for (std::size_t position = 0; position < arms.size(); ++position) {
                    const auto arm = sample_arm(round, position);
                    if (comparison.verify_timed_samples)
                        reset_catalog_output(trial.records);
                    check(hipEventRecord(events.start, hip.stream), "record grouped start event");
                    for (unsigned replay = 0; replay < launches_per_sample; ++replay)
                        dispatch(arm);
                    check(hipEventRecord(events.stop, hip.stream), "record grouped stop event");
                    check(hipEventSynchronize(events.stop), "finish grouped sample");
                    float ms{};
                    check(hipEventElapsedTime(&ms, events.start, events.stop), "read grouped elapsed time");
                    if (!std::isfinite(ms) || ms <= 0)
                        throw std::runtime_error("invalid grouped GEMM wall time");
                    if (comparison.verify_timed_samples)
                        verify_catalog_output(arms[arm], launch.route(), trial.records, launch.layout, launch.dispatch);
                    sample_log << "sample\t" << trial.fixture.name << '\t' << launch.route() << '\t' << round
                              << '\t' << position << '\t' << arms[arm] << '\t'
                              << std::setprecision(9) << 1000.0 * ms / launches_per_sample << '\n';
                }
        }
    }
    verify("postverified");
    std::cout << "postverification_complete\n";
    if (comparison.verify_timed_samples)
        std::cout << pending_samples.str();
    return 0;
}

void verify_fp8_row35_case(hipStream_t stream, const std::array<hipFunction_t, 2>& functions,
                          k1_bench::fp8_operand operand, std::array<unsigned, 4> shape,
                          std::ostringstream& receipts) {
    using k1_bench::fp8_fixture_inputs;
    constexpr auto geometry = k1_bench::fp8_32x16;
    constexpr auto scalar_values = k1_bench::fp8_row35_scales;
    constexpr auto padding = k1_bench::fp8_d_guard_elements;
    static_assert(padding * sizeof(std::uint16_t) == catalog_d_guard_bytes);
    const fp8_fixture_inputs input(operand, shape, geometry);
    const buffer a(input.a_bytes().size()), b(input.b_bytes().size());
    const buffer c(input.c.size() * sizeof(input.c[0])), scales(sizeof(scalar_values));
    a.upload(input.a_bytes().data());
    b.upload(input.b_bytes().data());
    c.upload(input.c.data());
    scales.upload(scalar_values.data());

    const std::vector<std::uint16_t> pristine(input.output_slots(),
        k0_bench::encode_narrow(k1_bench::fp8_output_sentinel, fp8_fixture_inputs::half));
    std::array expected{pristine, pristine};
    std::vector<std::uint16_t> observed(pristine.size());
    const auto output_bytes = pristine.size() * sizeof(pristine[0]);
    std::array<buffer, 2> outputs{buffer(output_bytes), buffer(output_bytes)};
    std::array records{input.args, input.args};
    std::array<k1_bench::scalar_ab_addresses, 2> pointers{};
    const auto scale_base = reinterpret_cast<std::uintptr_t>(scales.address);
    for (std::size_t i = 0; i < records.size(); ++i) {
        records[i].a = reinterpret_cast<std::uintptr_t>(a.address);
        records[i].b = reinterpret_cast<std::uintptr_t>(b.address);
        records[i].c = reinterpret_cast<std::uintptr_t>(c.address);
        records[i].d = reinterpret_cast<std::uintptr_t>(outputs[i].address) + catalog_d_guard_bytes;
        pointers[i] = {scale_base + 2*i*sizeof(float), scale_base + (2*i + 1)*sizeof(float)};
        const float alpha = (input.args.alpha * scalar_values[2*i]) * scalar_values[2*i + 1];
        for (const auto& point : input.output)
            expected[i][point.slot] = k0_bench::encode_narrow(alpha * point.dot + point.c*input.args.beta,
                                                             fp8_fixture_inputs::half);
    }

    const auto [m, n, k, batches] = shape;
    for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        const std::string_view name = route == k1_bench::route::packed ? "packed" : "external";
        const k1_bench::grouped_launch layout(records, route, {geometry.launch.rows, geometry.launch.columns},
                                               k1_bench::argument_packet::scaled_fp8, pointers);
        grouped_kernel dispatch(layout);
        dispatch.args.mapping = 0x4c010001u;
        for (std::size_t arm = 0; arm < functions.size(); ++arm) {
            for (auto& d : outputs)
                d.upload(pristine.data());
            const auto label = gridbased_names[arm];
            launch_catalog_kernel(stream, functions[arm], geometry.launch.threads, label, name, dispatch);
            dispatch.verify_records(layout.records);
            for (std::size_t i = 0; i < outputs.size(); ++i)
                verify_catalog_output_record(label, name, i, outputs[i], std::as_writable_bytes(std::span(observed)),
                                             std::as_bytes(std::span(expected[i])));
            receipts << "verified\t" << m << 'x' << n << 'x' << k << '\t' << batches << '\t'
                     << name << '\t' << label << '\t' << dispatch.dispatch_groups << '\t'
                     << 2 * input.output.size() << '\n';
        }
    }
}

int run_fp8_row35(int argc, char** argv, k1_bench::fp8_operand operand) {
    if (argc != 7 || std::string_view(argv[2]) != "verify" ||
        std::string_view(argv[3]).empty() || std::string_view(argv[4]).empty() ||
        std::string_view(argv[5]).empty() || std::string_view(argv[6]).empty())
        throw std::invalid_argument(
            "expected " + std::string(argv[1]) + " verify NATIVE NATIVE_SYMBOL LLVM LLVM_SYMBOL");

    check(hipSetDevice(0), "select gfx942 FP8 device");
    hipDeviceProp_t props{};
    check(hipGetDeviceProperties(&props, 0), "read gfx942 FP8 device");
    const std::string_view arch = props.gcnArchName;
    if (arch.substr(0, arch.find(':')) != "gfx942" ||
        props.multiProcessorCount != static_cast<int>(k1_bench::gfx942_mi300x_compute_units))
        throw std::runtime_error(operand == k1_bench::fp8_operand::a
            ? "FP8-A row 35 verification requires a 304-CU gfx942 device"
            : "FP8-B row 35 verification requires a 304-CU gfx942 device");
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << props.name << '\t' << arch << '\t'
              << props.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';

    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create gfx942 FP8 stream");
    const std::array functions{
        load_grouped_comparison(hip, "native", argv[3], argv[4], true),
        load_grouped_comparison(hip, "llvm", argv[5], argv[6], true),
    };
    std::ostringstream receipts;
    for (const auto shape : k1_bench::fp8_row35_cases)
        verify_fp8_row35_case(hip.stream, functions, operand, shape, receipts);
    std::cout << receipts.str() << "verification_complete\n";
    return 0;
}

int run(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-fp8-a-row35")
        return run_fp8_row35(argc, argv, k1_bench::fp8_operand::a);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-fp8-b-row35")
        return run_fp8_row35(argc, argv, k1_bench::fp8_operand::b);
    if (argc > 1)
        if (const auto* experiment = k1_bench::find_gfx1250_row0_hhs(argv[1]))
            return run_register128(argc, argv, *experiment, gfx1250_row0_hhs_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx950-release-v2")
        return run_register128(argc, argv, k1_bench::gfx950_release_v2, gfx950_release_v2_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-row399-paired-read128")
        return run_register128(argc, argv, k1_bench::gfx942_row399_paired, gfx942_row399_paired_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-row399-hss-paired-read128")
        return run_register128(argc, argv, k1_bench::gfx942_row399_hss_paired, gfx942_row399_paired_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-row93-bbs-paired-read128")
        return run_register128(argc, argv, k1_bench::gfx942_row93_bbs_paired, gfx942_row399_paired_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-row245-paired-read128")
        return run_register128(argc, argv, k1_bench::gfx942_row245_paired, gfx942_row245_paired_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-row281-paired-offsets")
        return run_register128(argc, argv, k1_bench::gfx942_row281_offsets, gfx942_row281_offset_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-row281-paired-read128")
        return run_register128(argc, argv, k1_bench::gfx942_row281_paired, gfx942_row281_paired_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-rotate-queue-128x16")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_128x16, mi210_lds_rotate_queue_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-rotate-queue-16x128")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_16x128, mi210_lds_rotate_queue_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-fragment-phi-128x16")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_128x16, mi210_lds_fragment_phi_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-fragment-phi-16x128")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_16x128, mi210_lds_fragment_phi_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-unrolled-offset32-128x16")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_128x16, mi210_lds_unrolled_offset32_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-unrolled-offset32-16x128")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_16x128, mi210_lds_unrolled_offset32_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-paired-offset32-128x16")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_128x16, mi210_lds_paired_offset32_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-paired-offset32-16x128")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_16x128, mi210_lds_paired_offset32_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-paired-read128-128x16")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_128x16, mi210_lds_paired_read128_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-paired-read128-16x128")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_16x128, mi210_lds_paired_read128_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-k-major-b-128x16")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_128x16, mi210_lds_k_major_b_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-k-major-b-16x128")
        return run_register128(argc, argv, k1_bench::mi210_k_major_b_16x128, mi210_lds_k_major_b_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-wide-a-128x16")
        return run_register128(argc, argv, k1_bench::mi210_wide_a_128x16, mi210_lds_wide_a_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-wide-a-16x128")
        return run_register128(argc, argv, k1_bench::mi210_wide_a_16x128, mi210_lds_wide_a_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-write64-128x16")
        return run_register128(argc, argv, k1_bench::mi210_lds_128x16, mi210_lds_write64_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-write64-16x128")
        return run_register128(argc, argv, k1_bench::mi210_lds_16x128, mi210_lds_write64_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-128x16")
        return run_register128(argc, argv, k1_bench::mi210_lds_128x16, mi210_lds_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-single-bank-lds-16x128")
        return run_register128(argc, argv, k1_bench::mi210_lds_16x128, mi210_lds_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_grouped, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-throughput")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_throughput, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-kk-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_kk_grouped, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-kk-throughput")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_kk_throughput, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-kn-row0-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_row0, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-kn-row0-clipped-spatial-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_row0_clipped_spatial, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-mn-row0-clipped-spatial-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_row0_mn, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-mk-row0-clipped-spatial-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_row0_mk, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-kk-row0-clipped-spatial-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_row0_kk, gridbased_comparison);
    if (argc >= 2 && std::string_view(argv[1]) == "--gfx1250-gridbased-kn-row0-vector-output")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_row0_vector_output, gridbased_comparison);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-gridbased-hhs-clipped-k-grouped")
        return run_register128(argc, argv, k1_bench::gfx1250_gridbased_clipped_k, gridbased_comparison);
    if (argc > 1) {
        const std::string_view command = argv[1];
        constexpr std::string_view clip_prefix = "--gfx1250-gridbased";
        constexpr std::string_view clip_suffix = "-clipped-spatial-grouped";
        if (command.starts_with(clip_prefix) && command.ends_with(clip_suffix)) {
            auto layout = command.substr(clip_prefix.size(), command.size() - clip_prefix.size() - clip_suffix.size());
            const bool half_cd = layout.ends_with("-hhs");
            if (half_cd) layout.remove_suffix(4);
            const bool kk = layout == "-kk", mk = layout == "-mk", mn = layout == "-mn";
            if (layout.empty() || kk || mk || mn) {
                using tensilelite::kernel::contiguous_axis;
                const tensilelite::kernel::operand_layout operands{
                    mk || mn ? contiguous_axis::free : contiguous_axis::reduction,
                    kk || mk ? contiguous_axis::reduction : contiguous_axis::free,
                };
                return run_register128(argc, argv, k1_bench::gfx1250_gridbased_clipped_spatial(operands, half_cd),
                                       gridbased_comparison);
            }
        }
        const bool kn_hhs = command == "--gfx1250-gridbased-hhs-grouped"
            || command == "--gfx1250-gridbased-hhs-throughput";
        const bool kk_hhs = command == "--gfx1250-gridbased-kk-hhs-grouped"
            || command == "--gfx1250-gridbased-kk-hhs-throughput";
        const bool mk_hss = command == "--gfx1250-gridbased-mk-grouped" || command == "--gfx1250-gridbased-mk-throughput";
        const bool mn_hss = command == "--gfx1250-gridbased-mn-grouped" || command == "--gfx1250-gridbased-mn-throughput";
        const bool mk_hhs = command == "--gfx1250-gridbased-mk-hhs-grouped"
            || command == "--gfx1250-gridbased-mk-hhs-throughput";
        const bool mn_hhs = command == "--gfx1250-gridbased-mn-hhs-grouped"
            || command == "--gfx1250-gridbased-mn-hhs-throughput";
        const bool half_cd = kn_hhs || kk_hhs || mk_hhs || mn_hhs;
        const bool mk = mk_hss || mk_hhs;
        const bool mn = mn_hss || mn_hhs;
        if (half_cd || mk || mn) {
            using tensilelite::kernel::contiguous_axis;
            const tensilelite::kernel::operand_layout operands{
                mk || mn ? contiguous_axis::free : contiguous_axis::reduction,
                kk_hhs || mk ? contiguous_axis::reduction : contiguous_axis::free,
            };
            return run_register128(argc, argv, k1_bench::gfx1250_gridbased_host_alpha(
                operands, half_cd, command.ends_with("-throughput")), gridbased_comparison);
        }
    }
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-register128")
        return run_register128(argc, argv, k1_bench::gfx942_register128);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-register128-rotation")
        return run_register128(argc, argv, k1_bench::gfx942_register128_rotation, register128_rotation);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-register128-four")
        return run_register128(argc, argv, k1_bench::gfx942_register128_staging, register128_four);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-register128-five")
        return run_register128(argc, argv, k1_bench::gfx942_register128_staging, register128_five);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-register128")
        return run_register128(argc, argv, k1_bench::gfx90a_register128);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-register128-five")
        return run_register128(argc, argv, k1_bench::gfx90a_register128_five, register128_five);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-free64")
        return run_catalog(argc, argv, catalog_mode::gfx90a_full);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-compact")
        return run_catalog(argc, argv, catalog_mode::gfx90a_compact);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx90a-16x64-hhs-compact")
        return run_catalog(argc, argv, catalog_mode::gfx90a_16x64_hhs_compact);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-compact")
        return run_catalog(argc, argv, catalog_mode::gfx942_compact);
    std::string_view target = "gfx90a";
    if (argc >= 3 && std::string_view(argv[1]) == "--target") {
        target = argv[2];
        argc -= 2;
        argv += 2;
    }
    const bool cpu_only = argc > 1 && std::string_view(argv[1]) == "--cpu-only";
    if (cpu_only) {
        --argc;
        ++argv;
    }
    std::span<const k0_bench::workload> workloads = k1_bench::workloads;
    auto skewed = std::to_array(k1_bench::skewed_workloads);
    if (argc > 1 && std::string_view(argv[1]) == "--skewed-records") {
        --argc;
        ++argv;
        if (argc >= 3 && std::string_view(argv[1]) == "--skewed-order") {
            skewed = k1_bench::ordered_skewed_workloads(argv[2]);
            argc -= 2;
            argv += 2;
        }
        workloads = skewed;
    } else if (argc > 1 && std::string_view(argv[1]) == "--aligned-records") {
        workloads = k1_bench::aligned_workloads;
        --argc;
        ++argv;
    } else if (argc > 1 && std::string_view(argv[1]) == "--late-records") {
        workloads = k1_bench::late_workloads;
        --argc;
        ++argv;
    }
    int launches_per_sample = 1;
    if (argc >= 3 && std::string_view(argv[1]) == "--launches-per-sample") {
        launches_per_sample = std::stoi(argv[2]);
        argc -= 2;
        argv += 2;
    }
    bool balanced_order = false;
    if (argc > 1 && std::string_view(argv[1]) == "--balanced-order") {
        balanced_order = true;
        --argc;
        ++argv;
    }
    bool share_module = false;
    if (argc > 1 && std::string_view(argv[1]) == "--share-module") {
        share_module = true;
        --argc;
        ++argv;
    }
    unsigned default_tile = 0;
    const bool single_tile = argc >= 3 && std::string_view(argv[1]) == "--tile";
    if (single_tile) {
        default_tile = k1_bench::gfx1250_tile_index(argv[2]);
        argc -= 2;
        argv += 2;
    }
    std::vector<std::pair<std::string_view, unsigned>> profile_tiles;
    const bool matrix_tiles = argc >= 3 && std::string_view(argv[1]) == "--profile-tiles";
    if (matrix_tiles) {
        std::string_view profiles(argv[2]);
        while (!profiles.empty()) {
            const auto comma = profiles.find(',');
            const auto entry = profiles.substr(0, comma);
            const auto equals = entry.find('=');
            if (equals == std::string_view::npos)
                throw std::invalid_argument("expected K1 profile=tile");
            profile_tiles.emplace_back(entry.substr(0, equals), k1_bench::gfx1250_tile_index(entry.substr(equals + 1)));
            if (comma == std::string_view::npos) break;
            profiles.remove_prefix(comma + 1);
        }
        argc -= 2;
        argv += 2;
    }
    const bool matrix = argc > 1 && std::string_view(argv[1]) == "--matrix";
    const bool cdna = target == "gfx90a" || target == "gfx942" || target == "gfx950";
    const bool supports_tiles = cdna || target == "gfx1250";
    if ((single_tile && (!supports_tiles || matrix)) || (matrix_tiles && (!supports_tiles || !matrix)))
        throw std::invalid_argument("expanded K1 tiles require a CDNA or gfx1250 launch and matching image profiles");
    const bool wave32 = target == "gfx1100" || target == "gfx1250";
    if ((!cdna && !wave32)
        || (matrix ? argc < 11 || (argc - 7) % 2 != 0 : argc != 4 && argc != 6))
        throw std::invalid_argument("invalid single-image or matrix K1 launch arguments");
    const int device = std::stoi(argv[matrix ? 2 : 1]);
    const int warmups = matrix ? std::stoi(argv[3]) : argc == 6 ? std::stoi(argv[4]) : 0;
    const int rounds = matrix ? std::stoi(argv[4]) : argc == 6 ? std::stoi(argv[5]) : 0;
    const std::string_view route = matrix ? argv[5] : "";
    if (matrix && route != "packed" && route != "external")
        throw std::invalid_argument("K1 matrix requires packed or external route");
    if (device < 0 || warmups < 0 || rounds < 0 || (rounds > 0 && rounds < 3))
        throw std::invalid_argument("use a nonnegative device and warmup count, and zero or at least three rounds");
    if (launches_per_sample < 1 || (launches_per_sample > 1 && rounds == 0))
        throw std::invalid_argument("batched K1 samples require positive launches and a timed run");
    if ((balanced_order && rounds == 0) || (share_module && !matrix))
        throw std::invalid_argument("balanced order requires timing and shared modules require a matrix run");

    check(hipSetDevice(device), "set HIP device");
    hipDeviceProp_t props{};
    check(hipGetDeviceProperties(&props, device), "read HIP device properties");
    const std::string_view arch(props.gcnArchName);
    if (arch.substr(0, arch.find(':')) != target)
        throw std::runtime_error("K1 comparison requires " + std::string(target) + ", found " + std::string(arch));
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << props.name << '\t' << props.gcnArchName << '\t'
              << props.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';

    problems data;
    for (const auto& workload : workloads) data.emplace_back(workload);
    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create comparison stream");
    std::vector<hipFunction_t> functions;
    std::map<std::string_view, hipFunction_t> loaded_functions;
    auto load = [&](const char* symbol, const char* path) {
        if (share_module) {
            const auto loaded = loaded_functions.find(path);
            if (loaded != loaded_functions.end()) {
                functions.push_back(loaded->second);
                return;
            }
        }
        auto& module = hip.modules.emplace_back();
        check(hipModuleLoad(&module, path), "load K1 code object");
        auto& function = functions.emplace_back();
        check(hipModuleGetFunction(&function, module, symbol), "look up K1 symbol");
        if (share_module)
            loaded_functions.emplace(path, function);
    };
    if (matrix) {
        for (int i = 7; i < argc; i += 2) load(argv[6], argv[i + 1]);
    } else {
        load(argv[2], argv[3]);
    }
    std::cout << "module_loading\t" << (share_module ? "shared" : "separate")
              << '\t' << hip.modules.size() << '\n';

    std::vector<k0_bench::launch_args> inputs(data.size());
    for (std::size_t i = 0; i < data.size(); ++i) {
        const auto& item = data[i];
        const auto& args = item.problem.args;
        inputs[i] = args;
        item.d.upload(item.pristine.data());
        std::cout << "problem\t" << item.name << '\t' << args.m << '\t' << args.n << '\t' << args.k
                  << '\t' << args.batches << '\t' << args.stride_a << '\t' << args.stride_b
                  << '\t' << args.stride_c << '\t' << args.stride_d << '\t' << args.batch_a
                  << '\t' << args.batch_b << '\t' << args.batch_c << '\t' << args.batch_d
                  << '\t' << args.beta << '\t' << args.groups << '\n';
    }
    std::optional<production_gemm> baseline;
    if (!cpu_only) {
        check(hipblasLtCreate(&hip.handle), "create hipBLASLt handle");
        baseline.emplace(hip, data);
        baseline->launch(hip.stream);
        check(hipStreamSynchronize(hip.stream), "synchronize installed hipBLASLt grouped GEMM");
        for (auto& item : data) {
            item.d.download(item.production.data());
            item.compare("installed hipBLASLt", "CPU GEMM", item.production, item.problem.expected);
        }
    }

    std::vector<std::string_view> names;
    if (matrix) {
        for (int i = 7; i < argc; i += 2) names.emplace_back(argv[i]);
    } else {
        names = {"packed", "external"};
    }
    std::vector<unsigned> tiles(names.size(), default_tile);
    for (const auto& [profile, tile] : profile_tiles) {
        const auto index = std::ranges::find(names, profile);
        if (index == names.end())
            throw std::invalid_argument("unknown K1 tile profile");
        tiles[index - names.begin()] = tile;
    }
    std::array<std::optional<grouped_kernel>, k1_bench::gfx1250_tiles.size()> packed, external;
    for (const auto index : tiles) {
        if (packed[index] || external[index]) continue;
        const auto tile = k1_bench::gfx1250_tiles[index];
        if (!matrix || route == "packed")
            packed[index].emplace(k1_bench::grouped_launch(inputs, k1_bench::route::packed, tile));
        if (!matrix || route == "external")
            external[index].emplace(k1_bench::grouped_launch(inputs, k1_bench::route::external, tile));
    }
    const auto llvm_count = names.size();
    if (baseline) names.emplace_back("hipblaslt");
    const auto profile_count = names.size();
    const auto launch_packet = [&](std::size_t index) -> grouped_kernel& {
        auto& kernels = (matrix ? route == "packed" : index == 0) ? packed : external;
        return *kernels[tiles[index]];
    };
    const auto workgroup_threads = [&](std::size_t index) {
        const auto [rows, columns] = k1_bench::gfx1250_tiles[tiles[index]];
        return wave32 ? 32u : rows * columns / 4;
    };
    for (std::size_t index = 0; index < llvm_count; ++index) {
        const auto [rows, columns] = k1_bench::gfx1250_tiles[tiles[index]];
        std::cout << "launch-grid\t" << names[index] << '\t' << rows << '\t' << columns << '\t'
                  << launch_packet(index).args.workgroups << '\n';
        std::cout << "launch-threads\t" << names[index] << '\t' << workgroup_threads(index) << '\n';
    }
    auto dispatch = [&](std::size_t index) {
        if (index == llvm_count) {
            baseline->launch(hip.stream);
            return;
        }
        launch_packet(index).launch(hip.stream, functions[matrix ? index : 0], workgroup_threads(index));
    };
    auto verify = [&] {
        for (std::size_t index = 0; index < llvm_count; ++index) {
            for (auto& item : data) item.d.upload(item.pristine.data());
            dispatch(index);
            check(hipStreamSynchronize(hip.stream), "synchronize LLVM K1");
            for (auto& item : data) {
                item.d.download(item.actual.data());
                item.compare(names[index], "CPU GEMM", item.actual, item.problem.expected);
                if (baseline)
                    item.compare(names[index], "installed hipBLASLt", item.actual, item.production);
            }
        }
    };
    verify();
    std::cout << "verified";
    for (std::size_t index = 0; index < llvm_count; ++index) std::cout << '\t' << names[index];
    std::cout << '\n';

    if (rounds > 0) {
        std::cout << "launches_per_sample\t" << launches_per_sample << '\n';
        std::cout << "sample_order\t" << (balanced_order ? "balanced" : "rotating") << '\n';
        timing_events events;
        check(hipEventCreate(&events.start), "create start event");
        check(hipEventCreate(&events.stop), "create stop event");
        for (int cycle = 0; cycle < warmups; ++cycle)
            for (std::size_t index = 0; index < profile_count; ++index) dispatch(index);
        check(hipStreamSynchronize(hip.stream), "finish grouped GEMM warmups");
        for (int round = 0; round < rounds; ++round) {
            for (std::size_t position = 0; position < profile_count; ++position) {
                const auto index = sample_index(round, position, profile_count, balanced_order);
                check(hipEventRecord(events.start, hip.stream), "record grouped GEMM start");
                for (int launch = 0; launch < launches_per_sample; ++launch)
                    dispatch(index);
                check(hipEventRecord(events.stop, hip.stream), "record grouped GEMM stop");
                check(hipEventSynchronize(events.stop), "finish grouped GEMM sample");
                float ms{};
                check(hipEventElapsedTime(&ms, events.start, events.stop), "read grouped GEMM elapsed time");
                if (!std::isfinite(ms) || ms <= 0) throw std::runtime_error("invalid grouped GEMM event time");
                std::cout << "sample\t" << round << '\t' << position << '\t'
                          << names[index] << '\t' << std::setprecision(9)
                          << 1000.0 * ms / launches_per_sample << '\n';
            }
        }
    }
    if (matrix && rounds > 0) {
        verify();
        std::cout << "postverified\n";
    }
    return 0;
}

}

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "K1 comparison failed. " << error.what() << '\n';
        return 1;
    }
}
