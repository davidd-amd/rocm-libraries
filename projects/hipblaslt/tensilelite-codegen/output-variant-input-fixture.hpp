// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-variants.hpp"

namespace tensilelite::test::output_variant {
namespace c = tensilelite::codegen;

constexpr auto sgpr(unsigned first, unsigned width=1) {
    return c::make_scalar_register_operand(c::register_index{first}, c::register_count{width});
}

constexpr auto vgpr(unsigned first, unsigned width=1) {
    return c::make_vector_register_operand(c::register_index{first}, c::register_count{width});
}

// Deliberately use synthetic slots, including an LDS gap, to test the
// emitter's supplied bindings without running the launch and setup emitters.
inline constexpr c::output_variant_inputs variant_inputs{
    .lanes={vgpr(0), vgpr(1), vgpr(2), vgpr(3)},
    .accumulators={4, 4},
    .descriptors={{{"c_desc", sgpr(0, 4)}, {"d_desc", sgpr(4, 4)}}},
    .m={"m", sgpr(8)}, .n={"n", sgpr(9)}, .tiles_x={"tiles_x", sgpr(10)}, .tiles_y={"tiles_y", sgpr(11)},
    .mapped_x={"map_x", sgpr(12)}, .mapped_y={"map_y", sgpr(13)},
    .stride_c_n={"stride_c", sgpr(14)}, .stride_d_n={"stride_d", sgpr(15)},
    .alpha_pair={"alpha", sgpr(16, 2)}, .beta={"beta", sgpr(17)},
    .activation_type={"act_type", sgpr(18)}, .activation_alpha={"act_alpha", sgpr(19)},
    .activation_beta={"act_beta", sgpr(20)},
    .buffer_oob={"oob", 0xfffff000},
    .bias_lds=0, .scale_lds=256, .tile={32, 32}};

inline constexpr c::output_variant_registers variant_registers{
    .value_alias={"values", vgpr(8, 2)}, .tile_dispatch=sgpr(22, 2), .mask_m=sgpr(24, 2), .mask_mn=sgpr(26, 2),
    .row_scratch=sgpr(28), .oob=vgpr(4), .activation_tmp=vgpr(5),
    .normal={vgpr(8, 2), vgpr(10), vgpr(11), {vgpr(12), vgpr(12)}, {vgpr(13), vgpr(13)}},
    .edge={vgpr(8, 2), vgpr(10), vgpr(11), {vgpr(12), vgpr(13)}, {vgpr(14), vgpr(15)}}};

inline constexpr c::output_beta_reads beta_reads{vgpr(16), {vgpr(17), vgpr(18)}, {vgpr(17), vgpr(18)}};
inline constexpr c::output_route_labels active_labels{
    "active", "active_factor_zero", "active_normal", "active_normal_end", "active_edge_m", "active_edge_n",
    "output_end", "_active_normal", "_active_edge"};
inline constexpr c::output_route_labels zero_labels{
    "zero", "zero_factor_zero", "zero_normal", "zero_normal_end", "zero_edge_m", "zero_edge_n",
    "output_end", "_zero_normal", "_zero_edge"};

} // namespace tensilelite::test::output_variant
