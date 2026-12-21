// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "epilogue-inputs.hpp"
#include "gfx1250-ordinary-row0-inputs.hpp"
#include "gfx1250-row30-inputs.hpp"
#include "gfx1250-row39-inputs.hpp"
#include "gfx1250-row246-inputs.hpp"
#include "split-k-inputs.hpp"
#include "stream-k-inputs.hpp"

#include <hip/hip_runtime.h>
#include <hip/hip_ext.h>
#include <hipblaslt/hipblaslt.h>
#include <hipblaslt/hipblaslt-ext.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <optional>
#include <variant>
#include <random>
#include <stdexcept>
#include <sstream>
#include <string>
#include <unordered_map>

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

struct matrix_batches {
    static constexpr std::array<std::uint8_t, 16> guard{
        0xa5, 0xa5, 0xa5, 0xa5, 0xa5, 0xa5, 0xa5, 0xa5,
        0xa5, 0xa5, 0xa5, 0xa5, 0xa5, 0xa5, 0xa5, 0xa5,
    };
    std::deque<buffer> allocations;
    buffer table;
    std::vector<std::uint64_t> addresses;
    const std::size_t payload_bytes, offset;

    matrix_batches(unsigned count, std::size_t payload_bytes, std::size_t offset)
        : table(count * sizeof(std::uint64_t)), payload_bytes(payload_bytes), offset(offset) {
        for (unsigned batch = 0; batch < count; ++batch) {
            auto& allocation = allocations.emplace_back(payload_bytes + offset + guard.size());
            addresses.push_back(reinterpret_cast<std::uint64_t>(allocation.address));
        }
        check(hipMemcpy(table.address, addresses.data(), addresses.size() * sizeof(addresses.front()),
                        hipMemcpyHostToDevice), "upload batch pointer table");
    }

    void upload(const void* source) const {
        const auto* bytes = static_cast<const std::byte*>(source);
        for (std::size_t batch = 0; batch < allocations.size(); ++batch) {
            const auto base = addresses[batch];
            check(hipMemcpy(reinterpret_cast<void*>(base), guard.data(), offset, hipMemcpyHostToDevice),
                  "upload batch prefix guard");
            check(hipMemcpy(reinterpret_cast<void*>(base + offset),
                            bytes + batch * payload_bytes, payload_bytes, hipMemcpyHostToDevice),
                  "upload batch matrix");
            check(hipMemcpy(reinterpret_cast<void*>(base + offset + payload_bytes), guard.data(),
                            guard.size(), hipMemcpyHostToDevice), "upload batch suffix guard");
        }
    }

    void download(void* destination, std::string_view name = "pointer-array") const {
        auto* bytes = static_cast<std::byte*>(destination);
        for (std::size_t batch = 0; batch < allocations.size(); ++batch) {
            const auto base = addresses[batch];
            auto observed = guard;
            check(hipMemcpy(observed.data(), reinterpret_cast<const void*>(base), offset,
                            hipMemcpyDeviceToHost), "download batch prefix guard");
            if (observed != guard)
                throw std::runtime_error("K0 modified the " + std::string(name) + " prefix guard");
            check(hipMemcpy(bytes + batch * payload_bytes, reinterpret_cast<const void*>(base + offset),
                            payload_bytes, hipMemcpyDeviceToHost), "download batch matrix");
            check(hipMemcpy(observed.data(), reinterpret_cast<const void*>(base + offset + payload_bytes),
                            guard.size(), hipMemcpyDeviceToHost), "download batch suffix guard");
            if (observed != guard)
                throw std::runtime_error("K0 modified the " + std::string(name) + " suffix guard");
        }
    }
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

using k0_bench::launch_geometry;

struct kernel {
    std::string_view label;
    hipFunction_t function{};
    std::optional<launch_geometry> geometry{};
};

// The qualified rocKE object implements row-major RCR, split-K 2 and FP32 output.
constexpr unsigned default_rocke_tile = 64;
constexpr unsigned rocke_k_tile = 32;
constexpr unsigned rocke_splits = 2;
constexpr unsigned rocke_k_multiple = rocke_splits * rocke_k_tile;

constexpr unsigned aligned_rocke_k(unsigned logical_k) {
    return (logical_k + rocke_k_multiple - 1) / rocke_k_multiple * rocke_k_multiple;
}

static_assert(aligned_rocke_k(1025) == 1088);

constexpr bool valid_rocke_k(unsigned k) {
    return k != 0 && k % rocke_k_multiple == 0;
}

static_assert(valid_rocke_k(4096));
static_assert(!valid_rocke_k(1025));
static_assert(!valid_rocke_k(32));

struct rocke_operation {
    const unsigned tile, physical_k;
    buffer packed_b, dense_d;
    std::optional<buffer> padded_a;
    hipFunction_t function{};
    static constexpr unsigned threads = 256;

    rocke_operation(const k0_bench::launch_args& args, unsigned tile_size)
        : tile(tile_size), physical_k(aligned_rocke_k(args.k)),
          packed_b(std::size_t(args.n) * physical_k * sizeof(std::uint16_t)),
          dense_d(std::size_t(args.m) * args.n * sizeof(float)) {
        if (physical_k != args.k)
            padded_a.emplace(std::size_t(args.m) * physical_k * sizeof(std::uint16_t));
    }

    void upload_inputs(const k0_bench::launch_args& args, const std::vector<std::uint16_t>& a,
                       const std::vector<std::uint16_t>& b) {
        if (padded_a) {
            std::vector<std::uint16_t> padded(std::size_t(args.m) * physical_k);
            for (unsigned row = 0; row < args.m; ++row)
                std::copy_n(a.begin() + std::size_t(row) * args.stride_a, args.k,
                            padded.begin() + std::size_t(row) * physical_k);
            check(hipMemcpy(padded_a->address, padded.data(), padded.size() * sizeof(padded[0]),
                            hipMemcpyHostToDevice), "upload K-padded rocKE A");
        }
        std::vector<std::uint16_t> packed(std::size_t(args.n) * physical_k);
        for (unsigned column = 0; column < args.n; ++column)
            for (unsigned k = 0; k < args.k; ++k)
                packed[std::size_t(column) * physical_k + k] = b[std::size_t(k) * args.stride_b + column];
        check(hipMemcpy(packed_b.address, packed.data(), packed.size() * sizeof(packed[0]),
                        hipMemcpyHostToDevice), "upload repacked rocKE B");
    }

    void launch(const k0_bench::launch_args& args, hipStream_t stream) {
        // D^T = B^T A^T reuses K0 A as the RHS. Pass (N, M, K).
        const std::array<std::uint64_t, 3> pointers{
            reinterpret_cast<std::uintptr_t>(packed_b.address),
            padded_a ? reinterpret_cast<std::uintptr_t>(padded_a->address) : args.a,
            reinterpret_cast<std::uintptr_t>(dense_d.address)};
        const std::array<std::int32_t, 3> dims{
            static_cast<std::int32_t>(args.n), static_cast<std::int32_t>(args.m),
            static_cast<std::int32_t>(physical_k)};
        alignas(8) std::array<std::byte, 36> packed{};
        static_assert(sizeof(pointers) + sizeof(dims) == sizeof(packed));
        std::memcpy(packed.data(), pointers.data(), sizeof(pointers));
        std::memcpy(packed.data() + sizeof(pointers), dims.data(), sizeof(dims));
        std::size_t size = packed.size();
        void* extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, packed.data(),
                      HIP_LAUNCH_PARAM_BUFFER_SIZE, &size, HIP_LAUNCH_PARAM_END};
        const auto row_bytes = std::size_t(args.m) * sizeof(float);
        check(hipMemsetAsync(dense_d.address, 0, row_bytes * args.n, stream), "reset rocKE split-K");
        check(hipModuleLaunchKernel(function, (args.m + tile - 1) / tile,
                                    (args.n + tile - 1) / tile, rocke_splits,
                                    threads, 1, 1, 0, stream, nullptr, extra), "launch rocKE GEMM");
        check(hipMemcpy2DAsync(reinterpret_cast<void*>(args.d), args.stride_d * sizeof(float),
                               dense_d.address, row_bytes, row_bytes, args.n, hipMemcpyDeviceToDevice,
                               stream), "scatter rocKE FP32 output to padded D");
    }
};

struct hipblaslt_operation {
    hipblasLtHandle_t handle{};
    hipblasLtMatmulDesc_t descriptor{};
    hipblasLtMatmulPreference_t preference{};
    std::array<hipblasLtMatrixLayout_t, 4> layouts{};
    hipblasLtMatmulHeuristicResult_t choice{};
    std::optional<buffer> workspace;

    void initialize(const k0_bench::launch_args& args, std::optional<int> algorithm);
    void launch(const k0_bench::launch_args& args, hipStream_t stream);

    ~hipblaslt_operation() {
        for (auto layout : layouts)
            if (layout) (void)hipblasLtMatrixLayoutDestroy(layout);
        if (preference) (void)hipblasLtMatmulPreferenceDestroy(preference);
        if (descriptor) (void)hipblasLtMatmulDescDestroy(descriptor);
        if (handle) (void)hipblasLtDestroy(handle);
    }
};

