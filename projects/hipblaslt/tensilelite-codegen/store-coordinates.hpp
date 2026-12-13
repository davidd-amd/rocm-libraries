// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"
#include "entry.hpp"

#include <bit>

namespace tensilelite::codegen {

struct StoreCoordinateInputs {
    BatchReadBinding serial, tile_x, tile_y, stride_c, stride_d;
    std::array<unsigned,2> tile_size;
};

struct StoreCoordinateRegisters {
    std::array<Reg,2> coordinates,row_offsets;
    Reg wave,lane_scratch,tile_origin;
};

struct StoreCoordinates {
    ReferenceProgram instructions;
    std::array<Reg,2> coordinates,row_offsets;
};

inline void emit_store_tile_origins(ReferenceProgram& out,const StoreCoordinateInputs& in,
                                    const StoreCoordinateRegisters& r) {
    const auto x=r.coordinates[0],y=r.coordinates[1];
    emit_batch_read_instruction(out,"s_mul_i32",{r.tile_origin,in.tile_size[0],in.tile_x.full()},"// wgp0 * MT0");
    emit_batch_read_instruction(out,"v_add_u32",{x,r.tile_origin,x},
        "// coord 0 = (tid0/MI_m)*4 + waveG0*MIB_m + MT0*SG0");
    emit_batch_read_instruction(out,"s_mul_i32",{r.tile_origin,in.tile_size[1],in.tile_y.full()},"// wgp1 * MT1");
    emit_batch_read_instruction(out,"v_add_u32",{y,r.tile_origin,y},
        "// coord 1 = (tid0%MI_m) + waveG1*MIB_n + MT1*SG1");
}

inline StoreCoordinates emit_mfma16x16_store_coordinates(const StoreCoordinateInputs& in,
                                                        const StoreCoordinateRegisters& r) {
    const std::array vector_regs{in.serial.reg,r.coordinates[0],r.coordinates[1],
                                 r.row_offsets[0],r.row_offsets[1],r.wave,r.lane_scratch};
    for(std::size_t i=0;i<vector_regs.size();++i) {
        vector_regs[i].validate();
        if(vector_regs[i].bank!=Bank::Vector || vector_regs[i].width!=1)
            throw std::invalid_argument("store coordinate vector register shape");
        for(std::size_t j=0;j<i;++j)
            if(vector_regs[i].first==vector_regs[j].first)
                throw std::invalid_argument("store coordinate vector roles overlap");
    }
    validate_guard_scalar(r.tile_origin);
    for(const auto input:{in.tile_x,in.tile_y,in.stride_c,in.stride_d}) {
        validate_guard_scalar(input.reg);
        if(input.reg.first==r.tile_origin.first)
            throw std::invalid_argument("store tile scratch overlaps a scalar input");
    }
    constexpr unsigned wave_tile=16;
    if(in.tile_size!=std::array{wave_tile,wave_tile} && in.tile_size!=std::array{2*wave_tile,2*wave_tile})
        throw std::invalid_argument("MFMA store coordinates require a 16 by 16 or 32 by 32 tile");
    const auto waves_m=in.tile_size[0]/wave_tile;

    StoreCoordinates result{{},r.coordinates,r.row_offsets};
    auto& out=result.instructions;
    using Op=BatchReadOperand;
    const auto emit=[&](std::string_view op,std::initializer_list<Op> operands,std::string_view comment,
                        std::string before={}) {
        emit_batch_read_instruction(out,op,operands,std::string(comment),std::move(before));
    };
    const auto x=r.coordinates[0],y=r.coordinates[1],wave=r.wave,temp=r.lane_scratch;
    const auto serial=in.serial.full();
    const Op wave_extent{wave_tile,HexImmediate{}};
    const auto vx=std::to_string(x.first),vy=std::to_string(y.first);
    const auto w=std::to_string(wave.first),t=std::to_string(temp.first);
    emit("v_lshrrev_b32",{wave,6,serial},"// "+w+" = Serial / 64",
         "/* not-LocalSplitU: global write indices */\n/* computeStoreVgprs */\n");
    emit("v_lshrrev_b32",{temp,std::countr_zero(waves_m),wave},"// "+t+" = "+w+" / "+std::to_string(waves_m));
    emit("v_mul_lo_u32",{temp,wave_extent,temp},"// wave coordination offset 1");
    emit("v_and_b32",{y,63,serial},"// v"+vy+" = v["+std::string(in.serial.alias)+"] % 64");
    emit("v_lshrrev_b32",{y,4,y},"// "+vy+" = "+vy+" / 16");
    emit("v_lshlrev_b32",{y,2,y},"// thread0 * continuous_output");
    emit("v_add_lshl_u32",{y,temp,y,0},"// coordination 1 = vwB *(wave_id1 + tid1)");
    emit("v_mul_lo_u32",{r.row_offsets[0],y,in.stride_c.full()},"//  offset 1");
    emit("v_mul_lo_u32",{r.row_offsets[1],y,in.stride_d.full()},"//  offset 1");
    emit("v_and_b32",{x,waves_m-1,wave},"// v"+vx+" = v"+w+" % "+std::to_string(waves_m));
    emit("v_mul_lo_u32",{x,wave_extent,x},"// wave coordination offset 0");
    emit("v_and_b32",{temp,15,serial},"// v"+t+" = v["+std::string(in.serial.alias)+"] % 16");
    emit("v_add_lshl_u32",{x,temp,x,0},"// coordination 0 = vwA * (wave_id0 + tid0)");
    emit_store_tile_origins(out,in,r);
    out.trailer="\n/* not-LocalSplitU: global write */\n\n";
    return result;
}

}
