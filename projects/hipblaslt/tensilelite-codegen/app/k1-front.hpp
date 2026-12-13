// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-front.hpp"
#include "k1-descriptor.hpp"

namespace tensilelite::app {

inline constexpr k0_reference_layout_detail::pin k1_vector_pins[]{
    {"vgprBase",6,20,1},{"vgprLocalWriteAddrA",3,1,1},{"vgprLocalWriteAddrB",4,1,1},
    {"vgprGlobalReadOffsetA",0,2,1},{"vgprGlobalReadOffsetB",2,1,1},
    {"vgprLocalReadAddrA",26,1,1},{"vgprLocalReadAddrB",5,1,1},{"vgprSerial",27,1,1},
};

inline constexpr codegen::kernel_entry_inputs k1_entry_inputs{
    .header={grouped_gfx950_launch.find("Gemm info"),grouped_gfx950_launch.find("kernel info0"),
        grouped_gfx950_launch.find("kernel info1"),grouped_gfx950_launch.find("numWG")},
    .preload=k0_entry_inputs.preload,
    .labels=k0_entry_inputs.labels,
    .lds_bytes=grouped_gfx950.lds_bytes,
    .store_priority=std::nullopt,
    .vgpr_pool=k0_entry_inputs.vgpr_pool,
    .agpr_pool=k0_entry_inputs.agpr_pool,
};

inline k0_reference_layout_data k1_reference_layout() {
    return reference_layout(k1_reference_symbol,grouped_gfx950,k1_vector_pins);
}

inline k0_front emit_k1_front(std::ostream& out,const k0_reference_layout_data& layout,
    std::vector<k0_region>* regions=nullptr) {
    using namespace codegen;
    constexpr auto& config=grouped_gfx950;
    auto registers=k0_entry_registers;
    registers.serial.range=make_vector_register_operand(register_index{27});
    const auto entry=emit_kernel_entry(k1_entry_inputs,registers);
    auto indices=configure_indices(k0_reduction_index_inputs(entry.bindings),config);
    // Front local write assignment takes one wave's read coordinates.
    // The repeats follow the resolved K1 NRP for A/B respectively.
    indices.layouts={{{32,4,64,512,8,32,128,8,2,0,true,config.global_read_width[0],2},
        {1,64,128,16,2,16,128,32,2,1152,false,config.global_read_width[1],1}}};
    auto lanes=k0_reduction_index_registers();
    lanes.read[0].range=make_vector_register_operand(register_index{26});
    lanes.write[0].range=make_vector_register_operand(register_index{3});
    lanes.write[1].range=make_vector_register_operand(register_index{4});
    return emit_reference_front(out,layout,regions,config,k1_reference_descriptor,
        grouped_gfx950_launch,entry,indices,lanes,argument_form::inline_arguments);
}

} // namespace tensilelite::app
