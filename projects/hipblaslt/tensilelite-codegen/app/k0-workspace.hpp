// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../store-coordinates.hpp"
#include "../workspace-store.hpp"
#include "k0-workspace-address.hpp"

namespace tensilelite::codegen::k0 {

struct WorkspaceOutput {
    StoreCoordinates coordinates;
    ReferenceProgram stores;
};

inline WorkspaceOutput emit_workspace_output(const SplitPartition& partition,const RoutedFields& fields,
                                             const WorkspaceSlice& slice,AccumulatorRange accumulators) {
    constexpr std::array size{32u,32u};
    const BatchReadBinding x{partition.tile.x,"sgprWorkGroup0"},y{partition.tile.y,"sgprWorkGroup1"};
    const BatchReadBinding stride_c{fields.stride_c0,output_batch_names.c.tile_stride};
    const BatchReadBinding stride_d{fields.stride_d0,output_batch_names.d.tile_stride};
    auto coordinates=emit_mfma16x16_store_coordinates(
        {{entry_registers.serial,"vgprSerial"},x,y,stride_c,stride_d,size},
        {{v(0),v(1)},{v(2),v(3)},v(4),v(5),s(8)});
    const std::array axes{
        WorkspaceStoreAxis{{fields.m,"sgprSizeI"},{tile_counts[0],"sgprNumWorkGroups0"},x,size[0]},
        WorkspaceStoreAxis{{fields.n,"sgprSizeJ"},{tile_counts[1],"sgprNumWorkGroups1"},y,size[1]}};
    auto stores=emit_workspace_store({partition.packed_gsu,{slice.descriptor_d,"sgprSrdD"},
        stride_c,stride_d,k0_gsu_encoding,axes,{v(0,11),"vgprValuC"},
        {0xfffff000,ReferenceConstant{"BufferOOB"}},4,36},accumulators,
        {coordinates.coordinates,coordinates.row_offsets,{s(58,2),s(62,2)},
         s(8),s(12),s(28,2),s(30),v(6),v(9,2),v(7,2)},
        {"label_GSU_5","label_GW_B0_MB","label_GW_B0_FD0_MB","label_GW_B0_FD0_VW1_MB",
         "label_GW_End_1","label_KernelEnd",{"sgprAddressScaleAlphaVec","sgprSrdScaleAlphaVec"}});
    return {std::move(coordinates),std::move(stores)};
}

}
