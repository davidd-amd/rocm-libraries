// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"

#include <optional>
#include <string_view>

namespace tensilelite::app {

enum class k0_yaml_output {
    ordinary, narrow_split_workspace, narrow_split_workspace_four, stream_k_two, stream_k_three, stream_k_four,
    gfx1250_static_grid85, gfx1250_static_grid128, gfx1250_static_grid256
};
enum class k0_yaml_launch_abi { ordinary, v3_136, v3_176, v3_192, v3_216 };

constexpr std::string_view k0_yaml_abi_name(k0_yaml_launch_abi abi) {
    if (abi == k0_yaml_launch_abi::v3_136) return "standalone-v3-136";
    if (abi == k0_yaml_launch_abi::v3_176) return "standalone-v3-176";
    if (abi == k0_yaml_launch_abi::v3_192) return "standalone-v3-192";
    if (abi == k0_yaml_launch_abi::v3_216) return "standalone-v3-216";
    return {};
}

kernel::request load_k0_yaml(const char* path, unsigned solution_index = 0,
                             k0_yaml_output output = k0_yaml_output::ordinary,
                             k0_yaml_launch_abi abi = k0_yaml_launch_abi::ordinary);
std::string inspect_k0_yaml(const char* path, k0_yaml_output output = k0_yaml_output::ordinary);

inline constexpr std::string_view k1_yaml_launch_abi = "standalone-v3";
inline constexpr std::string_view k1_compact_yaml_launch_abi = "standalone-v3-104";
kernel::request load_k1_yaml(const char* path, std::optional<unsigned> solution_index = std::nullopt,
                            std::string_view launch_abi = k1_yaml_launch_abi);
std::string inspect_k1_yaml(const char* path);

}
