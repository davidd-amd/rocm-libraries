// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gemm-launch-fields.hpp"
#include "../kernel-entry.hpp"

namespace tensilelite::codegen {

inline KernelEntryInputs gfx950_gemm_entry_inputs(layout_view layout,unsigned lds_bytes,
                                                 bool use_store_priority) {
    constexpr auto stride_c1_index=21u;
    if(layout.slots.size()<=stride_c1_index || layout.slots[stride_c1_index].argument.name!="strideC1")
        throw std::invalid_argument("GEMM entry requires the common launch payload");
    const auto header_bytes=layout.slots[4].offset;
    const auto last_payload_slot=layout.slots[stride_c1_index];
    const auto payload_bytes=last_payload_slot.offset+bytes(last_payload_slot.argument.type)-header_bytes;
    return {{layout.slots[0].offset,layout.slots[1].offset,layout.slots[2].offset,layout.slots[3].offset},
            header_bytes,payload_bytes,11,0,0x100,0x104,lds_bytes,
            {"label_Bypass_ArgType3_to_ArgType0_Instance1","label_HBMArgs","label_LoadArgsEnd",
             "label_Preload_Offset_Start","label_Bypass_ArgType3_to_ArgType0_Instance2",
             "label_Preload_HBMArgs","label_Preload_LoadArgsEnd","label_common_kernel_entry",
             "label_ArgType3_Routed_To_ArgType0","label_MultiGemm","label_EarlyStop_if_N_is_0","label_NoEarlyStop_N0"},
            {"sgprKernArgAddress","sgprWGM","sgprWorkGroup0","sgprStaggerU","sgprGSU","sgprArgType",
             "vgprSerial","sgprSizeJ"},
            "/* init: add vgpr [6...24) to pool */\n/* init: add vgpr [0...0) to pool */\n"
            "/* init: add agpr [0...4) to pool */\n\n",use_store_priority};
}

inline constexpr KernelEntryRegisters gfx950_gemm_entry_registers(Reg serial) {
    return {
    s(0,2),s(2,11),s(13,3),s(20),s(22),s(11),s(23),s(21),s(24,22),s(2,3),
    s(10),s(46),s(5),serial,s(25)};
}

}