void hipblaslt_operation::initialize(const k0_bench::launch_args& args, std::optional<int> algorithm) {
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
    if (algorithm) {
        const auto label = "hipBLASLt algorithm " + std::to_string(*algorithm);
        std::vector<int> indices{*algorithm};
        std::vector<hipblasLtMatmulHeuristicResult_t> matches;
        const auto lookup = "look up " + label;
        check(hipblaslt_ext::getAlgosFromIndex(handle, indices, matches), lookup.c_str());
        if (matches.size() != 1 || hipblaslt_ext::getIndexFromAlgo(matches.front().algo) != *algorithm)
            throw std::runtime_error(label + " was not found in the installed catalog");
        choice = matches.front();
        const auto support = "check " + label + " for this workload";
        check(hipblaslt_ext::matmulIsAlgoSupported(handle, descriptor, &args.alpha, a, b,
                                                  &args.beta, c, d, choice.algo, choice.workspaceSize),
              support.c_str());
        if (choice.workspaceSize > workspace_limit)
            throw std::runtime_error(label + " exceeds the 128 MiB workspace limit");
    } else {
        int count{};
        check(hipblasLtMatmulAlgoGetHeuristic(handle, descriptor, a, b, c, d,
                                              preference, 1, &choice, &count),
              "query installed hipBLASLt for this workload");
        if (count != 1 || choice.state != HIPBLAS_STATUS_SUCCESS || choice.workspaceSize > workspace_limit)
            throw std::runtime_error("No installed hipBLASLt solution for this workload with a 128 MiB workspace limit");
    }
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

template<class Word>
struct stream_k_guarded_words {
    static constexpr std::size_t guard = k0_bench::stream_k::device_guard_words;
    std::size_t front_guard;
    buffer device;
    std::vector<Word> pristine, observed;

    explicit stream_k_guarded_words(std::size_t values, Word fill, std::size_t front = guard)
        : front_guard(front), device((values + front_guard + guard) * sizeof(Word)),
          pristine(values + front_guard + guard, fill), observed(pristine.size()) {}

    std::uint64_t address() const {
        return reinterpret_cast<std::uint64_t>(static_cast<Word*>(device.address) + front_guard);
    }

    void reset() const {
        check(hipMemcpy(device.address, pristine.data(), pristine.size() * sizeof(pristine[0]),
                        hipMemcpyHostToDevice), "reset Stream-K buffer");
    }

    std::span<const Word> read(std::string_view name) {
        check(hipMemcpy(observed.data(), device.address, observed.size() * sizeof(observed[0]),
                        hipMemcpyDeviceToHost), "read Stream-K buffer");
        if (!std::equal(pristine.begin(), pristine.begin() + front_guard, observed.begin()) ||
            !std::equal(pristine.end() - guard, pristine.end(), observed.end() - guard))
            throw std::runtime_error(std::string(name) + " modified an allocation guard");
        return std::span(observed).subspan(front_guard, observed.size() - front_guard - guard);
    }
};
using stream_k_guarded_u32 = stream_k_guarded_words<std::uint32_t>;
using stream_k_guarded_u16 = stream_k_guarded_words<std::uint16_t>;

struct stream_k_pair {
    unsigned parts;
    k0_bench::stream_k::split_reference reference;
    stream_k_guarded_u32 workspace;
    std::array<std::byte, k0_bench::stream_k::segment_bytes> packet;

    stream_k_pair(const k0_bench::problem& data, const k0_bench::stream_k::verification_case& test,
                  unsigned count, unsigned tiles, unsigned tile_values, std::uint64_t flags,
                  k0_bench::stream_k::matrix_formats formats, tensilelite::kernel::operand_layout operands)
        : parts(count), reference(data, count, test, formats.inputs, operands),
          workspace(std::size_t{test.split_tail_tiles.value_or(tiles)} * count * tile_values,
                    std::bit_cast<std::uint32_t>(k0_bench::unwritten),
                    k0_bench::stream_k::workspace_front_guard(test)) {
        packet = k0_bench::stream_k::pack_case(data.args, test, parts, tiles, flags, workspace.address());
    }
};

enum class stream_k_comparison {
    part_counts, four_part_variants, combined_variants, workspace_vectors, workspace_quad, workspace_compound,
    workspace_bss, panel_variants, panel_fragment_variants, transpose_variants, global_b_variants, pad_a_variants,
    prefetch_depth_variants, register_rotation_variants, bounded_a_variants, lds_a_offsets_variants,
};

using stream_k_kernels = std::array<hipFunction_t, 5>;
using workspace_round = std::array<unsigned, 5>;

constexpr std::array three_arm_order{
    workspace_round{0, 1, 2}, workspace_round{0, 2, 1}, workspace_round{2, 1, 0},
    workspace_round{1, 0, 2}, workspace_round{1, 2, 0}, workspace_round{2, 0, 1},
};

constexpr auto row165_workspace_order = [] {
    constexpr std::array starts{0u, 0u, 1u, 1u, 2u, 2u, 3u, 3u, 0u, 3u, 2u, 1u};
    constexpr std::array offsets{0u, 1u, 3u, 2u};
    std::array<workspace_round, starts.size()> order{};
    for (std::size_t round = 0; round < starts.size(); ++round)
        for (std::size_t position = 0; position < offsets.size(); ++position)
            order[round][position] = (starts[round] + offsets[position]) % offsets.size();
    return order;
}();

constexpr auto row165_compound_order = [] {
    constexpr workspace_round offsets{0, 1, 4, 2, 3};
    std::array<workspace_round, 20> order{};
    // Four rotations pair the two orientations with both orders of starting arms.
    for (unsigned group = 0; group < 4; ++group) {
        const auto step = group == 0 || group == 3 ? 1u : 4u;
        for (unsigned round = 0; round < 5; ++round)
            for (std::size_t position = 0; position < offsets.size(); ++position) {
                const auto offset = group < 2 ? offsets[position] : 5 - offsets[position];
                order[5 * group + round][position] = (step * round + offset) % 5;
            }
    }
    return order;
}();

constexpr bool balanced_workspace_order(std::span<const workspace_round> rounds, std::size_t arms) {
    // Include the boundary from the previous cycle when counting predecessors.
    std::array<workspace_round, 5> positions{}, predecessors{};
    auto previous = rounds.back()[arms - 1];
    for (const auto& order : rounds) {
        unsigned seen = 0;
        for (std::size_t position = 0; position < arms; ++position) {
            const auto arm = order[position];
            if (arm >= arms || (seen & (1u << arm)))
                return false;
            seen |= 1u << arm;
            ++positions[arm][position];
            ++predecessors[previous][arm];
            previous = arm;
        }
    }
    for (std::size_t from = 0; from < arms; ++from)
        for (std::size_t to = 0; to < arms; ++to)
            if (positions[from][to] != rounds.size() / arms
                || predecessors[from][to] != (from == to ? 0u : rounds.size() / (arms - 1)))
                return false;
    return true;
}

static_assert(balanced_workspace_order(three_arm_order, 3));
static_assert(balanced_workspace_order(row165_workspace_order, 4));
static_assert(balanced_workspace_order(row165_compound_order, 5));

struct row162_campaign {
    stream_k_comparison comparison;
    std::string_view option;
    std::string_view sample_record;
    std::string_view image_arguments;
    std::array<std::string_view, 5> labels;
    unsigned arms;
};

constexpr std::array row162_campaigns{
    row162_campaign{stream_k_comparison::panel_variants, "--stream-k-row162-panel64",
        "row162_panel_sample", "WIDE128 COMBINED PANEL64",
        {"original", "load128", "combined", "panel64"}, 4},
    row162_campaign{stream_k_comparison::panel_fragment_variants, "--stream-k-row162-fragment-phi",
        "row162_panel_sample", "WIDE128 COMBINED PANEL64 FRAGMENT_PHI",
        {"original", "load128", "combined", "panel64", "fragment-phi"}, 5},
    row162_campaign{stream_k_comparison::transpose_variants, "--stream-k-row162-transpose-b",
        "row162_transpose_sample", "FRAGMENT_PHI TRANSPOSE_B",
        {"original", "fragment-phi", "transpose-b"}, 3},
    row162_campaign{stream_k_comparison::global_b_variants, "--stream-k-row162-global-b",
        "row162_global_b_sample", "FRAGMENT_PHI TRANSPOSE_B GLOBAL_B",
        {"original", "fragment-phi", "transpose-b", "global-b"}, 4},
    row162_campaign{stream_k_comparison::pad_a_variants, "--stream-k-row162-pad-a32",
        "row162_pad_a_sample", "GLOBAL_B PAD_A32",
        {"original", "global-b", "pad-a32"}, 3},
    row162_campaign{stream_k_comparison::prefetch_depth_variants, "--stream-k-row162-prefetch-depth",
        "row162_prefetch_depth_sample", "PAD_A32_PGR2 PAD_A32_PGR1",
        {"original", "pad-a32-pgr2", "pad-a32-pgr1"}, 3},
    row162_campaign{stream_k_comparison::register_rotation_variants, "--stream-k-row162-register-rotation",
        "row162_register_rotation_sample", "PAD_A32_PGR2 PAD_A32_PGR1 PAD_A32_PGR2_ROTATE",
        {"original", "pad-a32-pgr2", "pad-a32-pgr1", "pad-a32-pgr2-rotate"}, 4},
    row162_campaign{stream_k_comparison::bounded_a_variants, "--stream-k-row162-bounded-a",
        "row162_bounded_a_sample", "ROTATED BOUNDED_A",
        {"original", "rotate", "rotate-bounded-a"}, 3},
    row162_campaign{stream_k_comparison::lds_a_offsets_variants, "--stream-k-row162-lds-a-offsets",
        "row162_lds_a_offsets_sample", "ROTATED BOUNDED_A LDS_A_OFFSETS",
        {"original", "rotate", "rotate-bounded-a", "rotate-lds-a-offsets"}, 4},
};

const row162_campaign* find_row162_campaign(stream_k_comparison comparison) {
    const auto campaign = std::ranges::find(row162_campaigns, comparison, &row162_campaign::comparison);
    return campaign == row162_campaigns.end() ? nullptr : &*campaign;
}

struct stream_k_arm {
    std::string_view label;
    hipFunction_t function;
};

void run_stream_k_case(launch_context& hip, const stream_k_kernels& kernels,
                       const k0_bench::stream_k::verification_case& test, int warmups, int rounds,
                       stream_k_comparison comparison, std::optional<unsigned> catalog_parts = std::nullopt,
                       k0_bench::stream_k::workspace_layout layout = k0_bench::stream_k::scalar_160x32,
                       k0_bench::stream_k::matrix_formats formats = {},
                       tensilelite::kernel::operand_layout operands = {}) {
    namespace stream_k = tensilelite::stream_k;
    using tensilelite::codegen::k0_output_format;
    using tensilelite::kernel::cd_format;
    const auto tile = layout.tile;
    const auto tile_values = layout.tile_values();
    constexpr std::uint32_t unwritten = std::bit_cast<std::uint32_t>(k0_bench::unwritten);
    constexpr unsigned queue_words = stream_k::gfx950_queue_stride / sizeof(std::uint32_t);
    constexpr unsigned arrivals = stream_k::gfx950_queue_count * queue_words;
    auto data = k0_bench::stream_k::make_problem(test, formats, operands);
    auto& args = data.args;
    const auto rows = (args.m + tile.rows - 1) / tile.rows;
    const auto columns = (args.n + tile.columns - 1) / tile.columns;
    const auto tiles = rows * columns * args.batches;
    const auto split_tiles = test.split_tail_tiles.value_or(tiles);
    const auto whole_tiles = tiles - split_tiles;
    const auto bytes_a = data.a.size() * sizeof(data.a[0]);
    const auto bytes_b = data.b.size() * sizeof(data.b[0]);
    const bool narrow_output = formats.output != cd_format::f32;
    const auto output_format = formats.output == cd_format::bf16 ? k0_output_format::bf16 : k0_output_format::f16;
    const auto half_sentinel = k0_bench::encode_narrow(k0_bench::unwritten, output_format);
    std::vector<std::uint16_t> half_c;
    if (narrow_output) {
        half_c.reserve(data.c.size());
        for (float value : data.c)
            half_c.push_back(k0_bench::encode_narrow(value, output_format));
    }
    const auto c_bytes = narrow_output ? std::as_bytes(std::span(half_c)) : std::as_bytes(std::span(data.c));
    buffer a(bytes_a), b(bytes_b), c(c_bytes.size());
    using output_buffer = std::variant<stream_k_guarded_u32, stream_k_guarded_u16>;
    auto d = narrow_output
        ? output_buffer(std::in_place_type<stream_k_guarded_u16>, data.expected.size(), half_sentinel)
        : output_buffer(std::in_place_type<stream_k_guarded_u32>, data.expected.size(), unwritten);
    constexpr std::array part_counts{2u, 3u, 4u};
    // Match the host's capacity bound of one flag word per potential partial.
    stream_k_guarded_u32 flags(arrivals + split_tiles * part_counts.back(), 0x40400000u);
    args.a = reinterpret_cast<std::uint64_t>(a.address);
    args.b = reinterpret_cast<std::uint64_t>(b.address);
    args.c = reinterpret_cast<std::uint64_t>(c.address);
    args.d = std::visit([](const auto& output) { return output.address(); }, d);
    constexpr auto vector_width = k0_bench::stream_k::aligned_operand_elements;
    if ((args.a | args.b) % (vector_width * sizeof(data.a[0]))
        || args.stride_a % vector_width || args.stride_b % vector_width
        || args.batch_a % vector_width || args.batch_b % vector_width)
        throw std::runtime_error(catalog_parts ? "Stream-K catalog verification requires aligned FP16 vector loads"
                                              : "row 162 requires aligned FP16 vector loads");
    if (flags.address() % stream_k::gfx950_queue_stride)
        throw std::runtime_error("HIP allocated an unaligned Stream-K flag array");
    for (unsigned q = 0; q < stream_k::gfx950_queue_count; ++q)
        flags.pristine[flags.guard + q * queue_words] = 0;
    std::fill_n(flags.pristine.begin() + flags.guard + arrivals, split_tiles, 0u);
    check(hipMemcpy(a.address, data.a.data(), bytes_a, hipMemcpyHostToDevice), "upload Stream-K A");
    check(hipMemcpy(b.address, data.b.data(), bytes_b, hipMemcpyHostToDevice), "upload Stream-K B");
    check(hipMemcpy(c.address, c_bytes.data(), c_bytes.size(), hipMemcpyHostToDevice), "upload Stream-K C");

    std::optional<buffer> scale, bias;
    std::optional<k0_bench::epilogue_fixture> epilogue;
    if (test.epilogue != k0_bench::stream_k::fixture_epilogue::alpha_beta) {
        if (!catalog_parts)
            throw std::invalid_argument("Stream-K epilogue fixtures require a fixed catalog part count");
        const bool half_bias = test.epilogue == k0_bench::stream_k::fixture_epilogue::relu_fp16_bias;
        scale.emplace(args.m * sizeof(float));
        bias.emplace((args.m + 5) * args.batches * (half_bias ? sizeof(std::uint16_t) : sizeof(float)));
        const k0_bench::stream_k::split_reference split(data, *catalog_parts, test, formats.inputs, operands);
        epilogue.emplace(k0_bench::stream_k::make_epilogue(data, split, test,
            reinterpret_cast<std::uint64_t>(scale->address), reinterpret_cast<std::uint64_t>(bias->address)));
        k0_bench::store_epilogue(args, epilogue->args);
        epilogue->upload_to([](std::span<const std::byte> bytes, std::uint64_t address) {
            check(hipMemcpy(reinterpret_cast<void*>(address), bytes.data(), bytes.size(),
                            hipMemcpyHostToDevice), "upload Stream-K epilogue data");
        });
    }

    const bool fixed_parts = comparison != stream_k_comparison::part_counts;
    const bool combined = comparison == stream_k_comparison::combined_variants;
    const auto* campaign = find_row162_campaign(comparison);
    const bool workspace_compound = comparison == stream_k_comparison::workspace_compound;
    const bool workspace_quad = comparison == stream_k_comparison::workspace_quad;
    const bool workspace_bss = comparison == stream_k_comparison::workspace_bss;
    const bool workspace_comparison = workspace_compound || workspace_quad || workspace_bss
        || comparison == stream_k_comparison::workspace_vectors;
    std::deque<stream_k_pair> pairs;
    const std::span<const unsigned> selected_counts = catalog_parts
        ? std::span<const unsigned>(&*catalog_parts, 1) : std::span(part_counts).subspan(fixed_parts ? 2 : 0);
    for (unsigned parts : selected_counts)
        pairs.emplace_back(data, test, parts, tiles, tile_values, flags.address(), formats, operands);
    if (workspace_comparison) {
        const auto residue = pairs.front().workspace.address() % 16;
        const auto expected = test.workspace == k0_bench::stream_k::workspace_alignment::offset4
            ? sizeof(float) : 0;
        if (residue != expected)
            throw std::runtime_error(workspace_bss ? "row 166 workspace address has unexpected alignment"
                                                   : "row 165 workspace address has unexpected alignment");
        const auto record = workspace_bss ? "row166_workspace_mod16" : "row165_workspace_mod16";
        std::cout << record << '\t' << test.dimensions.name << '\t' << residue << '\n';
    }
    const std::array<stream_k_arm, 4> four_part_arms{{
        {"original", kernels[0]}, {"scalar-baseline", kernels[1]},
        {"load128", kernels[2]}, {"scalar-prefetch", kernels[3]},
    }};
    const std::array<stream_k_arm, 3> combined_arms{{
        {"original", kernels[0]}, {"load128", kernels[1]}, {"combined", kernels[2]},
    }};
    const std::array<stream_k_arm, 3> workspace_arms{{
        {"original", kernels[0]}, {"scalar-workspace", kernels[1]},
        {workspace_bss ? "quad-workspace" : "vector-workspace", kernels[2]},
    }};
    const std::array<stream_k_arm, 5> workspace_campaign_arms{{
        {"original", kernels[0]}, {"scalar-workspace", kernels[1]},
        {"ds-vector-workspace", kernels[2]}, {"dpp-vector-workspace", kernels[3]},
        {"wide128-quad-workspace", kernels[4]},
    }};
    std::array<stream_k_arm, 5> campaign_arms{};
    std::span<const stream_k_arm> variant_arms(four_part_arms);
    if (campaign) {
        for (unsigned arm = 0; arm < campaign->arms; ++arm)
            campaign_arms[arm] = {campaign->labels[arm], kernels[arm]};
        variant_arms = std::span(campaign_arms).first(campaign->arms);
    } else if (combined)
        variant_arms = combined_arms;
    else if (workspace_compound || workspace_quad)
        variant_arms = std::span(workspace_campaign_arms).first(workspace_compound ? 5 : 4);
    else if (workspace_comparison)
        variant_arms = workspace_arms;
    const auto part_count_arms = [&](const stream_k_pair& pair) {
        return std::array{stream_k_arm{"original", kernels[0]}, stream_k_arm{"llvm", kernels[pair.parts - 1]}};
    };
    const auto launch = [&](stream_k_pair& pair, const stream_k_arm& arm, bool timed) {
        std::visit([](const auto& output) { output.reset(); }, d);
        flags.reset();
        pair.workspace.reset();
        std::size_t bytes = pair.packet.size();
        void* extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, pair.packet.data(),
                      HIP_LAUNCH_PARAM_BUFFER_SIZE, &bytes, HIP_LAUNCH_PARAM_END};
        if (timed)
            check(hipEventRecord(hip.start, hip.stream), "start Stream-K timing");
        check(hipExtModuleLaunchKernel(arm.function, test.grid * tile.threads, 1, 1,
                                       tile.threads, 1, 1, 0, hip.stream, nullptr, extra,
                                       nullptr, nullptr, 0), catalog_parts ? "launch Stream-K catalog" : "launch row 162 Stream-K");
        if (timed)
            check(hipEventRecord(hip.stop, hip.stream), "stop Stream-K timing");
        check(hipStreamSynchronize(hip.stream),
              catalog_parts ? "synchronize Stream-K catalog" : "synchronize row 162 Stream-K");
    };

    const auto verify = [&](stream_k_pair& pair, const stream_k_arm& arm) {
        launch(pair, arm, false);
        const auto workspace = pair.workspace.read("workspace");
        const auto counters = flags.read("flags");
        if (!std::equal(counters.begin(), counters.end(), flags.pristine.begin() + flags.guard))
            throw std::runtime_error("Stream-K failed to restore a queue or arrival counter");

        const auto label = arm.label;
        std::visit([&](auto& allocation) {
            const auto output = allocation.read("D");
            for (std::size_t slot = 0; slot < output.size(); ++slot) {
                const float value = k0_bench::stream_k::expected_output(data, pair.reference,
                    epilogue ? &*epilogue : nullptr, slot, tile, whole_tiles);
                const auto expected = narrow_output ? k0_bench::encode_narrow(value, output_format)
                                                    : std::bit_cast<std::uint32_t>(value);
                if (output[slot] != expected)
                    throw std::runtime_error(std::string(label) + " " + std::string(test.dimensions.name)
                        + " " + std::to_string(pair.parts) + " parts differ at D slot " + std::to_string(slot));
            }
        }, d);
        unsigned checked_partials = 0;
        for (unsigned output_tile = whole_tiles; output_tile < tiles; ++output_tile) {
            const auto batch = output_tile / (rows * columns);
            const auto first_row = output_tile % rows * tile.rows;
            const auto first_col = output_tile / rows % columns * tile.columns;
            for (unsigned lane_slot = 0; lane_slot < tile_values; ++lane_slot) {
                const auto [tile_row, tile_col] = layout.cell(lane_slot);
                const auto row = first_row + tile_row;
                const auto col = first_col + tile_col;
                if (row >= args.m || col >= args.n)
                    continue;
                for (unsigned part = 0; part < pair.parts; ++part) {
                    const auto slot = (std::size_t{output_tile - whole_tiles} * pair.parts + part)
                        * tile_values + lane_slot;
                    ++checked_partials;
                    const auto expected = std::bit_cast<std::uint32_t>(pair.reference.partial(batch, part, row, col));
                    if (workspace[slot] != expected)
                        throw std::runtime_error(std::string(label) + " " + std::string(test.dimensions.name)
                            + " " + std::to_string(pair.parts) + " parts differ at workspace slot "
                            + std::to_string(slot));
                }
            }
        }
        const auto record = catalog_parts ? "stream_k_catalog_verified" : "row162_verified";
        std::cout << record << '\t' << test.dimensions.name << '\t' << pair.parts << '\t' << label << '\t'
                  << args.m * args.n * args.batches << '\t' << checked_partials << '\n';
    };
    const auto record = catalog_parts ? "stream_k_catalog_problem" : "row162_problem";
    std::cout << record << '\t' << test.dimensions.name << '\t' << args.m << '\t'
              << args.n << '\t' << args.k << '\t' << args.batches << '\t' << test.grid << '\n';
    const auto verify_all = [&] {
        if (fixed_parts) {
            for (const auto& arm : variant_arms)
                verify(pairs.front(), arm);
        } else {
            for (auto& pair : pairs)
                for (const auto& arm : part_count_arms(pair))
                    verify(pair, arm);
        }
    };
    verify_all();
    if (!rounds)
        return;

    check(hipEventCreate(&hip.start), "create Stream-K start event");
    check(hipEventCreate(&hip.stop), "create Stream-K stop event");
    const bool buffer_samples = campaign || catalog_parts.has_value();
    std::ostringstream pending_samples;
    const auto sample = [&](stream_k_pair& pair, const stream_k_arm& arm, int round, std::size_t position) {
        launch(pair, arm, round >= 0);
        if (round < 0)
            return;
        float milliseconds{};
        const auto measure = catalog_parts ? "measure Stream-K catalog pair"
            : workspace_bss ? "measure row 166 Stream-K"
            : workspace_comparison ? "measure row 165 Stream-K" : "measure row 162 Stream-K";
        check(hipEventElapsedTime(&milliseconds, hip.start, hip.stop), measure);
        if (!std::isfinite(milliseconds) || milliseconds <= 0)
            throw std::runtime_error(catalog_parts ? "invalid Stream-K catalog timing"
                : workspace_bss ? "invalid row 166 timing"
                : workspace_comparison ? "invalid row 165 timing" : "invalid row 162 timing");
        const auto record = catalog_parts ? "stream_k_catalog_sample"
            : campaign ? campaign->sample_record : workspace_bss ? "row166_workspace_sample"
            : workspace_comparison ? "row165_workspace_sample"
            : combined ? "row162_combined_sample"
            : fixed_parts ? "row162_four_sample" : "row162_sample";
        std::ostream& output = buffer_samples ? pending_samples : std::cout;
        output << record << '\t' << round << '\t' << position << '\t' << pair.parts << '\t'
                  << arm.label << '\t' << 1000 * milliseconds << '\n';
    };
    for (int round = -warmups; round < rounds; ++round) {
        const auto index = static_cast<std::size_t>(static_cast<std::int64_t>(round) + warmups);
        if (workspace_compound || workspace_quad || (campaign && campaign->arms >= 4)) {
            const std::span<const workspace_round> schedule = workspace_compound || (campaign && campaign->arms == 5)
                ? std::span<const workspace_round>(row165_compound_order) : row165_workspace_order;
            const auto& order = schedule[index % schedule.size()];
            for (std::size_t position = 0; position < variant_arms.size(); ++position)
                sample(pairs.front(), variant_arms[order[position]], round, position);
        } else if (combined || campaign || workspace_comparison) {
            const auto& order = three_arm_order[index % three_arm_order.size()];
            for (std::size_t position = 0; position < variant_arms.size(); ++position)
                sample(pairs.front(), variant_arms[order[position]], round, position);
        } else if (fixed_parts) {
            // Over four rounds, each arm visits every position and follows each other arm once.
            constexpr std::array order{0u, 1u, 3u, 2u};
            for (std::size_t position = 0; position < order.size(); ++position) {
                const auto& arm = four_part_arms[(index + order[position]) % order.size()];
                sample(pairs.front(), arm, round, position);
            }
        } else {
            for (std::size_t position = 0; position < pairs.size(); ++position) {
                auto& pair = pairs[(index + position) % pairs.size()];
                const auto arms = part_count_arms(pair);
                const auto first = (index + pair.parts) % 2;
                sample(pair, arms[first], round, position);
                sample(pair, arms[1 - first], round, catalog_parts ? position + 1 : position);
            }
        }
    }
    verify_all();
    if (buffer_samples)
        std::cout << pending_samples.str();
}

