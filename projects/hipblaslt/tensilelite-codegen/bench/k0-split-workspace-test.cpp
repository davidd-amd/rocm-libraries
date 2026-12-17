// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k0-inputs.hpp"

#include <algorithm>
#include <stdexcept>

int main() {
    for (const auto& workload : k0_bench::split_workspace_workloads) {
        const k0_bench::problem problem(workload);
        const bool coalesced = workload.name.ends_with("-coalesced");
        constexpr std::uint64_t address = 0x100001000;
        const auto packet = k0_bench::split_workspace_packet(problem.args, address, coalesced);
        if (packet.groups != 8 || packet.gsu != (coalesced ? 0x8002u : 2u)
            || packet.c != address || packet.d != address
            || packet.stride_c != 33 || packet.stride_d != 33
            || packet.batch_c != 165 || packet.batch_d != 165)
            throw std::runtime_error("Wrong split workspace launch");
        const k0_bench::split_workspace_reference reference(problem.args, coalesced);
        if (reference.plane != 330 || reference.values.size() != 660)
            throw std::runtime_error("Wrong split workspace plane extent");
        if (workload.k < 32 && std::ranges::any_of(std::span(reference.values).last(reference.plane),
                                                  [](float value) { return value != 0; }))
            throw std::runtime_error("Empty split should write a zero plane");
        std::vector<float> result(problem.expected.size(), k0_bench::unwritten);
        reference.finish(problem, reference.values, result);
        if (result != problem.expected)
            throw std::runtime_error("Split workspace must reconstruct complete GEMM and preserve padding");
    }
}
