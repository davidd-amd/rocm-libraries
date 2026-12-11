// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../output-batch-addresses.hpp"
#include "k0-entry.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr auto output_batch_names=OutputBatchNames{
    {"sgprAddressC","sgprSrdC","sgprStrideC1J","sgprStrideCK","sgprGSULog2BpeC"},
    {"sgprAddressD","sgprSrdD","sgprStrideD1J","sgprStrideDK","sgprGSULog2BpeD"},
    "sgprArgType","sgprGSU","sgprWorkGroup1","sgprWorkGroup2","sgprKernArgAddress",
    "MT1","BufferOOB","Srd127_96"};

inline constexpr auto output_batch_registers=OutputBatchRegisters{
    s(20,4),s(16,4),s(72,2),s(74),s(75),s(8),s(9)};

inline constexpr auto output_batch_pointer_offsets(Reg kernarg,layout_view layout=app::k0_configuration.launch_layout) {
    const auto header_bytes=layout.slots[4].offset;
    constexpr std::size_t c_offset_field=30,d_offset_field=29;
    static_assert(app::k0_launch_argument_layout.slots[c_offset_field].argument.name=="batchOffsetC");
    static_assert(app::k0_launch_argument_layout.slots[d_offset_field].argument.name=="batchOffsetD");
    auto c=layout.slots[c_offset_field];
    auto d=layout.slots[d_offset_field];
    c.offset-=header_bytes;
    d.offset-=header_bytes;
    return OutputBatchPointerOffsets{kernarg,c,d};
}

struct OutputTileAddress { Reg y,batch; };

inline OutputBatchAddresses emit_k0_output_batch(const RoutedArguments& args,const KernelEntryBindings& entry,
                                                OutputTileAddress workgroup,const kernel::configuration& config=app::k0_configuration) {
    OutputBatchInputs inputs{entry.argument_type,entry.split_config,workgroup.y,workgroup.batch,
                             config.macro_tile[1],0xfffff000,0x20000};
    if(args.route==ArgumentRoute::Ordinary)
        inputs.pointer_offsets=output_batch_pointer_offsets(entry.kernarg,config.launch_layout);
    return emit_batch_output_addresses(args,inputs,output_batch_registers,output_batch_names);
}

inline OutputBatchAddresses emit_k0_output_batch(const RoutedArguments& args,const KernelEntryBindings& entry) {
    return emit_k0_output_batch(args,entry,{entry.workgroups.part(1),entry.workgroups.part(2)});
}
}
