// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "compute.hpp"
#include <iostream>
int main() {
    using tensilelite::codegen::compute_registers;
    using tensilelite::codegen::mfma_tile;
    using tensilelite::codegen::reduction;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::tile_coordinates;
    using tensilelite::codegen::make_vector_register_operand;
    mfma_tile tile{make_scalar_register_operand(register_index{68}), make_scalar_register_operand(register_index{20}), make_scalar_register_operand(register_index{21}), make_scalar_register_operand(register_index{22}), make_scalar_register_operand(register_index{24}, register_count{2}), make_scalar_register_operand(register_index{26}, register_count{2}), make_scalar_register_operand(register_index{28}), make_scalar_register_operand(register_index{29}), make_scalar_register_operand(register_index{69})};
    compute_registers roles{make_vector_register_operand(register_index{0}), make_vector_register_operand(register_index{1}), make_vector_register_operand(register_index{2}), make_vector_register_operand(register_index{3}), make_vector_register_operand(register_index{4}), make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{8}, register_count{2}), make_vector_register_operand(register_index{10}, register_count{2}), make_vector_register_operand(register_index{18}, register_count{4}), make_vector_register_operand(register_index{14}, register_count{2}), make_vector_register_operand(register_index{16}, register_count{2}), make_scalar_register_operand(register_index{70}, register_count{2}), make_scalar_register_operand(register_index{72}, register_count{2}), make_scalar_register_operand(register_index{74}), 0};
    std::cout<<tile_coordinates(roles, make_scalar_register_operand(register_index{2}), make_scalar_register_operand(register_index{3}))<<reduction(tile, roles, "gemm");
}
