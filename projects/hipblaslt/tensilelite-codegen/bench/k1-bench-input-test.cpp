// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k1-catalog-inputs.hpp"

#include <stdexcept>
#include <string>

namespace {

template<class T>
void expect(const std::byte* packet, std::size_t offset, T expected) {
    T actual{};
    std::memcpy(&actual, packet + offset, sizeof(actual));
    if (actual != expected) throw std::runtime_error("incorrect K1 packet field at byte " + std::to_string(offset));
}

void check_record(const std::byte* record, const k0_bench::launch_args& input, bool packed) {
    expect(record, 0, input.m);
    expect(record, 4, input.n);
    expect(record, 8, input.batches);
    expect(record, 12, input.k);
    expect(record, packed ? 16 : 32, input.a);
    expect(record, packed ? 24 : 40, input.b);
    expect(record, packed ? 64 : 24, input.c);
    expect(record, packed ? 56 : 16, input.d);
    expect(record, packed ? 32 : 64, input.stride_a);
    expect(record, packed ? 36 : 68, input.batch_a);
    expect(record, packed ? 40 : 72, input.stride_b);
    expect(record, packed ? 44 : 76, input.batch_b);
    expect(record, packed ? 80 : 56, input.stride_c);
    expect(record, packed ? 84 : 60, input.batch_c);
    expect(record, packed ? 72 : 48, input.stride_d);
    expect(record, packed ? 76 : 52, input.batch_d);
    expect(record, packed ? 48 : 80, input.alpha);
    expect(record, packed ? 52 : 96, input.beta);
    const auto output = k0_bench::read_epilogue(input);
    expect(record, packed ? 88 : 144, output.scale);
    expect(record, packed ? 96 : 152, output.bias);
    expect(record, packed ? 104 : 160, output.bias_type);
    expect(record, packed ? 108 : 164, output.bias_stride);
    expect(record, packed ? 112 : 184, output.activation_alpha);
    expect(record, packed ? 116 : 188, output.activation_beta);
    expect(record, packed ? 120 : 192, output.activation_type);
}

void check_launch(std::span<const k0_bench::launch_args> inputs, k1_bench::route route,
                  std::span<const unsigned> starts, unsigned total, std::array<unsigned, 2> tile) {
    constexpr std::uint64_t device_address = 0x100001000ull;
    const k1_bench::grouped_launch launch(inputs, route, tile);
    const auto packet = launch.arguments(device_address);
    const auto* header = reinterpret_cast<const std::byte*>(&packet);
    const bool packed = route == k1_bench::route::packed;
    expect(header, 0, (packed ? 0x40000000u : 0x80000000u) | static_cast<unsigned>(starts.size()));
    expect(header, 4, 1u);
    expect(header, 8, 0u);
    expect(header, 12, total);
    expect(header, 16, device_address);
    expect(header, 140, 0u);
    const auto stride = packed ? 124u : 196u;
    const auto prefix = packed ? starts.size() * 4 : 0u;
    if (launch.records.size() != prefix + stride * inputs.size())
        throw std::runtime_error("incorrect K1 records buffer length");
    auto* records = launch.records.data();
    if (packed)
        for (std::size_t i = 0; i < starts.size(); ++i)
            expect(records, i * 4, starts[i]);
    for (std::size_t i = 0; i < inputs.size(); ++i)
        check_record(records + prefix + i * stride, inputs[i], packed);
}

constexpr bool check_arm_order(std::size_t size, std::size_t rounds,
                               std::size_t (*arm_at)(std::size_t, std::size_t)) {
    constexpr auto max_arms = k1_bench::register128_five_arm_count;
    std::array<std::array<unsigned, max_arms>, max_arms> positions{}, pairs{}, inside_round{};
    for (std::size_t round = 0; round < rounds; ++round) {
        std::array<bool, max_arms> seen{};
        for (std::size_t position = 0; position < size; ++position) {
            const auto arm = arm_at(round, position);
            if (arm >= size || seen[arm] || arm != arm_at(round + rounds, position))
                return false;
            seen[arm] = true;
            ++positions[position][arm];
            const auto next = position + 1;
            const auto successor = arm_at(round + next / size, next % size);
            if (successor >= size)
                return false;
            ++pairs[arm][successor];
            if (next < size)
                ++inside_round[arm][successor];
        }
    }
    for (std::size_t i = 0; i < size; ++i)
        for (std::size_t j = 0; j < size; ++j)
            if (positions[i][j] != rounds / size || pairs[i][j] != (i == j ? 0 : rounds / (size - 1)) ||
                inside_round[i][j] != (i == j ? 0 : rounds / size))
                return false;
    return true;
}

static_assert(check_arm_order(k1_bench::register128_four_arm_count, k1_bench::register128_four_round_cycle,
                             k1_bench::register128_four_arm_at));
static_assert(check_arm_order(k1_bench::register128_five_arm_count, k1_bench::register128_five_round_cycle,
                             k1_bench::register128_five_arm_at));

void check_operand_workload(const k0_bench::workload& workload, std::array<unsigned, 2> extent,
                            unsigned expected_k,
                            std::array<bool, 2> expected_alignment, const k1_bench::catalog_profile& kernel) {
    k0_bench::problem problem(workload);
    k0_bench::pack_operands(problem, workload, kernel.operands);
    const auto aligned = [](unsigned stride, unsigned shift) { return stride % 8 == 0 && shift % 8 == 0; };
    const std::array actual{aligned(problem.args.stride_a, workload.shift_a),
                            aligned(problem.args.stride_b, workload.shift_b)};
    if (actual != expected_alignment || problem.args.m != extent[0] || problem.args.n != extent[1] ||
        problem.args.k != expected_k)
        throw std::runtime_error("incorrect dimensions or alignment for grouped staging fixture");
}

void check_operand_workloads() {
    constexpr std::array alignment{
        std::array{true, true}, std::array{false, true}, std::array{true, false}, std::array{true, true},
    };
    const auto check_cohorts = [&](std::span<const std::array<k0_bench::workload, 80>> cohorts,
                                   const k1_bench::catalog_profile& kernel, unsigned extent) {
        for (std::size_t cohort = 0; cohort < alignment.size(); ++cohort) {
            const auto expected_k = cohort == alignment.size() - 1 ? 65u : 64u;
            for (const auto& workload : cohorts[cohort])
                check_operand_workload(workload, {extent, extent}, expected_k, alignment[cohort], kernel);
        }
    };
    check_cohorts(k1_bench::gfx942_register128_staging_timing, k1_bench::gfx942_register128.kernel, 32);
    check_cohorts(k1_bench::gfx90a_register128_five_timing, k1_bench::gfx90a_register128.kernel, 64);
    const auto& long_checks = k1_bench::gfx90a_register128_long_checks;
    check_operand_workload(long_checks[0], {32, 32}, 224, {true, true}, k1_bench::gfx90a_register128.kernel);
    check_operand_workload(long_checks[1], {32, 32}, 225, {true, true}, k1_bench::gfx90a_register128.kernel);
    const auto& rotation = k1_bench::gfx942_register128_rotation;
    const auto first_long_case = k1_bench::gfx942_register128_cases.size();
    for (std::size_t index = 0; index < 3; ++index) {
        const auto& fixture = rotation.cases[first_long_case + index];
        if (fixture.workloads.size() != 2 || fixture.time != (index == 0))
            throw std::runtime_error("incorrect grouped rotation case size or timing selection");
        check_operand_workload(fixture.workloads[0], {32, 16}, 1024, alignment[index], rotation.kernel);
        check_operand_workload(fixture.workloads[1], {16, 48}, 1024, alignment[index], rotation.kernel);
    }
}
}

