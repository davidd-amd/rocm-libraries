// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-grouped.hpp"
#include "k0-reference-assembly.hpp"
#include "../batch-transport-read.hpp"

namespace tensilelite::codegen::k0 {

inline std::vector<ReferenceAlias> batch_read_aliases() {
    auto aliases=entry_aliases();
    for(const auto& section:tile_assignments())
        aliases.insert(aliases.end(),section.aliases.begin(),section.aliases.end());
    return aliases;
}

struct BatchReadLanes {
    std::array<Reg,2> tiles,unrolls;
    std::array<unsigned,2> scalar_step;
};

inline BatchReadPrograms emit_batch_read_regions(const RoutedArguments& routed,const BatchReadScratch& scratch,
    const kernel::configuration& config,std::span<const ReferenceAlias> aliases,const BatchReadLanes& lanes) {
    const auto& fields=routed.fields;
    const auto binding=[&](std::string_view name) {
        return BatchReadBinding{resolve_reference_alias(aliases,name),name};
    };
    const auto layout=config.launch_layout;
    const auto header_bytes=layout.slots[4].offset;
    constexpr auto a_index=31u,b_index=32u;
    static_assert(app::k0_launch_argument_layout.slots[a_index].argument.name=="batchOffsetA");
    static_assert(app::k0_launch_argument_layout.slots[b_index].argument.name=="batchOffsetB");
    auto a_offset=layout.slots[a_index],b_offset=layout.slots[b_index];
    a_offset.offset-=header_bytes;
    b_offset.offset-=header_bytes;

    const BatchReadTensor a{
        "A",BatchReadOrientation::ScaleTile,{fields.a,"sgprAddressA"},{routed.local_workgroup,"sgprWorkGroup0"},
        {fields.stride_a0,"sgprStrideA0I"},{fields.stride_a1,"sgprStrideAK"},binding("sgprSrdA"),
        binding("sgprShadowLimitA"),binding("vgprGlobalReadOffsetA"),binding("sgprScalarGlobalReadOffsetA"),
        {{{{fields.k,"sgprSizeL"},{1,ReferenceConstant{"constStrideAL"}}},
          {{fields.m,"sgprSizeI"},{fields.stride_a0,ReferenceRegister{"sgprStrideA0I"}}}}},
        lanes.tiles[0],lanes.unrolls[0],a_offset,config.macro_tile[0],2,1,lanes.scalar_step[0]};
    const BatchReadTensor b{
        "B",BatchReadOrientation::ScaleReduction,{fields.b,"sgprAddressB"},binding("sgprWorkGroup1"),
        {fields.stride_b0,"sgprStrideBL"},{fields.stride_b1,"sgprStrideBK"},binding("sgprSrdB"),
        binding("sgprShadowLimitB"),binding("vgprGlobalReadOffsetB"),binding("sgprScalarGlobalReadOffsetB"),
        {{{{fields.n,"sgprSizeJ"},{1,ReferenceConstant{"constStrideB1J"}}},
          {{fields.k,"sgprSizeL"},{fields.stride_b0,ReferenceRegister{"sgprStrideBL"}}}}},
        lanes.tiles[1],lanes.unrolls[1],b_offset,config.macro_tile[1],2,1,lanes.scalar_step[1]};
    const BatchReadInputs inputs{
        {routed.record_base,"sgprKernArgAddress"},binding("sgprArgType"),binding("sgprWorkGroup2"),
        {fields.k,"sgprSizesSum"}};

    const std::array tensors{&a,&b};
    std::ostringstream headline;
    headline<<batch_read_lane_assignment_comments({a.lane_tile,b.lane_tile},{a.lane_unroll,b.lane_unroll},
                                                  inputs.batch_index.alias);
    for(const auto dimension:{"tile","unroll"})
        for(const auto* tensor:tensors)
            headline<<"/* global read addresses: "<<dimension<<" offsets "<<char(tensor->matrix.front()+'a'-'A')<<" */\n\n";
    headline<<"/* global read addresses: addresses a */\n/* max read offset = size[n] * stride[n-1] */\n";
    return codegen::emit_batch_read_regions(a,b,inputs,scratch,headline.str());
}

inline BatchReadPrograms emit_batch_read_regions(const RoutedArguments& routed,const BatchReadScratch& scratch,
                                                 const kernel::configuration& config=app::k0_configuration) {
    return emit_batch_read_regions(routed,scratch,config,batch_read_aliases(),{{v(6),v(8)},{v(7),v(9)},{8,8}});
}

}
