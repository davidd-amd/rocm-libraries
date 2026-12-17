// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-inputs.hpp"

#include <stdexcept>

namespace {

template<class T>
void expect(const k0_bench::launch_args& packet, std::size_t offset, T value) {
    T actual{};
    std::memcpy(&actual, reinterpret_cast<const std::byte*>(&packet) + offset, sizeof(T));
    if (actual != value) throw std::runtime_error("Incorrect pointer-array launch field");
}

}

int main() {
    const auto problem = k0_bench::problem(k0_bench::pointer_array_workloads[0]);
    constexpr std::array<std::uint64_t, 4> tables{0x100001000, 0x100002000, 0x100003000, 0x100004000};
    const auto packet = k0_bench::pointer_array_packet(problem.args, tables, 16);
    expect(packet, 0, 3u << 30);
    expect(packet, 4, 0x100001u);
    expect(packet, 12, 4u);
    expect(packet, 24, 2u);
    expect(packet, 32, tables[0]);
    expect(packet, 40, tables[1]);
    expect(packet, 80, tables[2]);
    expect(packet, 72, tables[3]);
    for (std::size_t offset : {52, 60, 92, 100}) expect(packet, offset, 0u);
    expect(packet, 140, std::uint64_t{12});
    expect(packet, 148, std::uint64_t{16});
    expect(packet, 156, std::uint64_t{4});
    expect(packet, 164, std::uint64_t{8});
}