void select_stream_k_device(bool catalog = false) {
    check(hipSetDevice(0), catalog ? "select Stream-K catalog device" : "select row 162 device");
    hipDeviceProp_t properties{};
    check(hipGetDeviceProperties(&properties, 0),
          catalog ? "read Stream-K catalog device properties" : "read row 162 device properties");
    const auto arch = std::string_view(properties.gcnArchName);
    if (arch.substr(0, arch.find(':')) != "gfx950")
        throw std::runtime_error(catalog ? "Stream-K catalog verification requires gfx950"
                                         : "row 162 Stream-K requires gfx950");
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << properties.name << '\t' << arch << '\t'
              << properties.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';
}

hipFunction_t load_kernel(launch_context& hip, const char* image, const char* symbol,
                          const char* load_operation, const char* lookup_operation) {
    hipModule_t module{};
    check(hipModuleLoad(&module, image), load_operation);
    hip.modules.push_back(module);
    hipFunction_t function{};
    check(hipModuleGetFunction(&function, module, symbol), lookup_operation);
    return function;
}

hipFunction_t load_stream_k_image(launch_context& hip, const char* image, const char* symbol, bool catalog = false) {
    return load_kernel(hip, image, symbol,
                       catalog ? "load Stream-K catalog code object" : "load row 162 code object",
                       catalog ? "look up Stream-K catalog symbol" : "look up row 162 symbol");
}

int read_stream_k_count(std::string_view text) {
    int count{};
    const auto* end = text.data() + text.size();
    const auto [next, error] = std::from_chars(text.data(), end, count);
    if (error != std::errc{} || next != end || count < 0)
        throw std::invalid_argument("expected a nonnegative Stream-K repetition count");
    return count;
}

