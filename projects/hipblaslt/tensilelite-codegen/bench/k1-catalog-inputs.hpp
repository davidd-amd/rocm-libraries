// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "epilogue-inputs.hpp"
#include "k1-inputs.hpp"

#include <optional>

namespace k1_bench {

inline constexpr std::array free64_tile{32u, 32u};
inline constexpr unsigned free64_threads = 256;
inline constexpr unsigned writer_operand_prefix_bytes = 32;
inline constexpr std::array<std::uint32_t, 4> free64_d_guard{0xa5a5a5a5, 0xa5a5a5a5, 0xa5a5a5a5, 0xa5a5a5a5};
inline constexpr std::size_t free64_d_guard_bytes = sizeof(free64_d_guard);
inline constexpr std::array grouped_activations{
    k0_bench::Activation::Relu, k0_bench::Activation::Clamp, k0_bench::Activation::None,
};
inline constexpr std::array free64_cases{
    std::span<const k0_bench::workload>(skewed_workloads),
    std::span<const k0_bench::workload>(sparse_workloads),
};

struct free64_profile {
    tensilelite::kernel::operand_layout operands;
    bool half_cd;
};

constexpr std::optional<free64_profile> find_free64_profile(std::string_view row, std::string_view cd)
{
    using tensilelite::kernel::contiguous_axis;
    if ((row != "86" && row != "90") || (cd != "f16" && cd != "f32"))
        return std::nullopt;
    return free64_profile{{contiguous_axis::free,
                           row == "86" ? contiguous_axis::reduction : contiguous_axis::free},
                          cd == "f16"};
}

} // namespace k1_bench