int main() {
    check_operand_workloads();
    auto check = [](std::span<const k0_bench::workload> workloads, std::span<const unsigned> starts, unsigned total,
                    std::array<unsigned, 2> tile = k1_bench::config.macro_tile) {
        std::vector<k0_bench::launch_args> inputs;
        for (std::size_t i = 0; i < workloads.size(); ++i) {
            auto& args = inputs.emplace_back(k0_bench::problem(workloads[i]).args);
            args.a = 0x100002000ull + i;
            args.b = 0x100003000ull + i;
            args.c = 0x100004000ull + i;
            args.d = 0x100005000ull + i;
            if (i % 2 == 1)
                k0_bench::store_epilogue(args, {0x100006000ull + i, 0x100007000ull + i,
                    4, 73, -1.0f, 2.0f, 13});
        }
        check_launch(inputs, k1_bench::route::packed, starts, total, tile);
        check_launch(inputs, k1_bench::route::external, starts, total, tile);
    };
    constexpr unsigned screen_starts[]{0, 1, 5};
    constexpr unsigned skewed_starts[]{0, 1, 26, 30, 34, 94, 95, 101, 104};
    const auto late_starts = [] {
        std::array<unsigned, 129> offsets{};
        offsets[64] = 1;
        offsets[128] = 3;
        return offsets;
    }();
    constexpr unsigned aligned_wide_starts[]{0, 1, 2};
    constexpr unsigned skewed_wide_starts[]{0, 1, 16, 20, 22, 58, 59, 62, 65};
    constexpr unsigned aligned_column_starts[]{0, 1, 3};
    check(k1_bench::aligned_workloads, aligned_column_starts, 4, k1_bench::gfx1250_tiles[2]);
    check(k1_bench::aligned_workloads, aligned_wide_starts, 3, k1_bench::gfx1250_tiles[3]);
    check(k1_bench::aligned_workloads, aligned_wide_starts, 4, k1_bench::gfx1250_wide_tile);
    check(k1_bench::skewed_workloads, skewed_wide_starts, 73, k1_bench::gfx1250_wide_tile);
    check(k1_bench::late_workloads, late_starts, 4, k1_bench::gfx1250_wide_tile);
    check(k1_bench::late_workloads, late_starts, 5);
    check(k1_bench::workloads, screen_starts, 8);
    check(k1_bench::skewed_workloads, skewed_starts, 116);
    constexpr unsigned rotation_starts[]{0, 2};
    for (const auto& inputs : k1_bench::gfx942_register128_rotation_workloads)
        check(inputs, rotation_starts, 5, k1_bench::gfx942_register128_rotation.kernel.tile);

    constexpr auto max_extent = std::numeric_limits<std::uint32_t>::max();
    constexpr auto edge = [] {
        k0_bench::launch_args args{};
        args.m = max_extent;
        args.n = 16;
        args.batches = 1;
        return args;
    }();
    static_assert(k1_bench::workgroups(edge, {16, 16}) == 268435456);
    static_assert(k1_bench::workgroups(edge, {32, 32}) == 134217728);
    auto overflow = edge;
    overflow.n = max_extent;
    try {
        (void)k1_bench::workgroups(overflow);
        throw std::runtime_error("accepted a K1 record that overflows the launch count");
    } catch (const std::overflow_error&) {}

    auto large = edge;
    large.n = 128;
    const std::array large_group{large, large};
    for (const auto route : {k1_bench::route::packed, k1_bench::route::external}) {
        try {
            (void)k1_bench::grouped_launch(large_group, route);
            throw std::runtime_error("accepted a K1 record group that overflows the launch count");
        } catch (const std::overflow_error&) {}
    }
}
