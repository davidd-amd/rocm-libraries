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
    using tensilelite::codegen::s;
    using tensilelite::codegen::tensor_address;
    using tensilelite::codegen::v;
    instruction_sequence program;
    program.append(load_argument(k0_launch_argument_layout.find("A"),s(16,2),s(0,2)));
    program.emit("s_waitcnt",{std::string("lgkmcnt(0)")});
    program.append(tensor_address(v(4,2),s(16,2),{{v(1),s(20)},{v(2),s(21)}},2,v(6,2)));
    program.append(flat_load(v(8),v(4,2),2));
    program.emit("s_waitcnt",{std::string("vmcnt(0) lgkmcnt(0)")});
    program.emit("v_cvt_f32_f16",{v(8),v(8)});
    program.emit("v_fma_f32",{v(9),v(8),v(8),v(9)});
    program.append(flat_store(v(4,2),v(9)));
    std::cout<<program;
}
