// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"

#include <string_view>

namespace tensilelite::app {

kernel::request load_k0_yaml(const char* path, unsigned solution_index = 0);
std::string inspect_k0_yaml(const char* path);

inline constexpr std::string_view k1_yaml_launch_abi = "standalone-v3";
kernel::request load_k1_yaml(const char* path, unsigned solution_index = 0);
std::string inspect_k1_yaml(const char* path);

}
