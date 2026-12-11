// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-launch-fields.hpp"
#include "../kernel-entry.hpp"

namespace tensilelite::codegen::k0 {

inline KernelEntryInputs entry_inputs() {
    constexpr auto& layout=app::k0_launch_argument_layout;
    constexpr unsigned header_bytes=layout.slots[4].offset;
    constexpr auto last_payload_slot=layout.slots[21];
    constexpr unsigned payload_bytes=last_payload_slot.offset+bytes(last_payload_slot.argument.type)-header_bytes;
    return {{layout.slots[0].offset,layout.slots[1].offset,layout.slots[2].offset,layout.slots[3].offset},
            header_bytes,payload_bytes,11,0,0x100,0x104,12672,
            {"label_Bypass_ArgType3_to_ArgType0_Instance1","label_HBMArgs","label_LoadArgsEnd",
             "label_Preload_Offset_Start","label_Bypass_ArgType3_to_ArgType0_Instance2",
             "label_Preload_HBMArgs","label_Preload_LoadArgsEnd","label_common_kernel_entry",
             "label_ArgType3_Routed_To_ArgType0","label_MultiGemm","label_EarlyStop_if_N_is_0","label_NoEarlyStop_N0"},
            {"sgprKernArgAddress","sgprWGM","sgprWorkGroup0","sgprStaggerU","sgprGSU","sgprArgType",
             "vgprSerial","sgprSizeJ"},
            "/* init: add vgpr [6...24) to pool */\n/* init: add vgpr [0...0) to pool */\n"
            "/* init: add agpr [0...4) to pool */\n\n"};
}

inline constexpr KernelEntryRegisters entry_registers{
    s(0,2),s(2,11),s(13,3),s(20),s(22),s(11),s(23),s(21),s(24,22),s(2,3),
    s(10),s(46),s(5),v(26),s(25)
};

inline constexpr std::array tile_counts{s(14),s(15)};

}
