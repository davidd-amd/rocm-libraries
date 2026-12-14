// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../kernel-entry.hpp"
#include "k0-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr codegen::kernel_entry_inputs k0_entry_inputs{
    .header={k0_launch_argument_layout.find("Gemm info"), k0_launch_argument_layout.find("kernel info0"),
        k0_launch_argument_layout.find("kernel info1"), k0_launch_argument_layout.find("numWG")},
    // The saved writer kept a NOP at the hardware entry. The first preload
    // instruction is one dword later.
    .preload={11, 0, 0x100, 35},
    .labels={
        {"label_Bypass_ArgType3_to_ArgType0_Instance1", "label_HBMArgs", "label_LoadArgsEnd"},
        {"label_Bypass_ArgType3_to_ArgType0_Instance2", "label_Preload_HBMArgs", "label_Preload_LoadArgsEnd"},
        "label_Preload_Offset_Start", "label_common_kernel_entry", "label_ArgType3_Routed_To_ArgType0",
        "label_MultiGemm", "label_EarlyStop_if_N_is_0", "label_NoEarlyStop_N0"},
    .lds_bytes=12672,
    .store_priority=3,
    .vgpr_pool={{{6, 18}, {0, 0}}},
    .agpr_pool={0, 4},
};

inline constexpr codegen::kernel_entry_registers k0_entry_registers{
    .kernarg={"sgprKernArgAddress", codegen::make_scalar_register_operand(codegen::register_index{0}, codegen::register_count{2})},
    .workgroups={"sgprWorkGroup0", codegen::make_scalar_register_operand(codegen::register_index{2}, codegen::register_count{3})},
    .wgm={"sgprWGM", codegen::make_scalar_register_operand(codegen::register_index{11})},
    .stagger={"sgprStaggerU", codegen::make_scalar_register_operand(codegen::register_index{10})},
    .gsu={"sgprGSU", codegen::make_scalar_register_operand(codegen::register_index{46})},
    .arg_type={"sgprArgType", codegen::make_scalar_register_operand(codegen::register_index{5})},
    .serial={"vgprSerial", codegen::make_vector_register_operand(codegen::register_index{26})},
    .grouped_n={"sgprSizeJ", codegen::make_scalar_register_operand(codegen::register_index{25})},
    // This scratch range is released before binding the C buffer descriptor.
    .gemm_count=codegen::make_scalar_register_operand(codegen::register_index{20}),
    .decoded_type=codegen::make_scalar_register_operand(codegen::register_index{21}),
    .packed_info=codegen::make_scalar_register_operand(codegen::register_index{22}),
    .workgroup_count=codegen::make_scalar_register_operand(codegen::register_index{23}),
    .incoming_preload=codegen::make_scalar_register_operand(codegen::register_index{2}, codegen::register_count{k0_entry_inputs.preload.dwords}),
    .incoming_workgroups=codegen::make_scalar_register_operand(codegen::register_index{k0_entry_inputs.preload.user_sgprs()}, codegen::register_count{3}),
    .payload=codegen::make_scalar_register_operand(codegen::register_index{24}, codegen::register_count{22}),
    .incoming_serial=codegen::make_vector_register_operand(codegen::register_index{0}),
};

} // namespace tensilelite::app
