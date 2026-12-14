// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "descriptor.hpp"

namespace tensilelite::test {

inline constexpr codegen::resource_usage descriptor_probe_usage{5, 1, 4, 0};
inline constexpr codegen::kernel_descriptor ordinary_descriptor_probe{
    "descriptor_ordinary_probe", descriptor_probe_usage};
inline constexpr codegen::kernel_descriptor alternate_descriptor_probe{
    "descriptor_alternate_probe", descriptor_probe_usage, {true, false, false, 0}, 256, 64, 64};
inline constexpr std::array<codegen::launch_argument, 2> descriptor_probe_arguments{
    {{"count", codegen::argument_type::u32}, {"data", codegen::argument_type::f32_pointer}}};
inline constexpr auto alternate_descriptor_layout=
    codegen::make_packed_launch_argument_layout(descriptor_probe_arguments);

inline codegen::instruction_sequence make_descriptor_probe_body() {
    codegen::instruction_sequence body;
    body.emit("v_mov_b32", {codegen::make_vector_register_operand(codegen::register_index{0}), std::int64_t(0)});
    body.emit("s_endpgm");
    return body;
}

} // namespace tensilelite::test
