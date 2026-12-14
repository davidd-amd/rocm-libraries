// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "routing.hpp"

#include <iostream>

int main() {
    using namespace tensilelite::codegen;
    std::cout << divide_u32({make_scalar_register_operand(register_index{0}), make_scalar_register_operand(register_index{1}), make_scalar_register_operand(register_index{2}), make_scalar_register_operand(register_index{3}), make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{5}), make_scalar_register_operand(register_index{6})}, "test");
    return std::cout ? 0 : 1;
}