int run_stream_k_comparison(int argc, char** argv, stream_k_comparison comparison) {
    const bool fixed_parts = comparison != stream_k_comparison::part_counts;
    const bool combined = comparison == stream_k_comparison::combined_variants;
    const auto* campaign = find_row162_campaign(comparison);
    const bool workspace_compound = comparison == stream_k_comparison::workspace_compound;
    const bool workspace_quad = comparison == stream_k_comparison::workspace_quad;
    const bool workspace_vectors = comparison == stream_k_comparison::workspace_vectors;
    const bool workspace_bss = comparison == stream_k_comparison::workspace_bss;
    const bool workspace_comparison = workspace_compound || workspace_quad || workspace_vectors || workspace_bss;
    const auto image_count = campaign ? campaign->arms
        : combined || workspace_vectors || workspace_bss ? 3u : workspace_compound ? 5u : 4u;
    const auto action = argc >= 3 ? std::string_view(argv[2]) : std::string_view{};
    const int verify_argc = static_cast<int>(image_count) + 4;
    if ((action != "verify" || argc != verify_argc) && (action != "time" || argc != verify_argc + 2)) {
        if (campaign)
            throw std::invalid_argument("expected " + std::string(campaign->option)
                + " verify|time ORIGINAL ORIGINAL_SYMBOL " + std::string(campaign->image_arguments)
                + " [WARMUPS ROUNDS]");
        if (workspace_bss)
            throw std::invalid_argument(
                "expected --stream-k-row166-workspace verify|time ORIGINAL ORIGINAL_SYMBOL SCALAR QUAD [WARMUPS ROUNDS]");
        if (workspace_compound)
            throw std::invalid_argument(
                "expected --stream-k-row165-workspace-compound verify|time ORIGINAL ORIGINAL_SYMBOL SCALAR DS_VECTOR DPP_VECTOR COMPOUND [WARMUPS ROUNDS]");
        if (workspace_quad)
            throw std::invalid_argument(
                "expected --stream-k-row165-workspace-quad verify|time ORIGINAL ORIGINAL_SYMBOL SCALAR DS_VECTOR DPP_VECTOR [WARMUPS ROUNDS]");
        if (workspace_vectors)
            throw std::invalid_argument(
                "expected --stream-k-row165-workspace verify|time ORIGINAL ORIGINAL_SYMBOL SCALAR VECTOR [WARMUPS ROUNDS]");
        if (combined)
            throw std::invalid_argument(
                "expected --stream-k-row162-combined verify|time ORIGINAL ORIGINAL_SYMBOL WIDE128 COMBINED [WARMUPS ROUNDS]");
        throw std::invalid_argument(fixed_parts
            ? "expected --stream-k-row162-four verify|time ORIGINAL ORIGINAL_SYMBOL SCALAR_BASELINE LOAD128 SCALAR_PREFETCH [WARMUPS ROUNDS]"
            : "expected --stream-k-row162 verify|time ORIGINAL ORIGINAL_SYMBOL SPLIT2 SPLIT3 SPLIT4 [WARMUPS ROUNDS]");
    }
    const int warmups = action == "time" ? read_stream_k_count(argv[verify_argc]) : 0;
    const int rounds = action == "time" ? read_stream_k_count(argv[verify_argc + 1]) : 0;
    if (action == "time" && rounds == 0)
        throw std::invalid_argument("Stream-K timing requires at least one round");
    if (workspace_compound && action == "time"
        && (!warmups || warmups % row165_compound_order.size() || rounds % row165_compound_order.size()))
        throw std::invalid_argument("row 165 five-arm timing requires positive multiples of 20 for warmups and rounds");
    if (campaign && action == "time") {
        const auto cycle = campaign->arms * (campaign->arms - 1);
        if (!warmups || warmups % cycle || rounds % cycle)
            throw std::invalid_argument("row 162 timing requires positive multiples of "
                                        + std::to_string(cycle) + " for warmups and rounds");
    }
    if (workspace_quad && action == "time"
        && (!warmups || warmups % row165_workspace_order.size() || rounds % row165_workspace_order.size()))
        throw std::invalid_argument("row 165 four-arm timing requires positive multiples of 12 for warmups and rounds");
    if (workspace_bss && action == "time"
        && (!warmups || warmups % three_arm_order.size() || rounds % three_arm_order.size()))
        throw std::invalid_argument("row 166 timing requires positive multiples of 6 for warmups and rounds");
    if (workspace_comparison && std::string_view(argv[4]).empty())
        throw std::invalid_argument(workspace_bss ? "row 166 verification requires the original kernel symbol"
                                                  : "row 165 verification requires the original kernel symbol");

    select_stream_k_device(workspace_comparison);

    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create Stream-K stream");
    const auto* split4_symbol = workspace_bss ? "tensilelite_stream_k5_split4_depth128_128x32_bf16"
        : workspace_comparison ? "tensilelite_stream_k5_split4_depth128_128x32_hhs"
                               : "tensilelite_stream_k5_split4_depth128";
    const std::array<const char*, 5> symbols{
        argv[4],
        fixed_parts ? split4_symbol : "tensilelite_stream_k5_split2_depth128",
        fixed_parts ? split4_symbol : "tensilelite_stream_k5_split3_depth128",
        split4_symbol,
        split4_symbol,
    };
    const std::array<const char*, 5> images{
        argv[3], argv[5], argv[6], image_count >= 4 ? argv[7] : nullptr, image_count == 5 ? argv[8] : nullptr,
    };
    stream_k_kernels kernels{};
    for (std::size_t i = 0; i < image_count; ++i)
        kernels[i] = load_stream_k_image(hip, images[i], symbols[i], workspace_comparison);
    if (workspace_comparison) {
        const auto& profile = workspace_bss ? k0_bench::stream_k::row166_bss : k0_bench::stream_k::row165;
        const auto run = [&](const k0_bench::stream_k::verification_case& test, int repetitions, int samples) {
            run_stream_k_case(hip, kernels, test, repetitions, samples, comparison, profile.parts,
                              profile.workspace, profile.formats, profile.operands);
        };
        for (const auto& test : profile.cases)
            run(test, 0, 0);
        if (rounds)
            run(profile.cases.front(), warmups, rounds);
        return 0;
    }
    run_stream_k_case(hip, kernels, k0_bench::stream_k::row162_edge, 0, 0, comparison);
    run_stream_k_case(hip, kernels, k0_bench::stream_k::row162_dense, warmups, rounds, comparison);
    return 0;
}

int run_stream_k_catalog(int argc, char** argv) {
    const std::string_view action = argc > 2 ? argv[2] : "";
    const bool timing = action == "time";
    if ((!timing && (argc != 8 || action != "verify")) || (timing && argc != 10))
        throw std::invalid_argument(
            "expected --stream-k-catalog verify ROW ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL, or "
            "--stream-k-catalog time PROFILE ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL WARMUPS ROUNDS");
    const auto* profile = k0_bench::stream_k::find_catalog_profile(argv[3]);
    if (!profile)
        throw std::invalid_argument(
            "unsupported Stream-K catalog row; use 31, 111, 158, 161, 162-bss, 165, 166, 166-bss, 169, "
            "170, 174, 175, 180-32x64-hss-kn, 181, 181-mixed-bbs-kn, 193-mixed-bbs-kk, "
            "181-mixed-bbs-mk, 162-mixed-bbs-mn, 153-32x64-hhs-mn-packed or 180-32x64-hhs-mk-packed");
    const auto* bbs = k0_bench::stream_k::find_bbs_mixed_comparison(argv[3]);
    if (timing && profile != &k0_bench::stream_k::row180_32x64_hss_kn && !bbs)
        throw std::invalid_argument("Stream-K catalog timing requires a named row180 or mixed BBS candidate");
    const int warmups = timing ? read_stream_k_count(argv[8]) : 0;
    const int rounds = timing ? read_stream_k_count(argv[9]) : 0;
    if (timing && (!rounds || rounds % 2 || warmups % 2))
        throw std::invalid_argument("Stream-K paired timing requires even warmups and positive even rounds");
    if (std::string_view(argv[5]).empty() || std::string_view(argv[7]).empty())
        throw std::invalid_argument("Stream-K catalog verification requires both kernel symbols");

    select_stream_k_device(true);
    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create Stream-K stream");
    stream_k_kernels kernels{};
    kernels[0] = load_stream_k_image(hip, argv[4], argv[5], true);
    kernels[profile->parts - 1] = load_stream_k_image(hip, argv[6], argv[7], true);
    if (bbs || profile->workspace.native_wave_rows) {
        const auto check_lds = [](hipFunction_t function, unsigned expected, std::string_view arm) {
            int bytes{};
            check(hipFuncGetAttribute(&bytes, HIP_FUNC_ATTRIBUTE_SHARED_SIZE_BYTES, function),
                  "read Stream-K static LDS");
            if (bytes < 0 || static_cast<unsigned>(bytes) != expected)
                throw std::runtime_error(std::string(arm) + " static LDS has " + std::to_string(bytes)
                    + " bytes, expected " + std::to_string(expected));
            return bytes;
        };
        const auto original_lds = check_lds(kernels[0], bbs ? bbs->original_lds_bytes : 101376u, "original");
        const auto llvm_lds = check_lds(kernels[profile->parts - 1],
            bbs ? k0_bench::stream_k::bbs_mixed_llvm_lds_bytes : 6788u, "LLVM");
        std::cout << "stream_k_catalog_lds\t" << argv[3] << '\t' << original_lds << '\t' << llvm_lds << '\n';
    }
    std::cout << "stream_k_catalog_profile\t" << argv[3] << '\t'
              << static_cast<unsigned>(profile->cases.front().depth) << '\t' << profile->parts << '\n';
    const auto run = [&](const auto& test, int repetitions, int samples) {
        run_stream_k_case(hip, kernels, test, repetitions, samples, stream_k_comparison::part_counts,
                          profile->parts, profile->workspace, profile->formats, profile->operands);
    };
    for (const auto& test : profile->cases)
        run(test, 0, 0);
    if (rounds)
        run(profile->cases.front(), warmups, rounds);
    return 0;
}

void submit_raw_kernel(launch_context& hip, hipFunction_t function, void* packet, std::size_t bytes,
                       unsigned groups, unsigned threads, const char* operation) {
    void* extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, packet, HIP_LAUNCH_PARAM_BUFFER_SIZE, &bytes,
                  HIP_LAUNCH_PARAM_END};
    check(hipModuleLaunchKernel(function, groups, 1, 1, threads, 1, 1, 0, hip.stream, nullptr, extra), operation);
}

void verify_gfx942_split_case(launch_context& hip, const std::array<kernel, 2>& arms, hipModule_t converter,
                              const k0_bench::split_k::narrow_split_profile& profile,
                              const k0_bench::split_k::narrow_case& test, std::string_view row,
                              std::optional<bool> half_bias = std::nullopt) {
    namespace split_k = k0_bench::split_k;
    namespace codegen = tensilelite::codegen;
    const auto geometry = profile.geometry;
    const auto splits = static_cast<unsigned>(profile.workspace.planes);
    const auto width = static_cast<unsigned>(test.width);
    const bool round_robin = profile.workspace.order == split_k::split_workgroup_order::round_robin;
    const bool compact = profile.packet == split_k::epilogue_packet::compact;
    k0_bench::problem data(test.dimensions);
    k0_bench::pack_operands(data, test.dimensions, profile.operands);
    if (profile.format == codegen::k0_output_format::bf16)
        k0_bench::encode_bf16_inputs(data);
    auto& args = data.args;
    args.groups = ((args.m + geometry.rows - 1) / geometry.rows)
        * ((args.n + geometry.columns - 1) / geometry.columns) * args.batches;
    args.wgm = profile.workgroup_word;
    const auto narrow = [&](float value) { return k0_bench::encode_narrow(value, profile.format); };
    std::vector<std::uint16_t> narrow_c(data.c.size()), expected_d(data.expected.size());
    std::ranges::transform(data.c, narrow_c.begin(), narrow);

    std::optional<k0_bench::epilogue_fixture> epilogue;
    std::optional<buffer> scale, bias;
    if (half_bias) {
        epilogue.emplace(data, codegen::Activation::Relu, *half_bias, 0, 0);
        const auto scale_bytes = std::as_bytes(std::span(epilogue->scale));
        const auto bias_bytes = *half_bias ? std::as_bytes(std::span(epilogue->half_bias))
                                           : std::as_bytes(std::span(epilogue->bias));
        scale.emplace(scale_bytes.size());
        bias.emplace(bias_bytes.size());
        check(hipMemcpy(scale->address, scale_bytes.data(), scale_bytes.size(), hipMemcpyHostToDevice),
              "upload gfx942 split-K scale");
        check(hipMemcpy(bias->address, bias_bytes.data(), bias_bytes.size(), hipMemcpyHostToDevice),
              "upload gfx942 split-K bias");
        epilogue->args.scale = reinterpret_cast<std::uint64_t>(scale->address);
        epilogue->args.bias = reinterpret_cast<std::uint64_t>(bias->address);
    }
    std::ranges::transform(epilogue ? epilogue->expected : data.expected, expected_d.begin(), narrow);
    const k0_bench::split_workspace_reference reference(args, false, profile.depth, splits);
    const std::vector<float> pristine_workspace(reference.values.size(), k0_bench::unwritten);
    const std::vector<std::uint16_t> pristine_d(expected_d.size(), narrow(k0_bench::unwritten));
    std::vector<float> observed_workspace(reference.values.size());
    std::vector<std::uint16_t> observed_d(expected_d.size());
    buffer a(data.a.size() * sizeof(data.a[0])), b(data.b.size() * sizeof(data.b[0]));
    buffer c(narrow_c.size() * sizeof(narrow_c[0]));
    matrix_batches d(1, pristine_d.size() * sizeof(pristine_d[0]), 16);
    matrix_batches workspace(1, pristine_workspace.size() * sizeof(pristine_workspace[0]), 16);
    args.a = reinterpret_cast<std::uint64_t>(a.address);
    args.b = reinterpret_cast<std::uint64_t>(b.address);
    args.c = reinterpret_cast<std::uint64_t>(c.address);
    args.d = d.addresses[0] + d.offset;
    const auto workspace_base = workspace.addresses[0] + workspace.offset;
    check(hipMemcpy(a.address, data.a.data(), data.a.size() * sizeof(data.a[0]), hipMemcpyHostToDevice), "upload gfx942 split-K A");
    check(hipMemcpy(b.address, data.b.data(), data.b.size() * sizeof(data.b[0]), hipMemcpyHostToDevice), "upload gfx942 split-K B");
    check(hipMemcpy(c.address, narrow_c.data(), narrow_c.size() * sizeof(narrow_c[0]), hipMemcpyHostToDevice), "upload gfx942 split-K C");

    auto gemm = k0_bench::split_workspace_packet(args, workspace_base, false, splits, round_robin, profile.format);
    gemm.gsu |= profile.stagger_word << 16;
    auto compact_gemm = split_k::compact_packet(gemm);
    const std::span<std::byte> compact_bytes = std::as_writable_bytes(std::span(compact_gemm));
    const auto gemm_bytes = compact ? compact_bytes : std::as_writable_bytes(std::span(&gemm, 1));
    const auto output_request = k0_bench::split_workspace_output_request(args, workspace_base, profile.format,
                                                                         splits);
    const auto launch = [&](hipFunction_t function, void* packet, std::size_t bytes, unsigned groups,
                            unsigned threads, const char* operation) {
        submit_raw_kernel(hip, function, packet, bytes, groups, threads, operation);
        check(hipStreamSynchronize(hip.stream), "synchronize gfx942 split-K");
    };
    const auto convert = [&](auto& conversion) {
        const auto elements_per_group = conversion.work_group_size * width;
        if (conversion.symbol.back() != static_cast<char>('0' + width)
            || conversion.work_groups != (reference.plane + elements_per_group - 1) / elements_per_group)
            throw std::runtime_error("gfx942 split-K conversion width or grid disagrees with the pinned host");
        hipFunction_t function{};
        check(hipModuleGetFunction(&function, converter, conversion.symbol.data()), "look up gfx942 converter");
        launch(function, &conversion.arguments, sizeof(conversion.arguments), conversion.work_groups,
               conversion.work_group_size, "launch gfx942 split-K converter");
        return conversion.symbol;
    };
    const auto require_match = [&](const auto& observed, const auto& expected,
                                   std::string_view arm, std::string_view check_name) {
        const auto diff = std::ranges::mismatch(observed, expected);
        if (diff.in1 != observed.end())
            throw std::runtime_error(std::string(test.dimensions.name) + " " + std::string(arm) + " "
                + std::string(check_name) + " at slot " + std::to_string(diff.in1 - observed.begin()));
    };
    for (const auto& arm : arms) {
        workspace.upload(pristine_workspace.data());
        d.upload(pristine_d.data());
        launch(arm.function, gemm_bytes.data(), gemm_bytes.size(), gemm.groups, geometry.threads,
               "launch gfx942 split-K GEMM");
        workspace.download(observed_workspace.data(), "gfx942 split-K workspace");
        require_match(observed_workspace, reference.values, arm.label, "FP32 workspace differs from CPU");
        d.download(observed_d.data(), "gfx942 split-K D");
        require_match(observed_d, pristine_d, arm.label, "GEMM modified final D");

        std::string_view converter_symbol;
        if (compact) {
            auto conversion = codegen::describe_k0_compact_output_conversion(output_request);
            converter_symbol = convert(conversion);
        } else {
            auto conversion = codegen::describe_k0_output_dispatch(output_request).after_gemm.value();
            if (epilogue) {
                const auto& fields = epilogue->args;
                conversion.arguments.bias = fields.bias;
                conversion.arguments.scale_alpha_vector = fields.scale;
                conversion.arguments.stride_bias = fields.bias_stride;
                conversion.arguments.activation_alpha = fields.activation_alpha;
                conversion.arguments.activation_beta = fields.activation_beta;
                conversion.arguments.activation_type = fields.activation_type;
                if (*half_bias)
                    conversion.symbol = split_k::half_bias_converter(splits, width);
            }
            converter_symbol = convert(conversion);
        }
        d.download(observed_d.data(), "gfx942 split-K D");
        require_match(observed_d, expected_d, arm.label, "narrow output or padding differs from CPU");
        workspace.download(observed_workspace.data(), "gfx942 split-K workspace");
        require_match(observed_workspace, reference.values, arm.label, "conversion modified the workspace");
        std::cout << (row == "119" ? "row119_verified" : "four_split_verified") << '\t'
                  << test.dimensions.name << '\t' << arm.label << '\t'
                  << converter_symbol << '\t' << reference.values.size() << '\t' << observed_d.size();
        if (half_bias)
            std::cout << '\t' << (*half_bias ? "FP16 bias, scale and ReLU" : "FP32 bias, scale and ReLU");
        std::cout << '\n';
    }
}

