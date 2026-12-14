// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "kernel.hpp"
#include <iostream>
int main() {
    using tensilelite::codegen::instruction_sequence;
    using tensilelite::codegen::flat_load;
    using tensilelite::codegen::flat_store;
    using tensilelite::app::k0_launch_argument_layout;
    using tensilelite::codegen::load_argument;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::tensor_address;
    using tensilelite::codegen::make_vector_register_operand;
    instruction_sequence program;
    program.append(load_argument(k0_launch_argument_layout.find("A"), make_scalar_register_operand(register_index{16}, register_count{2}), make_scalar_register_operand(register_index{0}, register_count{2})));
    program.emit("s_waitcnt", {std::string("lgkmcnt(0)")});
    program.append(tensor_address(make_vector_register_operand(register_index{4}, register_count{2}), make_scalar_register_operand(register_index{16}, register_count{2}), {{make_vector_register_operand(register_index{1}), make_scalar_register_operand(register_index{20})}, {make_vector_register_operand(register_index{2}), make_scalar_register_operand(register_index{21})}}, 2, make_vector_register_operand(register_index{6}, register_count{2})));
    program.append(flat_load(make_vector_register_operand(register_index{8}), make_vector_register_operand(register_index{4}, register_count{2}), 2));
    program.emit("s_waitcnt", {std::string("vmcnt(0) lgkmcnt(0)")});
    program.emit("v_cvt_f32_f16", {make_vector_register_operand(register_index{8}), make_vector_register_operand(register_index{8})});
    program.emit("v_fma_f32", {make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{8}), make_vector_register_operand(register_index{8}), make_vector_register_operand(register_index{9})});
    program.append(flat_store(make_vector_register_operand(register_index{4}, register_count{2}), make_vector_register_operand(register_index{9})));
    std::cout<<program;
}
