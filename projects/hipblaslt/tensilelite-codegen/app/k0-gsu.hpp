// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../split-coordinates.hpp"
#include "../split-counts.hpp"
#include "../split-read.hpp"
#include "k0-launch-mapping.hpp"
#include "k0-stagger.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr unsigned split_depth_u=app::k0_configuration.depth_u;
inline constexpr BatchReadBinding split_index_pair{s(6,2),"sgprGSUSumIdx"};

inline SplitCoordinates normalize_split_y(const RawGrid& grid,const KernelEntryBindings& entry) {
    return emit_split_coordinates(grid,{tile_counts[1],"sgprNumWorkGroups1"},{entry.split_config,"sgprGSU"},
        {split_index_pair,{s(8),"sgprGSULog2BpeC"},{s(9),"sgprGSULog2BpeD"},s(16),v(12),v(13)},
        {"sgprWorkGroup1","label_GSU","label_GSUWGMRR","label_GSUWGMRR_End","label_GSU_End"},
        k0_gsu_encoding,2,2);
}

inline std::array<ReferenceProgram,2> emit_split_read_offsets(const SplitReadInputs& in,
                                                              const BatchReadScratch& consumer) {
    const SplitReadRegisters scratch{consumer.split_and_address,v(12),v(13)};
    return {emit_split_read_offset(in,scratch,"label_GSUC_A"),emit_split_read_offset(in,scratch,"label_GSUC_B")};
}

struct SplitPartition {
    SplitCoordinates coordinates;
    MappedTile tile;
    std::array<ReferenceProgram,2> read_offsets;
    ReferenceProgram increments;
    SplitCountPrograms counts;
    SplitCountRequest count_request;
    ReductionTraversal traversal;
    BatchReadBinding packed_gsu;
};

inline SplitPartition emit_split_partition(SplitCoordinates coordinates,MappedTile mapped,
    const KernelEntryBindings& entry,const RoutedFields& fields,const BatchReadScratch& read_scratch,
    unsigned depth_u,SplitCountScratch count_scratch,bool defer_full_count) {
    const BatchReadBinding packed{entry.split_config,"sgprGSU"},k{fields.k,"sgprSizesSum"};
    const BatchReadBinding loop{s(12),"sgprLoopCounterL"},saved{s(13),"sgprOrigLoopCounter"};
    const BatchReadBinding index{Reg{Bank::Scalar,coordinates.split_index.first,2},split_index_pair.alias};
    auto offsets=emit_split_read_offsets({packed,index,k,loop,depth_u,k0_gsu_encoding},read_scratch);
    const std::array read_increments{
        SplitReadIncrement{{s(64),"sgprGlobalReadIncsA"},2},
        SplitReadIncrement{{s(65),"sgprGlobalReadIncsB"},2,BatchReadBinding{fields.stride_b0,"sgprStrideBL"}}};
    auto increments=emit_split_read_increments({packed,depth_u,k0_gsu_encoding,read_increments},
                                               read_scratch.split_and_address);
    const SplitCountRequest count_request{{k,packed,index,loop,saved},
        {depth_u,k0_gsu_encoding,"label_GSU_1","label_GSUC_TL","label_GSUC_TL_End"},count_scratch};
    auto counts=emit_split_counts(count_request.bindings,count_request.inputs,count_request.scratch,defer_full_count);
    const ReductionTraversal traversal{{counts.loop_count,loop.alias},{counts.loop_count,loop.alias},
                                       {counts.original_loop_count,saved.alias},k};
    return {std::move(coordinates),std::move(mapped),std::move(offsets),std::move(increments),
            std::move(counts),count_request,traversal,packed};
}

inline SplitPartition emit_split_partition(const RawGrid& grid,const KernelEntryBindings& entry,
                                            const RoutedFields& fields,const BatchReadScratch& read_scratch,
                                            unsigned depth_u=split_depth_u,
                                            SplitCountScratch count_scratch={
                                                s(16),v(6),v(7),s(72),s(73),s(74),v(14),v(15)},
                                            bool defer_full_count=false) {
    auto coordinates=normalize_split_y(grid,entry);
    auto mapped=map_workgroup(grid,coordinates.normalized_y,entry);
    return emit_split_partition(std::move(coordinates),std::move(mapped),entry,fields,read_scratch,
                                depth_u,count_scratch,defer_full_count);
}

}