int run_gfx942_split(int argc, char** argv, bool four_planes) {
    namespace split_k = k0_bench::split_k;
    const auto pair_start = four_planes ? 4 : 3;
    if (argc != pair_start + 5 || std::string_view(argv[2]) != "verify") {
        if (four_planes)
            throw std::invalid_argument(
                "expected --gfx942-four-split verify 32|95|303 ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL CONVERTER");
        throw std::invalid_argument("expected --gfx942-row119 verify ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL CONVERTER");
    }
    const std::string_view row = four_planes ? argv[3] : "119";
    const auto* profile = four_planes ? split_k::four_split_catalog(row) : &split_k::row119;
    if (!profile)
        throw std::invalid_argument("four-plane gfx942 verification supports rows 32, 95 and 303");
    if (std::string_view(argv[pair_start + 1]).empty() || std::string_view(argv[pair_start + 3]).empty())
        throw std::invalid_argument(four_planes ? "gfx942 four-plane verification requires both GEMM symbols"
                                                : "gfx942 row119 verification requires both GEMM symbols");

    check(hipSetDevice(0), "select gfx942 split-K device");
    hipDeviceProp_t properties{};
    check(hipGetDeviceProperties(&properties, 0), "read gfx942 split-K device properties");
    const std::string_view arch(properties.gcnArchName);
    if (arch.substr(0, arch.find(':')) != "gfx942")
        throw std::runtime_error("split-K verification requires gfx942");
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << properties.name << '\t' << arch << '\t'
              << properties.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';

    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create gfx942 split-K stream");
    const auto load = [&](const char* image) {
        hipModule_t module{};
        check(hipModuleLoad(&module, image), "load gfx942 split-K code object");
        hip.modules.push_back(module);
        return module;
    };
    std::array<kernel, 2> arms{kernel{"original"}, kernel{"llvm"}};
    check(hipModuleGetFunction(&arms[0].function, load(argv[pair_start]), argv[pair_start + 1]),
          "look up original gfx942 split-K symbol");
    check(hipModuleGetFunction(&arms[1].function, load(argv[pair_start + 2]), argv[pair_start + 3]),
          "look up LLVM gfx942 split-K symbol");
    const auto converter = load(argv[pair_start + 4]);
    for (std::size_t i = 0; i < profile->cases.size(); ++i) {
        const auto& test = profile->cases[i];
        verify_gfx942_split_case(hip, arms, converter, *profile, test, row);
        if (profile->packet == split_k::epilogue_packet::full && i < 3)
            for (bool half_bias : {false, true})
                verify_gfx942_split_case(hip, arms, converter, *profile, test, row, half_bias);
    }
    return 0;
}

struct row246_arm {
    std::string_view label;
    hipFunction_t main;
    hipFunction_t converter;
};

void run_gfx1250_row246_pair(launch_context& hip, const std::array<row246_arm, 2>& arms,
                           const k0_bench::gfx1250_row246::parallel_profile& profile,
                           int warmups, int rounds, std::ostream& out) {
    namespace row246 = k0_bench::gfx1250_row246;
    const row246::fixture data(profile);
    buffer a(data.a.size() * sizeof(data.a[0])), b(data.b.size() * sizeof(data.b[0]));
    buffer c(data.c.size() * sizeof(data.c[0]));
    stream_k_guarded_u32 workspace(data.workspace.size(), std::bit_cast<std::uint32_t>(row246::poison));
    const auto d_canary = k0_bench::encode_narrow(row246::poison, row246::format);
    stream_k_guarded_u16 d(data.d.size(), d_canary);
    const auto addresses = row246::arguments(reinterpret_cast<std::uint64_t>(a.address),
        reinterpret_cast<std::uint64_t>(b.address), reinterpret_cast<std::uint64_t>(c.address),
        d.address(), profile);
    const auto output = row246::output_dispatch(addresses, workspace.address(), profile);
    auto conversion = output.after_gemm.value();
    auto packet = row246::pack_gemm(row246::bind_workspace(addresses, output), workspace.address(), profile.schedule);
    const auto upload = [](const buffer& target, const auto& input, const char* operation) {
        check(hipMemcpy(target.address, input.data(), input.size() * sizeof(input[0]), hipMemcpyHostToDevice), operation);
    };
    upload(a, data.a, "upload row 246 A");
    upload(b, data.b, "upload row 246 B");
    upload(c, data.c, "upload row 246 C");

    const auto main = [&](const row246_arm& variant) {
        submit_raw_kernel(hip, variant.main, packet.data(), packet.size(), profile.schedule.workgroups, row246::threads,
                          "launch row 246 main kernel");
    };
    const auto convert = [&](const row246_arm& variant) {
        // HIP fills the implicit AMDHSA arguments after this 128-byte explicit packet.
        submit_raw_kernel(hip, variant.converter, &conversion.arguments, sizeof(conversion.arguments),
                          conversion.work_groups, conversion.work_group_size, "launch row 246 converter");
    };
    const auto sync = [&] { check(hipStreamSynchronize(hip.stream), "synchronize row 246 stream"); };
    const auto reset = [&] { workspace.reset(); d.reset(); };
    const auto stride_label = profile.tail_k
        ? " A stride " + std::to_string(addresses.stride_a) + ", B stride " + std::to_string(addresses.stride_b)
        : std::string{};
    const auto verify_all = [&] {
        for (const auto& variant : arms) {
            const auto label = std::string(variant.label) + stride_label;
            const auto verify_workspace = [&] {
                const auto values = workspace.read(label + " workspace");
                for (std::size_t slot = 0; slot < values.size(); ++slot)
                    if (values[slot] != std::bit_cast<std::uint32_t>(data.workspace[slot]))
                        throw std::runtime_error(label + " workspace mismatch at slot " + std::to_string(slot));
            };
            reset();
            main(variant);
            sync();
            verify_workspace();
            if (!std::ranges::all_of(d.read(label + " D after main"),
                                     [d_canary](auto value) { return value == d_canary; }))
                throw std::runtime_error(label + " main kernel modified final D");
            convert(variant);
            sync();
            verify_workspace();
            const auto values = d.read(label + " D after conversion");
            const auto mismatch = std::ranges::mismatch(values, data.d);
            if (mismatch.in1 != values.end())
                throw std::runtime_error(label + " D mismatch at slot " + std::to_string(mismatch.in1 - values.begin()));
            out << profile.report_prefix << "_verified\t" << variant.label << '\t' << data.workspace.size()
                      << '\t' << data.d.size() << '\t' << conversion.symbol << '\n';
        }
    };
    if (profile.tail_k)
        out << profile.report_prefix << "_strides\t" << addresses.stride_a << '\t' << addresses.stride_b << '\n';
    out << profile.report_prefix << "_problem\t" << profile.matrix[0] << '\t' << profile.matrix[1] << '\t' << profile.k_elements()
              << "\t1\t" << profile.split_count() << '\n';
    verify_all();
    if (!rounds)
        return;

    struct sample { int round; unsigned position; std::string_view label; float microseconds; };
    std::vector<sample> results;
    for (int round = -warmups; round < rounds; ++round)
        for (unsigned position = 0; position < arms.size(); ++position) {
            const auto order = (static_cast<std::int64_t>(round) + warmups + position) % arms.size();
            const auto& variant = arms[order];
            reset();
            if (round >= 0)
                check(hipEventRecord(hip.start, hip.stream), "start row 246 pair timing");
            main(variant);
            convert(variant);
            if (round >= 0)
                check(hipEventRecord(hip.stop, hip.stream), "stop row 246 pair timing");
            sync();
            if (round >= 0) {
                float milliseconds{};
                check(hipEventElapsedTime(&milliseconds, hip.start, hip.stop), "measure row 246 kernel pair");
                if (!std::isfinite(milliseconds) || milliseconds <= 0)
                    throw std::runtime_error("invalid row 246 pair timing");
                results.push_back({round, position, variant.label, milliseconds * 1000});
            }
        }
    verify_all();
    for (const auto& result : results)
        out << profile.report_prefix << "_sample\t" << result.round << '\t' << result.position << '\t'
                  << result.label << '\t' << result.microseconds << '\n';
}

