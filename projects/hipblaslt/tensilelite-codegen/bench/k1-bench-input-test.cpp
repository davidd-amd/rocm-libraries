// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k1-inputs.hpp"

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
}

void check_launch(std::span<const k0_bench::launch_args> inputs, k1_bench::route route) {
    constexpr std::uint64_t device_address = 0x100001000ull;
    const k1_bench::grouped_launch launch(inputs, route);
    const auto packet = launch.arguments(device_address);
    const auto* header = reinterpret_cast<const std::byte*>(&packet);
    const bool packed = route == k1_bench::route::packed;
    expect(header, 0, packed ? 0x40000003u : 0x80000003u);
    expect(header, 4, 1u);
    expect(header, 8, 0u);
    expect(header, 12, 8u);
    expect(header, 16, device_address);
    expect(header, 140, 0u);
    const auto stride = packed ? 124u : 196u;
    const auto prefix = packed ? 12u : 0u;
    if (launch.records.size() != prefix + stride * inputs.size())
        throw std::runtime_error("incorrect K1 records buffer length");
    auto* records = launch.records.data();
    if (packed) {
        expect(records, 0, 0u);
        expect(records, 4, 1u);
        expect(records, 8, 5u);
    }
    for (std::size_t i = 0; i < inputs.size(); ++i)
        check_record(records + prefix + i * stride, inputs[i], packed);
}

}

int main() {
    std::array<k0_bench::launch_args, 3> inputs{};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        auto& args = inputs[i];
        args = k0_bench::problem(k1_bench::workloads[i]).args;
        args.a = 0x100002000ull + i;
        args.b = 0x100003000ull + i;
        args.c = 0x100004000ull + i;
        args.d = 0x100005000ull + i;
    }
    check_launch(inputs, k1_bench::route::packed);
    check_launch(inputs, k1_bench::route::external);
}
