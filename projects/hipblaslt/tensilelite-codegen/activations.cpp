// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "epilogue.hpp"
#include <iostream>
int main() {
    using tensilelite::codegen::activation_dispatch;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::make_vector_register_operand;
    std::cout<<activation_dispatch(make_scalar_register_operand(register_index{60}), make_vector_register_operand(register_index{24}), make_vector_register_operand(register_index{25}), make_scalar_register_operand(register_index{61}), make_scalar_register_operand(register_index{62}), "test");
}
