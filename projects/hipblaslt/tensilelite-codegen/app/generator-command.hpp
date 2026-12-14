// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <optional>
#include <span>
#include <string_view>

namespace tensilelite::app {

enum class generator_operation { kernel, compute_probe, batched_compute_probe };

struct generator_invocation {
    generator_operation operation;
    std::string_view solution, output;
};

inline std::optional<generator_invocation> parse_generator_arguments(std::span<const char* const> args)
{
    using enum generator_operation;
    if (args.size() == 4 && std::string_view(args[0]) == "--emit-config"
        && std::string_view(args[2]) == "--output")
        return generator_invocation{kernel, args[1], args[3]};
    if (args.size() != 2)
        return std::nullopt;

    const std::string_view flag = args[0];
    if (flag == "--emit-k0")
        return generator_invocation{kernel, "k0", args[1]};
    if (flag == "--emit-compute-probe")
        return generator_invocation{compute_probe, {}, args[1]};
    if (flag == "--emit-batched-compute-probe")
        return generator_invocation{batched_compute_probe, {}, args[1]};
    return std::nullopt;
}

} // namespace tensilelite::app
