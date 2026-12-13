// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../workspace-address.hpp"
#include "k0-gsu.hpp"
#include "k0-output-batch.hpp"

namespace tensilelite::codegen::k0 {

inline WorkspaceSlice emit_workspace_address(const SplitPartition& partition,const RoutedFields& fields,
    const OutputBatchAddresses& descriptors,WorkspaceAddressRegisters registers={s(72,2),s(74,2)}) {
    constexpr std::string_view sizes_alias="sgprSizesFree";
    constexpr unsigned workspace_log2_element_bytes=2;
    const WorkspaceAddressInputs inputs{partition.packed_gsu,
        {partition.coordinates.split_index,split_index_pair.alias},
        {{{fields.m,output_reference_register(sizes_alias,0,true)},
          {fields.n,output_reference_register(sizes_alias,1)},
          {fields.batch_count,output_reference_register(sizes_alias,2)}}},
        {{{fields.stride_c0,output_batch_names.c.tile_stride},
          {fields.stride_c1,output_batch_names.c.batch_stride}}},
        workspace_log2_element_bytes,k0_gsu_encoding,output_batch_names.d.srd,"label_GSU_2",
        {output_batch_names.c.log2_bytes,output_batch_names.c.base}};
    return codegen::emit_workspace_address(descriptors,inputs,registers);
}
}
