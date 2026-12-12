// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-tile-grid.hpp"

namespace tensilelite::codegen::k1 {

struct ReadLaneOffsets {
    ReferenceProgram instructions;
    std::array<Reg,2> tile,unroll;
};

inline ReadLaneOffsets emit_read_lane_offsets(const ReductionLdsSetup& lds,const MappedTile& mapping,Reg size_n) {
    using Op=BatchReadOperand;
    ReadLaneOffsets result{{},{v(12,2),v(14)},{v(15),v(16)}};
    auto& out=result.instructions;
    auto before="\n"+batch_read_lane_assignment_comments(lds.global_read_tiles,lds.global_read_unrolls,"sgprWorkGroup2");
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,std::string note,std::string prefix={}) {
        emit_batch_read_instruction(out,opcode,operands,std::move(note),std::move(prefix));
    };
    const auto tile_a=result.tile[0].part(0),tile_b=result.tile[1];
    const auto load_a=*app::k1_lds_geometry.tensor[0].wave_load;
    const auto load_b=*app::k1_lds_geometry.tensor[1].wave_load;
    emit("v_mov_b32",{tile_a,lds.global_read_tiles[0]},"// groA0I_0",
         std::move(before)+"/* global read addresses: tile offsets a */\n");
    emit("v_add_co_u32",{result.tile[0].part(1),Op{"vcc"},load_a.columns_per_load,tile_a},"// groA0I_1 += LSPA");
    emit("v_mov_b32",{tile_b,lds.global_read_tiles[1]},"// groB1J_0","\n/* global read addresses: tile offsets b */\n");
    emit("v_mov_b32",{result.unroll[0],lds.global_read_unrolls[0]},"// groAL_0","\n/* global read addresses: unroll offsets a */\n");
    emit("v_mov_b32",{result.unroll[1],lds.global_read_unrolls[1]},"// groBL_0","\n/* global read addresses: unroll offsets b */\n");

    const auto edge=s(16),edge_vector=v(17);
    const auto margin=std::to_string(load_b.vector_width);
    emit("s_mul_i32",{edge,BatchReadBinding{mapping.y,"sgprWorkGroup1"}.full(),app::k1_configuration.macro_tile[1]},
         "// WorkGroup[01] * MT","\n/* global read addresses: shift b */\n");
    emit("s_sub_u32",{edge,BatchReadBinding{size_n,"sgprSizeJ"}.full(),edge},"// edge = Size1J - WG*MT");
    emit("s_sub_u32",{edge,edge,load_b.vector_width},"// edge -= margin("+margin+")");
    emit("v_mov_b32",{edge_vector,edge},"// edge vgpr = Size1J- WG*MT - margin("+margin+")");
    emit("v_min_i32",{tile_b,edge_vector,tile_b},"// offset = (offset < edge) ? offset(v14) : edge(v17)");
    return result;
}

struct ReadAddressSetup {
    ReferenceProgram lane_offsets;
    std::array<ReferenceProgram,2> descriptor_start,split_offsets,descriptor_finish;
    ReferenceProgram final_offsets;
    std::array<Reg,2> descriptors,vector_offsets;
};

inline ReadAddressSetup make_read_address_setup(const KernelEntryBindings& entry,const TileGridSetup& grid,
                                                const ReductionLdsSetup& lds,const RoutedArguments& arguments) {
    const auto& fields=arguments.fields;
    auto lanes=emit_read_lane_offsets(lds,grid.tile,fields.n);
    constexpr auto geometry=app::k1_lds_geometry;
    const BatchReadTensor a{
        "A",BatchReadOrientation::ScaleTile,{fields.a,"sgprAddressA"},{grid.tile.x,"sgprWorkGroup0"},
        {fields.stride_a0,"sgprStrideA0I"},{fields.stride_a1,"sgprStrideAK"},{s(48,4),"sgprSrdA"},
        {s(56,2),"sgprShadowLimitA"},{entry_aliases.global_read_a,"vgprGlobalReadOffsetA"},std::nullopt,
        {{{{fields.k,"sgprSizeL"},{1,ReferenceConstant{"constStrideAL"}}},
          {{fields.m,"sgprSizeI"},{fields.stride_a0,ReferenceRegister{"sgprStrideA0I"}}}}},
        lanes.tile[0],lanes.unroll[0],std::nullopt,geometry.macro_tile[0],geometry.element_bytes,
        geometry.tensor[0].wave_load->vector_width,0};
    const BatchReadTensor b{
        "B",BatchReadOrientation::ScaleReduction,{fields.b,"sgprAddressB"},{grid.tile.y,"sgprWorkGroup1"},
        {fields.stride_b0,"sgprStrideBL"},{fields.stride_b1,"sgprStrideBK"},{s(52,4),"sgprSrdB"},
        {s(58,2),"sgprShadowLimitB"},{entry_aliases.global_read_b,"vgprGlobalReadOffsetB"},std::nullopt,
        {{{{fields.n,"sgprSizeJ"},{1,ReferenceConstant{"constStrideB1J"}}},
          {{fields.k,"sgprSizeL"},{fields.stride_b0,ReferenceRegister{"sgprStrideBL"}}}}},
        lanes.tile[1],lanes.unroll[1],std::nullopt,geometry.macro_tile[1],geometry.element_bytes,
        geometry.tensor[1].wave_load->vector_width,0};
    const BatchReadInputs inputs{
        {entry.kernarg,"sgprKernArgAddress"},{entry.argument_type,"sgprArgType"},
        {grid.tile.batch,"sgprWorkGroup2"},{fields.k,"sgprSizesSum"}};
    constexpr BatchReadScratch scratch{s(16,2),s(18,2),s(20),v(28)};
    const SplitReadInputs split{{entry.split_config,"sgprGSU"},
        {s(grid.split.split_index.first,2),"sgprGSUSumIdx"},inputs.effective_k,
        {s(12),"sgprLoopCounterL"},geometry.depth_u,k0_gsu_encoding};
    constexpr SplitReadRegisters split_registers{scratch.split_and_address,v(28),v(29)};

    ReadAddressSetup result{std::move(lanes.instructions),{},{},{},{},
                            {a.descriptor.reg,b.descriptor.reg},{a.vector_offset.reg,b.vector_offset.reg}};
    constexpr std::string_view separator="/* ============================================================= */\n";
    const std::array tensors{&a,&b};
    for(unsigned i=0;i<tensors.size();++i) {
        const auto& tensor=*tensors[i];
        emit_batch_read_begin(result.descriptor_start[i],tensor,scratch,
            "\n/* global read addresses: addresses "+std::string(1,'a'+i)+" */\n/* max read offset = size[n] * stride[n-1] */\n");
        result.split_offsets[i]=emit_split_read_offset(split,split_registers,i?"label_GSUC_B":"label_GSUC_A");
        emit_batch_read_finish(result.descriptor_finish[i],tensor,inputs,scratch);
        emit_batch_read_offsets(result.final_offsets,tensor,scratch,i?std::string(separator):std::string{});
    }
    result.final_offsets.trailer=separator;
    return result;
}

inline void write_read_address_setup(std::ostream& out,const ReadAddressSetup& setup,const TileGridSetup& grid) {
    render_reference_program(out,setup.lane_offsets,grid.aliases);
    for(unsigned i=0;i<setup.descriptors.size();++i) {
        render_reference_program(out,setup.descriptor_start[i],grid.aliases);
        render_reference_program(out,setup.split_offsets[i],grid.aliases);
        render_reference_program(out,setup.descriptor_finish[i],grid.aliases);
    }
    render_reference_program(out,setup.final_offsets,grid.aliases);
}

}
