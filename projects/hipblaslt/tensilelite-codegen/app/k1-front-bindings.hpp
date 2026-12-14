// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reduction-indices.hpp"
#include "k0-entry.hpp"
#include "k0-reference-layout.hpp"
#include "kernel-configurations.hpp"

namespace tensilelite::app {

inline constexpr k0_reference_layout_detail::pin k1_vector_pins[]{
    {"vgprBase", 6, 20, 1}, {"vgprLocalWriteAddrA", 3, 1, 1}, {"vgprLocalWriteAddrB", 4, 1, 1},
    {"vgprGlobalReadOffsetA", 0, 2, 1}, {"vgprGlobalReadOffsetB", 2, 1, 1},
    {"vgprLocalReadAddrA", 26, 1, 1}, {"vgprLocalReadAddrB", 5, 1, 1}, {"vgprSerial", 27, 1, 1},
};

inline constexpr codegen::kernel_entry_inputs k1_entry_inputs{
    .header={grouped_gfx950_launch.find("Gemm info"), grouped_gfx950_launch.find("kernel info0"),
        grouped_gfx950_launch.find("kernel info1"), grouped_gfx950_launch.find("numWG")},
    .preload=k0_entry_inputs.preload,
    .labels=k0_entry_inputs.labels,
    .lds_bytes=grouped_gfx950.lds_bytes,
    .store_priority=std::nullopt,
    .vgpr_pool=k0_entry_inputs.vgpr_pool,
    .agpr_pool=k0_entry_inputs.agpr_pool,
};

inline constexpr auto k1_entry_registers=[] {
    auto registers=k0_entry_registers;
    registers.serial.range=codegen::make_vector_register_operand(codegen::register_index{27});
    return registers;
}();

struct k1_front_index_bindings {
    codegen::reduction_index_inputs inputs;
    codegen::reduction_index_registers registers;
};

inline k1_front_index_bindings bind_k1_front_indices(const codegen::kernel_entry_bindings& entry) {
    using namespace codegen;
    constexpr auto& config=grouped_gfx950;
    auto inputs=configure_indices(k0_reduction_index_inputs(entry), config);
    // The wave's LDS writers process two A subtiles and one B vector.
    // Padding and base offsets are the quantities in the captured layout.
    inputs.layouts={{
        {.n_stride=32, .k_stride=4, .wave_divisor=64, .wave_stride=512,
         .write_columns=8, .write_stride=32, .pad_interval=128, .pad_bytes=8, .element_bytes=2, .base_bytes=0,
         .unroll_major=true, .global_read_width=config.global_read_width[0], .wave_write_repeats=2},
        {.n_stride=1, .k_stride=64, .wave_divisor=128, .wave_stride=16,
         .write_columns=2, .write_stride=16, .pad_interval=128, .pad_bytes=32, .element_bytes=2, .base_bytes=1152,
         .unroll_major=false, .global_read_width=config.global_read_width[1], .wave_write_repeats=1}
    }};
    auto registers=k0_reduction_index_registers();
    registers.read[0].range=make_vector_register_operand(register_index{26});
    registers.write[0].range=make_vector_register_operand(register_index{3});
    registers.write[1].range=make_vector_register_operand(register_index{4});
    return {inputs, registers};
}

} // namespace tensilelite::app
