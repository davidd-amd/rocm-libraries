// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch.hpp"

#include <iostream>

int main() {
    using namespace tensilelite::codegen;
    std::cout << pointer_array_base(make_scalar_register_operand(register_index{0}, register_count{2}), make_scalar_register_operand(register_index{2}, register_count{2}), make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{6}, register_count{2}));
    return std::cout ? 0 : 1;
}
