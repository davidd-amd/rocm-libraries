// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "routing.hpp"

#include <iostream>

int main() {
    using namespace tensilelite::codegen;
    std::cout << divide_u32({s(0),s(1),s(2),s(3),s(4),s(5),s(6)}, "test");
    return std::cout ? 0 : 1;
}
