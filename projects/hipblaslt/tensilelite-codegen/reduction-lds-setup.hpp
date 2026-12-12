// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport-read.hpp"

#include <optional>

namespace tensilelite::codegen {

struct WaveSeparatedLdsLoad {
    unsigned columns_per_load, perpendicular_loads, vector_width;
};

struct LdsTensorGeometry {
    unsigned n_stride,k_stride,wave_divisor,wave_stride,padding_block,padding,base,write_lane_divisor;
    std::optional<WaveSeparatedLdsLoad> wave_load{};
};
struct ReductionLdsGeometry {
    unsigned wavefront,matrix_n,wave_groups,element_bytes,depth_u,lsu_wave_divisor;
    std::array<unsigned,2> macro_tile;
    std::array<LdsTensorGeometry,2> tensor;
};
struct ReductionLdsRegisters {
    Reg serial, vector_scratch, scalar_scratch;
    std::array<Reg,2> read_addresses, write_addresses, free_sizes, workgroup_counts;
};
struct ReductionLdsSetup {
    ReferenceProgram instructions;
    std::array<Reg,2> read_addresses,write_addresses;
    std::array<Reg,2> global_read_tiles,global_read_unrolls;
};

inline ReductionLdsSetup emit_reduction_lds_setup(const ReductionLdsRegisters& r,
                                                 const ReductionLdsGeometry& g,
                                                 std::string pool_setup={}) {
    using Op=BatchReadOperand;
    const auto shift=[](unsigned n) {
        if(!std::has_single_bit(n))
            throw std::invalid_argument("LDS launch geometry expects powers of two");
        return std::countr_zero(n);
    };
    r.vector_scratch.validate();
    if(r.vector_scratch.width!=10 || r.vector_scratch.bank!=Bank::Vector)
        throw std::invalid_argument("LDS setup needs ten vector scratch registers");
    const std::array live{r.serial,r.read_addresses[0],r.read_addresses[1],
                         r.write_addresses[0],r.write_addresses[1],r.free_sizes[0],r.free_sizes[1],
                         r.workgroup_counts[0],r.workgroup_counts[1],r.scalar_scratch};
    const auto overlaps=[](Reg a,Reg b) {
        return a.bank==b.bank && a.first<b.first+b.width && b.first<a.first+a.width;
    };
    for(std::size_t i=0;i<live.size();++i) {
        const auto reg=live[i];
        reg.validate();
        if(reg.width!=1 || reg.bank!=(i<5?Bank::Vector:Bank::Scalar) || overlaps(r.vector_scratch,reg))
            throw std::invalid_argument("LDS setup register shape or scratch overlap");
        for(std::size_t j=0;j<i;++j)
            if(overlaps(reg,live[j]))
                throw std::invalid_argument("LDS setup live register overlap");
    }

    ReductionLdsSetup result{{},r.read_addresses,r.write_addresses,
        {r.vector_scratch.part(0),r.vector_scratch.part(2)},
        {r.vector_scratch.part(1),r.vector_scratch.part(3)}};
    auto& p=result.instructions;
    const auto emit=[&](std::string_view op,std::initializer_list<Op> values,std::string comment={},std::string before={}) {
        emit_batch_read_instruction(p,op,values,std::move(comment),std::move(before));
    };
    const auto temp=[&](unsigned index) { return r.vector_scratch.part(index); };
    const auto fmt=[](Reg reg) { std::ostringstream s; s<<reg; return s.str(); };
    const auto prefixed_comment=[](std::string_view comment) {
        return std::string(51,' ')+std::string(comment)+'\n';
    };
    const auto op=[](Reg reg,std::string alias,unsigned offset=0,bool explicit_zero=false) {
        return Op{reg,ReferenceRegister{std::move(alias),offset,explicit_zero}};
    };
    const auto number=[](unsigned value){ return std::to_string(value); };
    const auto serial=op(r.serial,"vgprSerial");
    const auto element_shift=shift(g.element_bytes);
    const auto a=std::string("A");
    const auto b=std::string("B");
    const std::array suffixes{a,b};
    const std::array read_tiles{temp(0),temp(1)};
    const std::array read_threads{temp(1),temp(2)};
    const std::array read_waves{temp(4),temp(3)};
    const std::array split_waves{temp(2),temp(0)};
    const std::array read_pads{temp(3),temp(2)};

    auto before=std::move(pool_setup)+reference_banner("Local Read Addresses")+
        "\n/* local read addresses: tile assignments a/b */\n";
    for(unsigned i=0;i<2;++i) {
        const auto& t=g.tensor[i];
        const auto tile=read_tiles[i],thread=read_threads[i],wave=read_waves[i];
        before+=i?"/* lr1J */\n":"/* lr0I */\n";
        emit("v_and_b32",{thread,g.wavefront-1,serial},
            "// 0. thread id in wave: wtid = tid % wavelength("+number(g.wavefront)+")",std::move(before));
        emit("v_and_b32",{tile,g.matrix_n-1,thread},
            "// 1. N offset: nIdx = wtid % MI_N("+number(g.matrix_n)+")");
        before.clear();
        const auto n_offset="// 1. N offset: nOffset = nIdx * nStride("+number(t.n_stride)+")";
        if(t.n_stride==1)
            before+=prefixed_comment(n_offset+" (multiplier is 1, do nothing)");
        else
            emit("v_lshlrev_b32",{tile,shift(t.n_stride),tile},n_offset);
        before+="/* Skip. 2. block offset: bnOffset = 0 when num1DBlocks = 1 */\n"+
            prefixed_comment("// 4. apply VectorWidth: bnOffset = bnOffset * vw(1) (multiplier is 1, do nothing)");
        emit("v_lshrrev_b32",{thread,shift(g.matrix_n),thread},
            "// 5. K offset: kIdx = wtid / (MIN("+number(g.matrix_n)+") * MIBB(1))",std::move(before));
        before.clear();
        emit("v_lshl_add_u32",{tile,thread,shift(t.k_stride),tile},
            "// 5. K offset: lrKOffset = kIdx * mStride("+number(t.k_stride)+
            "); 6. offset in wave: lrOffset = bnOffset + lrKOffset");
        if(g.wave_groups>1) {
            emit("v_lshrrev_b32",{wave,shift(t.wave_divisor),serial},
                "// 7. wave offset in N dimen: wtid = tid / dividedForWaveId("+number(t.wave_divisor)+")");
            emit("v_and_b32",{wave,g.wave_groups-1,wave},
                "// 7. wave offset in M dimen: wtid0 = wtid / num1DWaves("+number(g.wave_groups)+")");
            emit("v_lshl_add_u32",{tile,wave,shift(t.wave_stride),tile},
                "// 7. wave offset in M dimen: wOffset = wtid0 * W0Stride("+number(t.wave_stride)+
                "); 7. final local read offset: flrOffset = lrOffset + WOffset");
        }
    }
    for(unsigned i=0;i<2;++i) {
        const auto& t=g.tensor[i];
        const auto name=suffixes[i];
        const auto address=op(r.read_addresses[i],"vgprLocalReadAddr"+name);
        const auto wave=split_waves[i],pad=read_pads[i];
        const std::string note=i?"// LSU offset: stride = lsuStride("+number(g.depth_u)+
            ")*(MT1("+number(g.macro_tile[1])+") + PAD1(0))":"// LSU offset: stride = lsuStride("+
            number(g.depth_u)+") when umlds==True";
        emit("v_lshrrev_b32",{wave,shift(g.wavefront),serial},
            "// "+number(wave.first)+" = Serial / "+number(g.wavefront),
            "\n/* local read addresses: final offsets "+std::string(1,i?'b':'a')+" */\n");
        emit("v_lshrrev_b32",{wave,shift(g.lsu_wave_divisor),wave},"// LSU offset: Get LSU wave_id");
        emit("s_mov_b32",{r.scalar_scratch,g.depth_u*(i?g.macro_tile[1]:1)},note);
        emit("v_mul_lo_u32",{wave,r.scalar_scratch,wave},"// LSU offset: lsuoffset = wave_id*lsuStride*(MT"+
            number(i)+"+PAD)");
        emit("v_add_u32",{address,wave,read_tiles[i]},"// Final Offset: offset = (lro"+number(i)+"+lsuoffset)*bpeDS");
        emit("v_lshlrev_b32",{address,element_shift,address},"//  (multiple bpe)");
        const auto padding="// Final Offset: padding "+number(t.padding)+" per block "+number(t.padding_block);
        emit("v_lshrrev_b32",{pad,shift(t.padding_block),address},padding);
        emit("v_lshl_add_u32",{address,pad,shift(t.padding),address},padding);
    }
    const auto read_b=op(r.read_addresses[1],"vgprLocalReadAddrB",0,true);
    emit("v_add_co_u32",{read_b,Op{"vcc"},Op{g.tensor[1].base,HexImmediate{}},read_b},
        "//  += LdsOffsetB (lower)","\n/* local read addresses: declare addresses a */\n\n"
        "/* local read addresses: declare addresses b */\n");

    const auto [a_global,b_global]=result.global_read_tiles;
    const auto [a_unroll,b_unroll]=result.global_read_unrolls;
    const auto
               a_copy=temp(4),b_copy=temp(5),pad=temp(6);
    for(unsigned i=0;i<2;++i) {
        const auto& tensor=g.tensor[i];
        const auto& load=tensor.wave_load;
        const auto divisor=tensor.write_lane_divisor;
        const auto quotient=i?b_unroll:a_global, remainder=i?b_global:a_unroll;
        const auto unroll=i?b_unroll:a_unroll, copy=i?b_copy:a_copy;
        const auto axis=suffixes[i];
        before=i?std::string{}:"\n"+reference_banner("Local Write Addresses");
        before+="/* LVC"+axis+" = "+number(divisor)+" */\n/* "+fmt(unroll)+" = "+axis+
            "-unroll = serial"+(i?"/":"%")+"LVC"+axis+" */\n";
        auto dividend=serial;
        auto dividend_name=std::string("Serial");
        if(load) {
            emit("v_and_b32",{copy,g.wavefront-1,serial},
                "// "+fmt(copy)+" = v[vgprSerial] % "+number(g.wavefront),std::move(before));
            before.clear();
            dividend=Op{copy};
            dividend_name=number(copy.first);
        }
        emit("v_lshrrev_b32",{quotient,shift(divisor),dividend},
            "// "+number(quotient.first)+" = "+dividend_name+" / "+number(divisor),std::move(before));
        emit("v_and_b32",{remainder,divisor-1,dividend},
            "// "+number(remainder.first)+" = "+dividend_name+" % "+number(divisor));
        if(load) {
            const auto wave=r.scalar_scratch;
            emit("v_readfirstlane_b32",{wave,serial},"// WaveIdxWavefrontWidth");
            emit("s_lshr_b32",{wave,wave,Op{static_cast<unsigned>(shift(g.wavefront)),HexImmediate{}}},"// WaveId");
            emit("s_mul_i32",{wave,wave,load->columns_per_load*load->perpendicular_loads},
                "// Each wave loads continuous lsp("+number(load->columns_per_load)+")*nrp("+
                number(load->perpendicular_loads)+") columns");
            emit("v_add_u32",{quotient,wave,quotient},"// Add back to column index");
            if(load->vector_width!=1)
                emit("v_lshlrev_b32",{remainder,shift(load->vector_width),remainder},
                    "// "+fmt(remainder)+" = "+fmt(remainder)+" * "+number(load->vector_width),
                    i?"/* tile *= glvw */\n":"/* unroll *= glvw */\n");
        }
        emit("v_mov_b32",{copy,unroll},"// copy for GlobalSplitU");
    }
    before="/* lwaUnrollAssignmentA = "+fmt(a_copy)+" */\n/* lwaUnrollAssignmentB = "+fmt(b_copy)+" */\n\n";
    for(unsigned i=0;i<2;++i) {
        const auto& t=g.tensor[i];
        const auto address=op(r.write_addresses[i],"vgprLocalWriteAddr"+suffixes[i]);
        emit("v_mul_u32_u24",{address,Op{i?g.macro_tile[1]:g.depth_u,HexImmediate{}},i?b_copy:a_global},
            i?"// lwBL**(MTB + PAD)":"// lwAL**(DepthU_Compute + PAD)",
            std::move(before)+"/* local write addresses: first offset "+std::string(1,i?'b':'a')+" */\n");
        emit("v_add_u32",{address,i?b_global:a_copy,address},
            i?"// lwFOB = (lwBB + lwBL*(MT1J+PAD))":"// lwFOA = (lwAA + lwAL*(DepthU+PAD))");
        emit("v_lshlrev_b32",{address,element_shift,address},"//  (multiple bpe)");
        const auto padding="// padding "+number(t.padding)+" per block "+number(t.padding_block);
        emit("v_lshrrev_b32",{pad,shift(t.padding_block),address},padding);
        emit("v_lshl_add_u32",{address,pad,shift(t.padding),address},padding);
        before="\n";
        if(i)
            emit("v_add_co_u32",{address,Op{"vcc"},Op{t.base,HexImmediate{}},address},
                "// lwFOB = lw1J + lwL*MT1J + LDS_OFFSET_B="+number(t.base));
    }

    const auto quotient=temp(6),numerator=temp(7),denominator=temp(8),temp_product=temp(9);
    const auto count=[&](unsigned i) {
        return op(r.workgroup_counts[i],"sgprNumWorkGroups"+number(i));
    };
    const auto div_note="// "+fmt(quotient)+" = ceil("+fmt(numerator)+" / "+fmt(denominator)+")";
    for(unsigned i=0;i<2;++i) {
        emit("v_mov_b32",{denominator,Op{g.macro_tile[i],ReferenceConstant{"MT"+number(i)}}},
            "// set MT"+number(i)+" into sgpr");
        emit("v_mov_b32",{numerator,op(r.free_sizes[i],"sgprSizesFree",i,true)},
            "// set Free"+number(i)+" size");
        if(i) emit("v_readfirstlane_b32",{count(0),quotient},"// set back to numWorkGroup0");
        emit("v_cvt_f32_u32",{quotient,denominator},div_note);
        emit("v_rcp_iflag_f32",{quotient,quotient},div_note);
        emit("v_cvt_f32_u32",{temp_product,numerator},div_note);
        emit("v_mul_f32",{quotient,quotient,temp_product},div_note);
        emit("v_cvt_u32_f32",{quotient,quotient},div_note);
        emit("v_mul_u32_u24",{temp_product,quotient,denominator},div_note);
        emit("v_sub_u32",{temp_product,numerator,temp_product},div_note);
        emit("v_cmp_ne_u32",{Op{"vcc"},temp_product,0},div_note);
        p.emit("v_addc_co_u32",{quotient,std::string("vcc"),quotient,std::int64_t{0},std::string("vcc")},
               {.comment="// ceil"});
    }
    emit("s_nop",{0},"// 1 wait states");
    emit("v_readfirstlane_b32",{count(1),quotient},"// set back to numWorkGroup1");
    emit("s_waitcnt",{Op{"lgkmcnt(0)"}},"// wait for 60/0 bytes of kern args over preload");
    p.trailer="\n";
    return result;
}

}
