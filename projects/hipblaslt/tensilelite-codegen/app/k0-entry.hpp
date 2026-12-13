// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../kernel-entry.hpp"
#include "k0-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr codegen::kernel_entry_inputs k0_entry_inputs{
    .header={k0_launch_argument_layout.find("Gemm info"),k0_launch_argument_layout.find("kernel info0"),
        k0_launch_argument_layout.find("kernel info1"),k0_launch_argument_layout.find("numWG")},
    // The saved writer kept a NOP at the hardware entry. The first preload
    // instruction is one dword later.
    .preload={11,0,0x100,35},
    .labels={
        {"label_Bypass_ArgType3_to_ArgType0_Instance1","label_HBMArgs","label_LoadArgsEnd"},
        {"label_Bypass_ArgType3_to_ArgType0_Instance2","label_Preload_HBMArgs","label_Preload_LoadArgsEnd"},
        "label_Preload_Offset_Start","label_common_kernel_entry","label_ArgType3_Routed_To_ArgType0",
        "label_MultiGemm","label_EarlyStop_if_N_is_0","label_NoEarlyStop_N0"},
    .lds_bytes=12672,
    .store_priority=3,
    .vgpr_pool={{{6,18},{0,0}}},
    .agpr_pool={0,4},
};

inline constexpr codegen::kernel_entry_registers k0_entry_registers{
    .kernarg={"sgprKernArgAddress",codegen::s(0,2)},
    .workgroups={"sgprWorkGroup0",codegen::s(2,3)},
    .wgm={"sgprWGM",codegen::s(11)},
    .stagger={"sgprStaggerU",codegen::s(10)},
    .gsu={"sgprGSU",codegen::s(46)},
    .arg_type={"sgprArgType",codegen::s(5)},
    .serial={"vgprSerial",codegen::v(26)},
    .grouped_n={"sgprSizeJ",codegen::s(25)},
    // This scratch range is released before binding the C buffer descriptor.
    .gemm_count=codegen::s(20),
    .decoded_type=codegen::s(21),
    .packed_info=codegen::s(22),
    .workgroup_count=codegen::s(23),
    .incoming_preload=codegen::s(2,k0_entry_inputs.preload.dwords),
    .incoming_workgroups=codegen::s(k0_entry_inputs.preload.user_sgprs(),3),
    .payload=codegen::s(24,22),
    .incoming_serial=codegen::v(0),
};

} // namespace tensilelite::app