int run_gfx1250_row246_parallel(int argc, char** argv, const k0_bench::gfx1250_row246::parallel_profile& profile) {
    namespace row246 = k0_bench::gfx1250_row246;
    const auto action = argc > 2 ? std::string_view(argv[2]) : std::string_view{};
    if (!((action == "verify" && argc == 8) || (action == "time" && argc == 10)))
        throw std::invalid_argument("expected " + std::string(profile.option) +
                                    " verify|time ORIGINAL_MAIN ORIGINAL_SYMBOL ORIGINAL_CONVERTER "
                                    "LLVM_MAIN LLVM_CONVERTER [WARMUPS ROUNDS]");
    const auto count = [](std::string_view text, int minimum) {
        int number{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        if (error != std::errc{} || end != text.data() + text.size() || number < minimum)
            throw std::invalid_argument("expected nonnegative warmups and positive timing rounds");
        return number;
    };
    const int warmups = action == "time" ? count(argv[8], 0) : 0;
    const int rounds = action == "time" ? count(argv[9], 1) : 0;
    if (std::string_view(argv[4]).empty())
        throw std::invalid_argument("row 246 requires the pinned original main symbol");

    check(hipSetDevice(0), "select gfx1250 device");
    hipDeviceProp_t properties{};
    check(hipGetDeviceProperties(&properties, 0), "read gfx1250 device properties");
    const std::string_view arch(properties.gcnArchName);
    if (arch.substr(0, arch.find(':')) != "gfx1250")
        throw std::runtime_error("row 246 device verification requires gfx1250");
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << properties.name << '\t' << arch << '\t'
              << properties.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';

    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create row 246 stream");
    const auto load = [&](const char* image, const char* symbol) {
        return load_kernel(hip, image, symbol, "load row 246 code object", "look up row 246 symbol");
    };
    const std::array arms{
        row246_arm{"native", load(argv[3], argv[4]), load(argv[5], profile.converter.data())},
        row246_arm{"llvm", load(argv[6], profile.llvm_main), load(argv[7], profile.converter.data())},
    };

    if (rounds) {
        check(hipEventCreate(&hip.start), "create row 246 start event");
        check(hipEventCreate(&hip.stop), "create row 246 stop event");
    }
    std::ostringstream stride_results;
    std::ostream& out = profile.tail_k ? static_cast<std::ostream&>(stride_results) : std::cout;
    auto shape = profile;
    for (const auto dense : row246::operand_stride_cases(profile)) {
        shape.dense_operands = dense;
        run_gfx1250_row246_pair(hip, arms, shape, warmups, rounds, out);
    }
    if (profile.tail_k)
        std::cout << stride_results.str();
    return 0;
}

struct gfx1250_static_pair_inputs {
    k0_bench::launch_args args;
    tensilelite::stream_k::words schedule;
    unsigned threads;
    float poison;
    std::uint32_t flag_canary;
    std::vector<std::uint16_t> a, b, c, expected_d;
    std::vector<std::uint32_t> expected_workspace;
};

gfx1250_static_pair_inputs row30_pair_inputs() {
    namespace row = k0_bench::gfx1250_row30;
    row::fixture data;
    std::vector<std::uint16_t> expected_d(row::batches * row::matrix);
    for (unsigned slot = 0; slot < expected_d.size(); ++slot)
        expected_d[slot] = row::expected_d(slot);
    return {row::arguments(0, 0, 0, 0), row::schedule, row::threads, row::poison, row::flag_canary,
            std::move(data.a), std::move(data.b), std::move(data.c), std::move(expected_d), {}};
}

gfx1250_static_pair_inputs row39_pair_inputs(k0_bench::gfx1250_row39::launch route) {
    namespace row = k0_bench::gfx1250_row39;
    row::fixture data;
    std::vector<std::uint16_t> expected_d(row::batches * row::matrix);
    for (unsigned slot = 0; slot < expected_d.size(); ++slot)
        expected_d[slot] = k0_bench::encode_narrow(row::expected_d(slot + row::guards), row::format);
    std::vector<std::uint32_t> expected_workspace(route.reads_peers ? route.grid * row::tile : 0);
    for (unsigned slot = 0; slot < expected_workspace.size(); ++slot)
        expected_workspace[slot] = std::bit_cast<std::uint32_t>(row::expected_workspace(route, slot));
    return {row::arguments(0, 0, 0, 0), route.schedule(), row::threads, row::poison, row::flag_canary,
            std::move(data.a), std::move(data.b), std::move(data.c), std::move(expected_d),
            std::move(expected_workspace)};
}

int run_gfx1250_static_pair(int argc, char** argv, unsigned row) {
    namespace row30 = k0_bench::gfx1250_row30;
    namespace row39 = k0_bench::gfx1250_row39;
    const auto is_row30 = row == 30;
    const auto label = "row " + std::to_string(row);
    const auto receipt = "row" + std::to_string(row);
    const auto action = argc > 2 ? std::string_view(argv[2]) : std::string_view{};
    if (!((action == "verify" && argc == 8) || (action == "time" && argc == 10)))
        throw std::invalid_argument("expected --gfx1250-" + receipt + " verify|time "
                                    + (is_row30 ? "256" : "85|128")
                                    + " ORIGINAL ORIGINAL_SYMBOL LLVM LLVM_SYMBOL [WARMUPS ROUNDS]");
    const auto grid_arg = std::string_view(argv[3]);
    if (is_row30 ? grid_arg != "256" : grid_arg != "85" && grid_arg != "128")
        throw std::invalid_argument(label + (is_row30 ? " supports grid 256" : " supports grid 85 and 128"));
    if (std::string_view(argv[5]).empty() || std::string_view(argv[7]).empty())
        throw std::invalid_argument(label + " requires both kernel symbols");
    const auto count = [](std::string_view text, int minimum) {
        int number{};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        if (error != std::errc{} || end != text.data() + text.size() || number < minimum)
            throw std::invalid_argument("expected nonnegative warmups and positive timing rounds");
        return number;
    };
    const auto warmups = action == "time" ? count(argv[8], 0) : 0;
    const auto rounds = action == "time" ? count(argv[9], 1) : 0;
    const auto reads_peers = !is_row30 && grid_arg == "85";
    const auto row39_route = reads_peers ? row39::tree : row39::whole;
    const auto grid = is_row30 ? row30::grid : row39_route.grid;
    const auto operation = [&](const char* action, const char* object) {
        return std::string(action) + " " + label + " " + object;
    };
    const auto checked = [&](hipError_t status, const char* action, const char* object) {
        if (status != hipSuccess)
            check(status, operation(action, object).c_str());
    };
    check(hipSetDevice(0), "select gfx1250 device");
    hipDeviceProp_t properties{};
    check(hipGetDeviceProperties(&properties, 0), "read gfx1250 device properties");
    const std::string_view arch(properties.gcnArchName);
    if (arch.substr(0, arch.find(':')) != "gfx1250")
        throw std::runtime_error(label + " requires gfx1250");
    if (reads_peers && properties.multiProcessorCount < static_cast<int>(grid))
        throw std::runtime_error("row 39 grid 85 needs at least 85 active CUs for the peer schedule");
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::cout << "device\t" << properties.name << '\t' << arch << '\t'
              << properties.multiProcessorCount << '\t' << driver << '\t' << runtime << '\n';

    launch_context hip;
    checked(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create", "stream");
    const auto load = [&](const char* image, const char* symbol) {
        return load_kernel(hip, image, symbol, operation("load", "code object").c_str(),
                           operation("look up", "symbol").c_str());
    };
    const std::array arms{kernel{"native", load(argv[4], argv[5])}, kernel{"llvm", load(argv[6], argv[7])}};

    const auto data = is_row30 ? row30_pair_inputs() : row39_pair_inputs(row39_route);
    const auto canary = k0_bench::encode_narrow(data.poison, tensilelite::codegen::k0_output_format::f16);
    stream_k_guarded_u16 a(data.a.size(), canary), b(data.b.size(), canary), c(data.c.size(), canary);
    stream_k_guarded_u16 d(data.expected_d.size(), canary);
    stream_k_guarded_u32 flags(reads_peers ? grid : 1, data.flag_canary);
    std::optional<stream_k_guarded_u32> workspace;
    if (reads_peers) {
        std::fill_n(flags.pristine.begin() + flags.front_guard, grid, 0);
        workspace.emplace(data.expected_workspace.size(), std::bit_cast<std::uint32_t>(data.poison));
    }
    const auto upload = [](auto& allocation, const auto& values) {
        std::ranges::copy(values, allocation.pristine.begin() + allocation.front_guard);
        allocation.reset();
    };
    upload(a, data.a);
    upload(b, data.b);
    upload(c, data.c);
    const auto expected_flags = std::span(flags.pristine).subspan(flags.front_guard, reads_peers ? grid : 1);
    auto args = data.args;
    args.a = a.address();
    args.b = b.address();
    args.c = c.address();
    args.d = d.address();
    auto packet = k0_bench::stream_k::pack_launch(args, std::as_bytes(std::span(&data.schedule, 1)), grid, 0x401,
                                                 flags.address(), workspace ? workspace->address() : 0);
    const auto launch_operation = operation("launch", "GEMM");

    const auto run_trial = [&](const kernel& arm, bool timed) {
        d.reset();
        flags.reset();
        if (workspace)
            workspace->reset();
        if (timed)
            checked(hipEventRecord(hip.start, hip.stream), "start", "timing");
        submit_raw_kernel(hip, arm.function, packet.data(), packet.size(), grid, data.threads,
                          launch_operation.c_str());
        if (timed)
            checked(hipEventRecord(hip.stop, hip.stream), "stop", "timing");
        checked(hipStreamSynchronize(hip.stream), "synchronize", "stream");
        float milliseconds{};
        if (timed) {
            checked(hipEventElapsedTime(&milliseconds, hip.start, hip.stop), "measure", "kernel");
            if (!std::isfinite(milliseconds) || milliseconds <= 0)
                throw std::runtime_error("invalid " + label + " timing");
        }
        const auto verify = [&](auto& allocation, const auto& expected, const char* name) {
            const auto field = label + " " + std::string(arm.label) + " " + name;
            const auto values = allocation.read(field);
            const auto diff = std::ranges::mismatch(values, expected);
            if (diff.in1 != values.end())
                throw std::runtime_error(field + " mismatch at slot " + std::to_string(diff.in1 - values.begin()));
        };
        verify(a, data.a, "A");
        verify(b, data.b, "B");
        verify(c, data.c, "C");
        verify(d, data.expected_d, "D");
        verify(flags, expected_flags, "flags");
        if (workspace)
            verify(*workspace, data.expected_workspace, "FP32 workspace");
        return milliseconds * 1000;
    };

    std::cout << receipt << "_problem\t" << grid << '\t' << args.m << '\t' << args.n
              << '\t' << args.k << '\t' << args.batches << '\t' << data.expected_workspace.size() << '\n';
    for (const auto& arm : arms) {
        run_trial(arm, false);
        std::cout << receipt << "_verified\t" << grid << '\t' << arm.label << '\t' << data.expected_d.size() << '\n';
    }
    if (!rounds)
        return 0;
    checked(hipEventCreate(&hip.start), "create", "start event");
    checked(hipEventCreate(&hip.stop), "create", "stop event");
    std::ostringstream samples;
    for (int round = -warmups; round < rounds; ++round)
        for (unsigned position = 0; position < arms.size(); ++position) {
            const auto order = (static_cast<std::int64_t>(round) + warmups + position) % arms.size();
            const auto& arm = arms[order];
            const auto microseconds = run_trial(arm, round >= 0);
            if (round >= 0)
                samples << receipt << "_sample\t" << grid << '\t' << round << '\t' << position << '\t'
                        << arm.label << '\t' << microseconds << '\n';
        }
    std::cout << samples.str();
    return 0;
}

int verify_gfx1250_ordinary_row0(int argc, char** argv) {
    namespace row = k0_bench::gfx1250_ordinary_row0;
    if (argc != 9 || std::string_view(argv[2]) != "verify")
        throw std::invalid_argument("expected --gfx1250-ordinary-kn-hss-row0 verify "
                                    "ORIGINAL ORIGINAL_SYMBOL SCALAR SCALAR_SYMBOL DMA DMA_SYMBOL");
    for (int i = 3; i < argc; ++i)
        if (std::string_view(argv[i]).empty())
            throw std::invalid_argument("row 0 requires all three images and symbols");

    check(hipSetDevice(0), "select gfx1250 device");
    hipDeviceProp_t properties{};
    check(hipGetDeviceProperties(&properties, 0), "read gfx1250 device properties");
    const std::string_view arch(properties.gcnArchName);
    if (arch.substr(0, arch.find(':')) != "gfx1250"
        || properties.multiProcessorCount != static_cast<int>(row::compute_units)
        || properties.warpSize != 32 || properties.maxThreadsPerBlock < static_cast<int>(row::geometry.threads))
        throw std::runtime_error("row 0 requires gfx1250 with 96 CUs, wave32 and 128-thread workgroups");
    int driver{}, runtime{};
    check(hipDriverGetVersion(&driver), "read HIP driver version");
    check(hipRuntimeGetVersion(&runtime), "read HIP runtime version");
    std::ostringstream receipt;
    receipt << "device\t" << properties.name << '\t' << arch << '\t'
            << properties.multiProcessorCount << '\t' << driver << '\t' << runtime
            << '\t' << properties.sharedMemPerBlock << '\n';
    receipt << "row0_profile\t" << sizeof(k0_bench::launch_args) << '\t' << row::geometry.threads
            << '\t' << row::workgroup_word << '\t' << (1u | (row::stagger_word << 16)) << '\n';

    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create row 0 stream");
    const auto load = [&](std::string_view label, int i) {
        const auto operation = "row 0 " + std::string(label);
        return kernel{label, load_kernel(hip, argv[i], argv[i + 1],
                       (operation + " load code object").c_str(), (operation + " look up symbol").c_str())};
    };
    const std::array arms{load("native", 3), load("scalar", 5), load("dma", 7)};

    using bias_format = k0_bench::epilogue_fixture::bias_storage;
    const auto verify_work = [&](std::string_view name, const k0_bench::workload& work,
                                 std::optional<bias_format> bias = {}) {
        const k0_bench::problem data(work);
        auto packet = data.args;
        row::set_shape(packet, work);
        packet.gsu |= row::stagger_word << 16;
        const auto marker = std::bit_cast<std::uint32_t>(k0_bench::unwritten);
        stream_k_guarded_u16 a(data.a.size(), 0xa5a5), b(data.b.size(), 0xa5a5);
        stream_k_guarded_u32 c(data.c.size(), marker), d(data.expected.size(), marker);
        const auto upload = [](auto& allocation, const auto& values, const auto& encode) {
            std::ranges::transform(values, allocation.pristine.begin() + allocation.front_guard, encode);
            allocation.reset();
        };
        const auto f32_bits = [](float value) { return std::bit_cast<std::uint32_t>(value); };
        upload(a, data.a, std::identity{});
        upload(b, data.b, std::identity{});
        upload(c, data.c, f32_bits);
        packet.a = a.address();
        packet.b = b.address();
        packet.c = c.address();
        packet.d = d.address();
        if (name == row::full.name && ((packet.a | packet.b) % 16 != 0
            || (packet.stride_a | packet.stride_b) % 8 != 0))
            throw std::runtime_error("row 0 full tile requires aligned A/B bases and pitches");

        std::optional<k0_bench::epilogue_fixture> epilogue;
        std::optional<stream_k_guarded_u32> scale, f32_bias;
        std::optional<stream_k_guarded_u16> f16_bias;
        if (bias) {
            epilogue.emplace(data, k0_bench::Activation::Relu, *bias, 0, 0);
            scale.emplace(epilogue->scale.size(), marker);
            upload(*scale, epilogue->scale, f32_bits);
            epilogue->args.scale = scale->address();
            if (*bias == bias_format::f16) {
                f16_bias.emplace(epilogue->half_bias.size(), 0xa5a5);
                upload(*f16_bias, epilogue->half_bias, std::identity{});
                epilogue->args.bias = f16_bias->address();
            } else {
                f32_bias.emplace(epilogue->bias.size(), marker);
                upload(*f32_bias, epilogue->bias, f32_bits);
                epilogue->args.bias = f32_bias->address();
            }
            k0_bench::store_epilogue(packet, epilogue->args);
        }

        const auto& expected = epilogue ? epilogue->expected : data.expected;
        for (const auto& arm : arms) {
            const auto context = "row 0 " + std::string(name) + " " + std::string(arm.label);
            d.reset();
            submit_raw_kernel(hip, arm.function, &packet, sizeof(packet), packet.groups, row::geometry.threads,
                              (context + " launch GEMM").c_str());
            check(hipStreamSynchronize(hip.stream), (context + " synchronize").c_str());
            const auto verify_input = [&](auto& allocation, std::string_view label) {
                const auto field = context + " " + std::string(label);
                const auto observed = allocation.read(field);
                const auto original = std::span(allocation.pristine).subspan(allocation.front_guard,
                                                                            observed.size());
                if (!std::ranges::equal(original, observed))
                    throw std::runtime_error(field + " input changed");
            };
            verify_input(a, "A");
            verify_input(b, "B");
            verify_input(c, "C");
            if (scale)
                verify_input(*scale, "scale");
            if (f32_bias)
                verify_input(*f32_bias, "FP32 bias");
            if (f16_bias)
                verify_input(*f16_bias, "FP16 bias");
            const auto output = d.read(context + " D");
            for (std::size_t i = 0; i < output.size(); ++i)
                if (std::bit_cast<float>(output[i]) != expected[i])
                    throw std::runtime_error(context + " D mismatch at slot " + std::to_string(i));
            const auto active = work.m * work.n * work.batches;
            receipt << "row0_verified\t" << name << '\t' << arm.label << '\t'
                    << packet.groups << '\t' << active << '\t' << output.size() - active << '\n';
        }
    };

    for (const auto& work : {row::exact, row::full, row::partial_k, row::edge})
        verify_work(work.name, work);
    verify_work("epilogue-f32", k0_bench::optional_epilogue_workload, bias_format::f32);
    verify_work("epilogue-f16", k0_bench::optional_epilogue_workload, bias_format::f16);
    std::cout << receipt.str() << "verification_complete\n";
    return 0;
}

int run(int argc, char** argv) {
    using clock = std::chrono::steady_clock;
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-ordinary-kn-hss-row0")
        return verify_gfx1250_ordinary_row0(argc, argv);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-row30")
        return run_gfx1250_static_pair(argc, argv, 30);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx1250-row39")
        return run_gfx1250_static_pair(argc, argv, 39);
    if (argc > 1) {
        if (const auto* profile = k0_bench::gfx1250_row246::find_parallel_profile(argv[1]))
            return run_gfx1250_row246_parallel(argc, argv, *profile);
    }
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-row119")
        return run_gfx942_split(argc, argv, false);
    if (argc > 1 && std::string_view(argv[1]) == "--gfx942-four-split")
        return run_gfx942_split(argc, argv, true);
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-catalog")
        return run_stream_k_catalog(argc, argv);
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-row166-workspace")
        return run_stream_k_comparison(argc, argv, stream_k_comparison::workspace_bss);
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-row165-workspace")
        return run_stream_k_comparison(argc, argv, stream_k_comparison::workspace_vectors);
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-row165-workspace-quad")
        return run_stream_k_comparison(argc, argv, stream_k_comparison::workspace_quad);
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-row165-workspace-compound")
        return run_stream_k_comparison(argc, argv, stream_k_comparison::workspace_compound);
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-row162")
        return run_stream_k_comparison(argc, argv, stream_k_comparison::part_counts);
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-row162-four")
        return run_stream_k_comparison(argc, argv, stream_k_comparison::four_part_variants);
    if (argc > 1) {
        const auto campaign = std::ranges::find(row162_campaigns, std::string_view(argv[1]), &row162_campaign::option);
        if (campaign != row162_campaigns.end())
            return run_stream_k_comparison(argc, argv, campaign->comparison);
    }
    if (argc > 1 && std::string_view(argv[1]) == "--stream-k-row162-combined")
        return run_stream_k_comparison(argc, argv, stream_k_comparison::combined_variants);
    if (argc == 2 && std::string_view(argv[1]) == "--list") {
        for (const auto& item : k0_bench::workloads)
            std::cout << item.name << '\n';
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--list-prefetch") {
        for (const auto& item : k0_bench::prefetch_workloads)
            std::cout << item.name << '\n';
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--list-pointer-array") {
        for (const auto& item : k0_bench::pointer_array_workloads)
            std::cout << item.name << '\n';
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--list-split-workspace") {
        for (const auto& item : k0_bench::split_workspace_workloads)
            std::cout << item.name << '\n';
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--list-direct-epilogue") {
        for (const auto& item : k0_bench::direct_epilogue_workloads)
            std::cout << item.name << '\n';
        return 0;
    }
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
    const char* conversion_image = nullptr;
    if (argc >= 3 && std::string_view(argv[1]) == "--conversion-image") {
        conversion_image = argv[2];
        argc -= 2;
        argv += 2;
    }
    std::optional<int> hipblaslt_algorithm;
    if (argc > 1 && std::string_view(argv[1]) == "--hipblaslt-algorithm") {
        if (argc < 3)
            throw std::invalid_argument("--hipblaslt-algorithm requires a nonnegative integer");
        const std::string_view value(argv[2]);
        int algorithm{};
        const auto* end = value.data() + value.size();
        const auto parsed = std::from_chars(value.data(), end, algorithm);
        if (parsed.ec != std::errc{} || parsed.ptr != end || algorithm < 0)
            throw std::invalid_argument("--hipblaslt-algorithm requires a nonnegative integer");
        hipblaslt_algorithm = algorithm;
        argc -= 2;
        argv += 2;
    }
    const char* rocke_image = nullptr;
    const char* rocke_symbol = nullptr;
    if (argc >= 4 && std::string_view(argv[1]) == "--rocke") {
        rocke_image = argv[2];
        rocke_symbol = argv[3];
        argc -= 3;
        argv += 3;
    }
    unsigned rocke_tile = default_rocke_tile;
    if (argc > 1 && std::string_view(argv[1]) == "--rocke-tile") {
        if (argc < 3 || !rocke_image)
            throw std::invalid_argument("--rocke-tile requires --rocke IMAGE SYMBOL and a tile size");
        const std::string_view value(argv[2]);
        if (value == "128")
            rocke_tile = 128;
        else if (value != "64")
            throw std::invalid_argument("--rocke-tile supports 64 and 128");
        argc -= 2;
        argv += 2;
    }
    if (target != "gfx90a" && target != "gfx942" && target != "gfx950" && target != "gfx1100" && target != "gfx1250")
        throw std::invalid_argument("expected --target gfx90a, gfx942, gfx950, gfx1100, or gfx1250");
    const auto threads = (target == "gfx1100" || target == "gfx1250") ? k0_bench::threads / 2 : k0_bench::threads;
    std::unordered_map<std::string_view, launch_geometry> wide_tiles;
    if (argc > 7 && std::string_view(argv[6]) == "--image-geometry") {
        if (target != "gfx950" && target != "gfx1250")
            throw std::invalid_argument("K0 geometry diagnostics require gfx950 or gfx1250");
        std::string_view geometries(argv[7]);
        while (!geometries.empty()) {
            const auto separator = geometries.find(':');
            if (separator == 0 || separator == std::string_view::npos)
                throw std::invalid_argument("invalid K0 image geometry");
            const auto label = geometries.substr(0, separator);
            geometries.remove_prefix(separator + 1);
            auto read_dimension = [&](bool require_delimiter) {
                unsigned dimension = 0;
                const auto end = geometries.data() + geometries.size();
                const auto [next, error] = std::from_chars(geometries.data(), end, dimension);
                if (error != std::errc{} || (next == end && require_delimiter)
                    || (next != end && (*next != ',' || next + 1 == end)))
                    throw std::invalid_argument("invalid K0 image geometry dimension");
                geometries.remove_prefix(next - geometries.data() + (next != end ? 1 : 0));
                return dimension;
            };
            const auto rows = read_dimension(true);
            const auto columns = read_dimension(true);
            const auto workitems = read_dimension(false);
            const launch_geometry shape{rows, columns, workitems};
            const bool known = target == "gfx1250" ? k0_bench::valid_gfx1250_geometry(shape)
                                                  : k0_bench::valid_gfx950_geometry(shape);
            if (!known)
                throw std::invalid_argument("unknown K0 image geometry");
            if (!wide_tiles.emplace(label, launch_geometry{rows, columns, workitems}).second)
                throw std::invalid_argument("repeated K0 image geometry");
        }
        for (int i = 8; i < argc; ++i) argv[i - 2] = argv[i];
        argc -= 2;
    }
    constexpr int max_launches = 1024;
    int requested_launches = 0;
    constexpr std::string_view launch_count_option = "--launches-per-sample=";
    if (argc > 1) {
        const std::string_view last(argv[argc - 1]);
        if (last.starts_with(launch_count_option)) {
            const auto text = last.substr(launch_count_option.size());
            const char* end = text.data() + text.size();
            const auto [parsed, error] = std::from_chars(text.data(), end, requested_launches);
            if (error != std::errc{} || parsed != end || requested_launches < 1 ||
                requested_launches > max_launches)
                throw std::invalid_argument("--launches-per-sample requires a count from 1 to 1024");
            --argc;
        }
    }
    const bool batch_timing = argc > 1 && std::string_view(argv[argc - 1]) == "--batch-timing";
    if (requested_launches && !batch_timing)
        throw std::invalid_argument("--launches-per-sample requires --batch-timing");
    const int timing_args_end = argc - batch_timing;
    const bool time_hipblaslt = timing_args_end > 1
        && std::string_view(argv[timing_args_end - 1]) == "--time-hipblaslt";
    const int image_args_end = timing_args_end - time_hipblaslt;
    if (image_args_end < 8 || (image_args_end - 6) % 2)
        throw std::invalid_argument(
            "expected [--target TARGET] [--cpu-only] [--hipblaslt-algorithm INDEX] [--rocke IMAGE SYMBOL [--rocke-tile SIZE]] DEVICE WARMUPS ROUNDS WORKLOAD SYMBOL LABEL IMAGE [LABEL IMAGE...] "
            "[--time-hipblaslt] [--batch-timing [--launches-per-sample=COUNT]]");
    const int device = std::stoi(argv[1]);
    const int warmups = std::stoi(argv[2]);
    const int rounds = std::stoi(argv[3]);
    enum class fixture { ordinary, pointer_array, split_workspace, direct_epilogue };
    using workload_span = std::span<const k0_bench::workload>;
    const std::array fixtures{
        std::pair{fixture::ordinary, workload_span{k0_bench::workloads}},
        std::pair{fixture::ordinary, workload_span{k0_bench::prefetch_workloads}},
        std::pair{fixture::pointer_array, workload_span{k0_bench::pointer_array_workloads}},
        std::pair{fixture::split_workspace, workload_span{k0_bench::split_workspace_workloads}},
        std::pair{fixture::direct_epilogue, workload_span{k0_bench::direct_epilogue_workloads}},
    };
    const auto name = std::string_view(argv[4]);
    const k0_bench::workload* spec = nullptr;
    auto selected = fixture::ordinary;
    for (const auto& [kind, workloads] : fixtures) {
        const auto match = std::ranges::find(workloads, name, &k0_bench::workload::name);
        if (match != workloads.end()) {
            spec = &*match;
            selected = kind;
            break;
        }
    }
    if (!spec && name == k0_bench::aligned_k_tail.name)
        spec = &k0_bench::aligned_k_tail;
    if (!spec && target == "gfx90a") {
        const auto& controls = k0_bench::gfx90a_tail_strides;
        const auto match = std::ranges::find(controls, name, &k0_bench::workload::name);
        if (match != std::end(controls))
            spec = &*match;
    }
    if (!spec) throw std::invalid_argument("unknown K0 workload");
    const bool pointer_array = selected == fixture::pointer_array;
    const bool split_workspace = selected == fixture::split_workspace;
    const bool direct_epilogue = selected == fixture::direct_epilogue;
    if (conversion_image && (!split_workspace || (target != "gfx90a" && target != "gfx950" && target != "gfx1250")))
        throw std::invalid_argument("conversion image requires gfx90a, gfx950, or gfx1250 split-workspace fixtures");
    if (device < 0 || warmups < 0 || rounds < 0)
        throw std::invalid_argument("invalid device or repetition count");
    if (selected != fixture::ordinary && (rounds != 0 || rocke_image || !wide_tiles.empty()))
        throw std::invalid_argument("route fixtures require ordinary geometry and correctness-only mode");
    if (cpu_only && (time_hipblaslt || hipblaslt_algorithm || rocke_image))
        throw std::invalid_argument("--cpu-only cannot be combined with hipBLASLt or rocKE options");
    if (hipblaslt_algorithm && rounds > 0 && !time_hipblaslt)
        throw std::invalid_argument("--hipblaslt-algorithm requires --time-hipblaslt when timing");
    if (batch_timing && rounds == 0)
        throw std::invalid_argument("--batch-timing requires at least one timing round");
    if (time_hipblaslt) {
        if (rounds == 0)
            throw std::invalid_argument("--time-hipblaslt requires at least one timing round");
        for (int index = 6; index < image_args_end; index += 2)
            if (std::string_view(argv[index]) == "hipblaslt")
                throw std::invalid_argument("hipblaslt is reserved for the installed library timing profile");
    }

    if (rocke_image) {
        const bool large = spec->name == "large" && (target == "gfx942" || target == "gfx950");
        const bool padded_tail = spec->name == "k-tail" && target == "gfx950";
        if ((!large && !padded_tail) || !time_hipblaslt)
            throw std::invalid_argument("rocKE comparison requires gfx942 large or gfx950 large/k-tail with --time-hipblaslt");
        if (rocke_tile != default_rocke_tile && (target != "gfx950" || !large))
            throw std::invalid_argument("--rocke-tile 128 requires gfx950 large");
        for (int index = 6; index < image_args_end; index += 2)
            if (std::string_view(argv[index]) == "rocke")
                throw std::invalid_argument("rocke is reserved for the rocKE timing profile");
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
    std::optional<matrix_batches> array_a, array_b, array_c, array_d;
    auto kernel_args = args;
    if (direct_epilogue) {
        if (args.alpha == 0) kernel_args.a = kernel_args.b = 0;
        if (args.beta == 0) kernel_args.c = 0;
        std::cout << "epilogue\t" << args.alpha << '\t' << args.beta << '\t'
                  << (kernel_args.a == 0) << '\t' << (kernel_args.c == 0) << '\n';
    }
    if (pointer_array) {
        const auto offsets = k0_bench::pointer_array_byte_offsets;
        array_a.emplace(args.batches, bytes_a / args.batches, offsets[0]);
        array_b.emplace(args.batches, bytes_b / args.batches, offsets[1]);
        array_c.emplace(args.batches, bytes_c / args.batches, offsets[2]);
        array_d.emplace(args.batches, bytes_d / args.batches, offsets[3]);
        array_a->upload(data.a.data());
        array_b->upload(data.b.data());
        array_c->upload(data.c.data());
        const std::array tables{reinterpret_cast<std::uint64_t>(array_a->table.address),
                                reinterpret_cast<std::uint64_t>(array_b->table.address),
                                reinterpret_cast<std::uint64_t>(array_c->table.address),
                                reinterpret_cast<std::uint64_t>(array_d->table.address)};
        kernel_args = k0_bench::pointer_array_packet(args, tables, spec->name == "pointer-array-staggered" ? 16u : 0u);
    }

    std::optional<matrix_batches> workspace;
    std::optional<k0_bench::split_workspace_reference> split_reference;
    std::vector<float> workspace_pristine, workspace_observed;
    if (split_workspace) {
        const bool coalesced = spec->name.ends_with("-coalesced");
        split_reference.emplace(args, coalesced);
        workspace_pristine.assign(split_reference->values.size(), k0_bench::unwritten);
        workspace_observed.resize(workspace_pristine.size());
        workspace.emplace(1, workspace_pristine.size() * sizeof(float), 16);
        kernel_args = k0_bench::split_workspace_packet(args, workspace->addresses[0] + workspace->offset,
                                                       coalesced);
    }
    std::cout << "problem\t" << spec->name << '\t' << args.m << '\t' << args.n << '\t' << args.k
              << '\t' << args.batches << '\t' << args.stride_a << '\t' << args.stride_b
              << '\t' << args.beta << '\t' << 2 * spec->shift_a << '\t' << 2 * spec->shift_b
              << '\t' << kernel_args.groups << '\n';

    std::optional<hipblaslt_operation> production;
    std::optional<rocke_operation> rocke;
    launch_context hip;
    check(hipStreamCreateWithFlags(&hip.stream, hipStreamNonBlocking), "create benchmark stream");
    std::optional<tensilelite::codegen::K0OutputConversion> conversion;
    hipFunction_t conversion_function{};
    if (conversion_image) {
        const auto workspace_base = workspace->addresses[0] + workspace->offset;
        conversion = k0_bench::split_workspace_dispatch(args, workspace_base).after_gemm;
        hipModule_t module{};
        check(hipModuleLoad(&module, conversion_image), "load split-K conversion image");
        hip.modules.push_back(module);
        check(hipModuleGetFunction(&conversion_function, module, conversion->symbol.data()),
              "look up split-K conversion symbol");
    }
    std::vector<kernel> kernels;
    for (int index = 6; index < image_args_end; index += 2) {
        hipModule_t module{};
        check(hipModuleLoad(&module, argv[index + 1]), "load AOT code object");
        hip.modules.push_back(module);
        auto& current = kernels.emplace_back(kernel{argv[index]});
        if (const auto geometry = wide_tiles.extract(current.label))
            current.geometry = geometry.mapped();
        check(hipModuleGetFunction(&current.function, module, argv[5]), "look up K0 symbol");
    }
    if (!wide_tiles.empty()) throw std::invalid_argument("geometry names an unloaded image");
    if (rocke_image) {
        const bool padded_tail = spec->name == "k-tail" && args.k != aligned_rocke_k(args.k);
        if (args.batches != 1 || args.alpha != 1 || args.beta != 0
            || !(padded_tail || (args.stride_a == args.k && valid_rocke_k(args.k))))
            throw std::invalid_argument("rocKE requires one batch, alpha 1, beta 0 and whole split-K tiles");
        rocke.emplace(args, rocke_tile);
        hipModule_t module{};
        check(hipModuleLoad(&module, rocke_image), "load rocKE code object");
        hip.modules.push_back(module);
        check(hipModuleGetFunction(&rocke->function, module, rocke_symbol), "look up rocKE symbol");
        kernels.push_back({"rocke", rocke->function});
    }
    auto wide_packet = kernel_args;
    std::size_t size = sizeof(args);
    void* ordinary_extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, &kernel_args,
                           HIP_LAUNCH_PARAM_BUFFER_SIZE, &size, HIP_LAUNCH_PARAM_END};
    void* wide_extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, &wide_packet,
                       HIP_LAUNCH_PARAM_BUFFER_SIZE, &size, HIP_LAUNCH_PARAM_END};
    auto enqueue = [&](const kernel& current, bool direct_events) {
        if (rocke && current.function == rocke->function) {
            rocke->launch(args, hip.stream);
        } else if (current.function) {
            auto local = threads;
            auto groups = kernel_args.groups;
            auto* extra = ordinary_extra;
            if (current.geometry) {
                const auto [rows, columns, workitems] = *current.geometry;
                local = workitems;
                groups = ((args.m + rows - 1) / rows) * ((args.n + columns - 1) / columns) * args.batches;
                wide_packet.groups = groups;
                extra = wide_extra;
            }
            check(hipExtModuleLaunchKernel(current.function, groups * local, 1, 1, local, 1, 1,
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
    auto reset = [&](bool from_pointer_array) {
        if (from_pointer_array) array_d->upload(pristine.data());
        else check(hipMemcpy(d.address, pristine.data(), bytes_d, hipMemcpyHostToDevice), "reset D");
    };
    std::string_view reference = "CPU GEMM";
    auto compare_output = [&](std::string_view name, bool from_pointer_array = false) {
        if (from_pointer_array) array_d->download(result.data());
        else check(hipMemcpy(result.data(), d.address, bytes_d, hipMemcpyDeviceToHost), "read D");
        const auto diff = std::mismatch(result.begin(), result.end(), data.expected.begin());
        if (diff.first != result.end())
            throw std::runtime_error(std::string(name) + " differs from " + std::string(reference)
                                     + " at output slot " + std::to_string(diff.first - result.begin())
                                     + ", got " + std::to_string(*diff.first) + ", expected "
                                     + std::to_string(*diff.second));
    };
    auto verify = [&](const kernel& current, int count = 1) {
        const bool from_pointer_array = pointer_array && current.function;
        if (split_workspace && current.function) {
            workspace->upload(workspace_pristine.data());
            launch(current, false, count);
            workspace->download(workspace_observed.data());
            const auto bad = std::mismatch(workspace_observed.begin(), workspace_observed.end(),
                                           split_reference->values.begin());
            if (bad.first != workspace_observed.end())
                throw std::runtime_error(std::string(current.label) + " wrote wrong split-K workspace slot "
                                         + std::to_string(bad.first - workspace_observed.begin()));
            result = pristine;
            split_reference->finish(data, workspace_observed, result);
            if (result != data.expected)
                throw std::runtime_error(std::string(current.label) + " split-K CPU final result differed");
            if (conversion) {
                reset(false);
                std::size_t packet_bytes = sizeof(conversion->arguments);
                void* extra[]{HIP_LAUNCH_PARAM_BUFFER_POINTER, &conversion->arguments,
                              HIP_LAUNCH_PARAM_BUFFER_SIZE, &packet_bytes, HIP_LAUNCH_PARAM_END};
                const auto threads = conversion->work_group_size;
                check(hipExtModuleLaunchKernel(conversion_function, conversion->work_groups * threads, 1, 1,
                                               threads, 1, 1, 0, hip.stream, nullptr, extra, nullptr, nullptr, 0),
                      "launch split-K output conversion");
                check(hipStreamSynchronize(hip.stream), "synchronize split-K output conversion");
                compare_output(current.label);
                std::cout << "conversion-verified\t" << current.label << '\t' << conversion->symbol << '\n';
            }
            return;
        }
        reset(from_pointer_array);
        launch(current, false, count);
        compare_output(current.function ? current.label : "installed hipBLASLt", from_pointer_array);
    };
    const kernel installed{"hipblaslt"};
    if (rocke) {
        production.emplace().initialize(args, hipblaslt_algorithm);
        constexpr unsigned row = 1, column = 4;
        std::vector<std::uint16_t> sentinel_a(data.a.size()), sentinel_b(data.b.size());
        std::vector<float> sentinel_d(data.expected.size(), k0_bench::unwritten);
        for (unsigned n = 0; n < args.n; ++n)
            std::fill_n(sentinel_d.begin() + std::size_t(n) * args.stride_d, args.m, 0.0f);
        const auto slot = std::size_t(column) * args.stride_d + row;
        sentinel_d[slot] = 2049.0f;
        volatile _Float16 narrowed = static_cast<_Float16>(sentinel_d[slot]);
        if (static_cast<float>(narrowed) != 2048.0f)
            throw std::runtime_error("FP16 narrowing control failed");
        data.expected.swap(sentinel_d);
        std::vector<unsigned> second_terms{1, rocke->physical_k / rocke_splits};
        if (rocke->padded_a) {
            for (unsigned r = 0; r < args.m; ++r)
                std::fill_n(sentinel_a.begin() + std::size_t(r) * args.stride_a + args.k,
                            args.stride_a - args.k, k0_bench::half_bits(5));
            std::fill(sentinel_b.begin() + std::size_t(args.k) * args.stride_b,
                      sentinel_b.end(), k0_bench::half_bits(-5));
            second_terms.push_back(args.k - 1);
        }
        for (const unsigned second_term : second_terms) {
            sentinel_a[std::size_t(row) * args.stride_a] = 0x6800; // FP16 2048.
            sentinel_a[std::size_t(row) * args.stride_a + second_term] = k0_bench::half_bits(1);
            sentinel_b[column] = k0_bench::half_bits(1);
            const auto b_slot = std::size_t(second_term) * args.stride_b + column;
            sentinel_b[b_slot] = k0_bench::half_bits(1);
            check(hipMemcpy(matrix_a, sentinel_a.data(), bytes_a, hipMemcpyHostToDevice), "upload sentinel A");
            check(hipMemcpy(matrix_b, sentinel_b.data(), bytes_b, hipMemcpyHostToDevice), "upload sentinel B");
            rocke->upload_inputs(args, sentinel_a, sentinel_b);
            verify(installed, 2);
            for (const auto& current : kernels) verify(current, 2);
            std::cout << "precision\t" << second_term << '\t' << args.m * args.n << '\t'
                      << data.expected.size() - std::size_t(args.m) * args.n << '\t'
                      << kernels.size() + 1 << '\n';
            sentinel_a[std::size_t(row) * args.stride_a + second_term] = 0;
            sentinel_b[b_slot] = 0;
        }
        data.expected.swap(sentinel_d);
        check(hipMemcpy(matrix_a, data.a.data(), bytes_a, hipMemcpyHostToDevice), "restore A");
        check(hipMemcpy(matrix_b, data.b.data(), bytes_b, hipMemcpyHostToDevice), "restore B");
        const auto begin = clock::now();
        rocke->upload_inputs(args, data.a, data.b);
        const auto setup_us = std::chrono::duration<double, std::micro>(clock::now() - begin).count();
        if (rocke->padded_a)
            std::cout << "rocke_physical_k\t" << rocke->physical_k << '\n'
                      << "rocke_input_setup_host_us\t" << setup_us << '\n';
        else
            std::cout << "rocke_b_setup_host_us\t" << setup_us << '\n';
    }
    if (!cpu_only && (rounds == 0 || time_hipblaslt)) {
        if (!production) production.emplace().initialize(args, hipblaslt_algorithm);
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
        if (requested_launches) {
            launches = requested_launches;
        } else {
            while (true) {
                launch(kernels.front(), true, launches);
                if (elapsed_ms() >= target_ms || launches == max_launches) break;
                launches *= 2;
            }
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
    for (const auto& current : kernels) {
        const int count = rocke ? std::max(2, launches) : 1;
        verify(current, count);
    }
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
