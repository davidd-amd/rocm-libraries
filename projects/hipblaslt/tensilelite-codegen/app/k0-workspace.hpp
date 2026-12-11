// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../workspace.hpp"
#include "k0-split-partition.hpp"

namespace tensilelite::app {

struct K0Workspace {
    codegen::WorkspaceSlice slice;
    codegen::KernelAssembly stores;
};

inline K0Workspace emit_k0_workspace(const K0SplitTraversal& traversal,const codegen::RoutedArguments& route,
    const codegen::BatchAddressInputs& batch,codegen::RegisterName tiles_x,codegen::RegisterName tiles_y,
    codegen::RegisterName free_sizes,codegen::OutputLanes lanes,std::array<unsigned,2> tile=ordinary_gfx950.tile,
    codegen::WorkspaceAddressRegisters scratch={codegen::s(72,2),codegen::s(74,2)}) {
    using namespace codegen;
    const auto& [partition,addresses,reduction]=traversal;
    const auto& f=route.fields;
    const auto& c=batch.tensors[2];
    const auto& d=batch.tensors[3];
    const WorkspaceLayout layout{addresses.stores[0].descriptor,addresses.stores[1].descriptor,
        free_sizes,{c.leading_stride,f.stride_c.part(0)},{c.batch_stride,f.stride_c.part(1)},4,
        "label_GSU_2",{addresses.stores[0].element_shift.name,c.address}};
    const WorkspaceStoreInputs inputs{{batch.extent_aliases[0],f.m},{batch.extent_aliases[1],f.n},tiles_x,tiles_y,
        layout.stride_c_n,{d.leading_stride,f.stride_d.part(0)},batch.buffer_oob,
        {"label_GSU_5","label_GW_B0_MB","label_GW_B0_FD0_MB","label_GW_B0_FD0_VW1_MB_NonEdge",
         "label_GW_B0_FD0_VW1_MB_NonEdgeEnd","label_GW_B0_FD0_VW1_MB_Else","label_GW_B0_FD0_VW1_MB_Then",
         "label_GW_End_1","label_KernelEnd"},{"sgprAddressScaleAlphaVec","sgprSrdScaleAlphaVec"},tile};
    const WorkspaceStoreRegisters registers{lanes,s(8),k0_loop_counter.range,
        s(28,2),s(58,2),s(62,2),s(30),v(7),v(9,2),v(6),v(9,2),v(7,2),{"vgprValuC",v(0,11)}};
    auto slice=emit_workspace_address(workspace_partition(partition),layout,scratch);
    auto stores=emit_workspace_store(slice,reduction.accumulators,inputs,registers);
    return {std::move(slice),std::move(stores)};
}

} // namespace tensilelite::app
