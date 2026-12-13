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

inline constexpr auto store_coordinate_tile=app::k0_configuration.macro_tile;
inline constexpr StoreCoordinateRegisters store_coordinate_registers{
    {v(0),v(1)},{v(2),v(3)},v(4),v(5),s(8)};

inline StoreCoordinateInputs store_coordinate_inputs(const MappedTile& tile,const RoutedFields& fields,
                                                      std::array<unsigned,2> macro_tile=store_coordinate_tile,
                                                      Reg serial=entry_registers.serial) {
    return {{serial,"vgprSerial"},
        {tile.x,"sgprWorkGroup0"},{tile.y,"sgprWorkGroup1"},
        {fields.stride_c0,output_batch_names.c.tile_stride},{fields.stride_d0,output_batch_names.d.tile_stride},
        macro_tile};
}

inline StoreCoordinates emit_store_coordinates(const MappedTile& tile,const RoutedFields& fields,
                                               std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    return emit_mfma16x16_store_coordinates(store_coordinate_inputs(tile,fields,macro_tile),store_coordinate_registers);
}

inline ReferenceProgram emit_workspace_stores(const SplitPartition& partition,const RoutedFields& fields,
    const WorkspaceSlice& slice,AccumulatorRange accumulators,const StoreCoordinates& coordinates,
    std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    const auto in=store_coordinate_inputs(partition.tile,fields,macro_tile);
    const std::array axes{
        WorkspaceStoreAxis{{fields.m,"sgprSizeI"},{tile_counts[0],"sgprNumWorkGroups0"},in.tile_x,in.tile_size[0]},
        WorkspaceStoreAxis{{fields.n,"sgprSizeJ"},{tile_counts[1],"sgprNumWorkGroups1"},in.tile_y,in.tile_size[1]}};
    return emit_workspace_store({partition.packed_gsu,{slice.descriptor_d,"sgprSrdD"},
        in.stride_c,in.stride_d,k0_gsu_encoding,axes,{v(0,11),"vgprValuC"},
        {0xfffff000,ReferenceConstant{"BufferOOB"}},4,36},accumulators,
        {coordinates.coordinates,coordinates.row_offsets,{s(58,2),s(62,2)},
         s(8),s(12),s(28,2),s(30),v(6),v(9,2),v(7,2)},
        {"label_GSU_5","label_GW_B0_MB","label_GW_B0_FD0_MB","label_GW_B0_FD0_VW1_MB",
         "label_GW_End_1","label_KernelEnd",{"sgprAddressScaleAlphaVec","sgprSrdScaleAlphaVec"}});
}

inline WorkspaceOutput emit_workspace_output(const SplitPartition& partition,const RoutedFields& fields,
                                             const WorkspaceSlice& slice,AccumulatorRange accumulators,
                                             std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    auto coordinates=emit_store_coordinates(partition.tile,fields,macro_tile);
    auto stores=emit_workspace_stores(partition,fields,slice,accumulators,coordinates,macro_tile);
    return {std::move(coordinates),std::move(stores)};
}

}
