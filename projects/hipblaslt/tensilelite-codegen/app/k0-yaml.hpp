// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"

namespace tensilelite::app {

kernel::request load_k0_yaml(const char* path, unsigned solution_index = 0);
std::string inspect_k0_yaml(const char* path);

}
