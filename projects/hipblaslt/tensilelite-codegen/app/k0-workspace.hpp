// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../workspace.hpp"
#include "k0-split-partition.hpp"

namespace tensilelite::app {

struct k0_workspace {
    codegen::workspace_slice slice;
    codegen::kernel_assembly stores;
};

inline k0_workspace emit_k0_workspace(const k0_split_traversal& traversal,const codegen::routed_arguments& route,
    const codegen::batch_address_inputs& batch,codegen::register_name tiles_x,codegen::register_name tiles_y,
    codegen::register_name free_sizes,codegen::output_lanes lanes,std::array<unsigned,2> tile=ordinary_gfx950.tile,
    codegen::workspace_address_registers scratch={codegen::make_scalar_register_operand(codegen::register_index{72},codegen::register_count{2}),codegen::make_scalar_register_operand(codegen::register_index{74},codegen::register_count{2})}) {
    using namespace codegen;
    const auto& [partition,addresses,reduction]=traversal;
    const auto& f=route.fields;
    const auto& c=batch.tensors[2];
    const auto& d=batch.tensors[3];
    const workspace_layout layout{addresses.stores[0].descriptor,addresses.stores[1].descriptor,
        free_sizes,{c.leading_stride,f.stride_c.part(0)},{c.batch_stride,f.stride_c.part(1)},4,
        "label_GSU_2",{addresses.stores[0].element_shift.name,c.address}};
    const workspace_store_inputs inputs{{batch.extent_aliases[0],f.m},{batch.extent_aliases[1],f.n},tiles_x,tiles_y,
        layout.stride_c_n,{d.leading_stride,f.stride_d.part(0)},batch.buffer_oob,
        {"label_GSU_5","label_GW_B0_MB","label_GW_B0_FD0_MB","label_GW_B0_FD0_VW1_MB_NonEdge",
         "label_GW_B0_FD0_VW1_MB_NonEdgeEnd","label_GW_B0_FD0_VW1_MB_Else","label_GW_B0_FD0_VW1_MB_Then",
         "label_GW_End_1","label_KernelEnd"},{"sgprAddressScaleAlphaVec","sgprSrdScaleAlphaVec"},tile};
    const workspace_store_registers registers{lanes,make_scalar_register_operand(register_index{8}),k0_loop_counter.range,
        make_scalar_register_operand(register_index{28},register_count{2}),make_scalar_register_operand(register_index{58},register_count{2}),make_scalar_register_operand(register_index{62},register_count{2}),make_scalar_register_operand(register_index{30}),make_vector_register_operand(register_index{7}),make_vector_register_operand(register_index{9},register_count{2}),make_vector_register_operand(register_index{6}),make_vector_register_operand(register_index{9},register_count{2}),make_vector_register_operand(register_index{7},register_count{2}),{"vgprValuC",make_vector_register_operand(register_index{0},register_count{11})}};
    auto slice=emit_workspace_address(workspace_partition(partition),layout,scratch);
    auto stores=emit_workspace_store(slice,reduction.accumulators,inputs,registers);
    return {std::move(slice),std::move(stores)};
}

} // namespace tensilelite::app
