// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-output-setup.hpp"
#include "../ordinary-output.hpp"

namespace tensilelite::app {

inline codegen::output_variant_inputs k0_output_variant_inputs(const codegen::routed_arguments& route,
    const k0_split_traversal& traversal, const k0_output_setup& output) {
    using namespace codegen;
    const auto& f=route.fields;
    const auto& mapped=traversal.partition.mapped;
    const auto tiles=k0_reduction_index_registers().tile_count;
    output_variant_inputs inputs{};
    inputs.m={"sgprSizeI", f.m};
    inputs.n={"sgprSizeJ", f.n};
    inputs.tiles_x=tiles[0];
    inputs.tiles_y=tiles[1];
    inputs.mapped_x=mapped.x;
    inputs.mapped_y=mapped.y;
    inputs.stride_c_n={"sgprStrideC1J", f.stride_c.part(0)};
    inputs.stride_d_n={"sgprStrideD1J", f.stride_d.part(0)};
    inputs.alpha_pair={"sgprAlpha", {.bank=f.alpha.bank, .first=f.alpha.first, .width=2}};
    inputs.beta={"sgprBeta", f.beta};
    inputs.buffer_oob={"BufferOOB", 0xfffff000};
    inputs.tile=output.tile;
    return bind_output_variants(output.ordinary, output.ordinary_staging, inputs);
}

inline constexpr codegen::output_route_labels k0_beta_zero_labels{
    "label_GW_B0_GSU1", "label_GW_B0_FD0_GSU1", "label_GW_B0_FD0_VW1_GSU1_NonEdge",
    "label_GW_B0_FD0_VW1_GSU1_NonEdgeEnd", "label_GW_B0_FD0_VW1_GSU1_Else", "label_GW_B0_FD0_VW1_GSU1_Then",
    "label_GW_End_2", "_4", "_3"};
inline constexpr std::string_view k0_beta_active_entry="label_GW_B1_GSU1";

inline constexpr auto k0_beta_zero_registers=[] {
    using namespace codegen;
    return output_variant_registers{{"vgprValuC", make_vector_register_operand(register_index{0}, register_count{26})}, make_scalar_register_operand(register_index{28}, register_count{2}), make_scalar_register_operand(register_index{58}, register_count{2}), make_scalar_register_operand(register_index{62}, register_count{2}), make_scalar_register_operand(register_index{12}), make_vector_register_operand(register_index{6}), make_vector_register_operand(register_index{4}),
        {make_vector_register_operand(register_index{10}, register_count{2}), make_vector_register_operand(register_index{12}), make_vector_register_operand(register_index{13}), {make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{9})}, {make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{7})}},
        {make_vector_register_operand(register_index{7}, register_count{2}), make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{10}), {make_vector_register_operand(register_index{12}), make_vector_register_operand(register_index{14})}, {make_vector_register_operand(register_index{11}), make_vector_register_operand(register_index{13})}}};
}();

inline constexpr codegen::output_route_labels k0_beta_active_labels{
    k0_beta_active_entry, "label_GW_B1_FD0_GSU1", "label_GW_B1_FD0_VW1_GSU1_NonEdge",
    "label_GW_B1_FD0_VW1_GSU1_NonEdgeEnd", "label_GW_B1_FD0_VW1_GSU1_Else", "label_GW_B1_FD0_VW1_GSU1_Then",
    k0_beta_zero_labels.output_end, "_Beta_1", "_Beta"};

inline constexpr auto k0_beta_active_registers=[] {
    using namespace codegen;
    auto registers=k0_beta_zero_registers;
    registers.normal={make_vector_register_operand(register_index{10}, register_count{2}), make_vector_register_operand(register_index{13}), make_vector_register_operand(register_index{14}), {make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{9})}, {make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{7})}};
    registers.edge={make_vector_register_operand(register_index{7}, register_count{2}), make_vector_register_operand(register_index{10}), make_vector_register_operand(register_index{11}), {make_vector_register_operand(register_index{13}), make_vector_register_operand(register_index{16})}, {make_vector_register_operand(register_index{12}), make_vector_register_operand(register_index{15})}};
    return registers;
}();

inline constexpr auto k0_beta_active_reads=[] {
    using namespace codegen;
    return output_beta_reads{make_vector_register_operand(register_index{8}), {make_vector_register_operand(register_index{12}), make_vector_register_operand(register_index{15})}, {make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{14})}};
}();

} // namespace tensilelite::app
