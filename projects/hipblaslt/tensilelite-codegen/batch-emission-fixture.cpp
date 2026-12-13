// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch.hpp"

#include <iostream>

int main() {
    using namespace tensilelite::codegen;
    std::cout << pointer_array_base(s(0,2), s(2,2), s(4), s(6,2));
    return std::cout ? 0 : 1;
}
