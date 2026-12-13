// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-batch-transport-read.hpp"
#include "k0-output-batch.hpp"
#include "../batch-prepad.hpp"

namespace tensilelite::codegen::k0 {
struct BatchAddresses {
    std::array<ReferenceProgram,5> programs;
    std::array<Reg,4> descriptors;
    std::array<Reg,2> read_vector_offsets, read_scalar_offsets;
    Reg batch_index;
};

struct BatchAddressBindings {
    std::span<const ReferenceAlias> aliases;
    BatchReadLanes lanes;
    OutputBatchRegisters output_registers;
    std::array<unsigned,2> prepad_bytes;
};

inline BatchAddresses emit_batch_addresses(const RoutedArguments& args,const KernelEntryBindings& entry,
    const BatchReadScratch& scratch,OutputTileAddress tile,const kernel::configuration& config,
    const BatchAddressBindings& bindings) {
    auto prepad=emit_batch_address_prepad(args,entry.argument_type,scratch.split_and_address.part(0),bindings.prepad_bytes,
        {"sgprArgType","sgprAddressA","sgprAddressB","label_Skip_Address_Prepad_For_Pointer_Array"});
    auto read=emit_batch_read_regions(args,scratch,config,bindings.aliases,bindings.lanes);
    auto output=emit_k0_output_batch(args,entry,tile,config,bindings.output_registers);
    return {{std::move(prepad),std::move(read.start_a),std::move(read.finish_a_start_b),
             std::move(read.finish_b_and_offsets),std::move(output.instructions)},
            {read.descriptors[0],read.descriptors[1],output.c,output.d},
            read.vector_offsets,read.scalar_offsets,tile.batch};
}

inline BatchAddresses emit_batch_addresses(const RoutedArguments& args,const KernelEntryBindings& entry,
    const BatchReadScratch& scratch,std::optional<OutputTileAddress> output_tile={},
    const kernel::configuration& config=app::k0_configuration) {
    const auto tile=output_tile.value_or(OutputTileAddress{entry.workgroups.part(1),entry.workgroups.part(2)});
    return emit_batch_addresses(args,entry,scratch,tile,config,
        {batch_read_aliases(),{{v(6),v(8)},{v(7),v(9)},{8,8}},output_batch_registers,{2,2}});
}
}
