// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-output.hpp"

namespace tensilelite::app {

namespace k1_setup_detail {
using codegen::batch_detail::hex;
using codegen::batch_detail::named;
using codegen::reduction_detail::writer;
using namespace codegen;

inline constexpr output_lanes k1_lanes{v(0),v(1),v(2),v(3)};
inline constexpr output_epilogue_registers k1_epilogue{
    {"sgprAddressScaleAlphaVec",s(48,2)},{"sgprAddressBias",s(50,2)},{"sgprBiasType",s(52)},{"sgprBiasStride",s(53)},
    {"sgpractivationAlpha",s(54)},{"sgpractivationBeta",s(55)},{"sgprActivationType",s(56)},
    {"sgprSrdScaleAlphaVec",s(28,4)},{"sgprSrdBias",s(32,4)}};

inline constexpr register_name serial{"vgprSerial",v(27)},wg_m{"sgprWorkGroup0",s(2)},wg_n{"sgprWorkGroup1",s(3)};
inline constexpr register_name stride_c{"sgprStrideC1J",s(44)};
inline constexpr output_lane_inputs lane_inputs{serial,wg_m,wg_n,stride_c,k1_store_remap.stride_d};
inline constexpr output_setup_registers setup_regs{{k1_lanes,v(4),v(5),s(8)},k1_epilogue};

inline void emit_epilogue_inputs(writer& w,bool ordinary) {
    const output_setup_labels labels=ordinary
        ? output_setup_labels{"label_Summation_End_7","label_LoadExternalEpilogueStruct_1",
            "label_LoadExternalEpilogueStructEnd_1","label_GSU_4"}
        : output_setup_labels{"label_Summation_End_OptNLL","label_LoadExternalEpilogueStruct",
            "label_LoadExternalEpilogueStructEnd","unused_split_join"};
    const output_setup_inputs inputs{lane_inputs,{"sgprKernArgAddress",s(0,2)},{"sgprArgType",s(5)},{"sgprGSU",s(46)},
        {{{"sgprSrdC",s(20,4)},{"sgprSrdD",s(16,4)}}},
        output_setup_loads(grouped_gfx950_launch,grouped_gfx950_external),labels,{},split_argument_encoding::version3};
    w.label(labels.summation_end);
    if (ordinary) {
        for (auto name:{"sgprLoopCounterL","sgprOrigLoopCounter","sgprSrdA","sgprSrdB"})
            w.assembly.sections.emplace_back(reference_alias_undef{name});
    } else w.comment("endSummation: add vgpr [0...26) to pool");
    output_setup_detail::epilogue_arguments(w,inputs,setup_regs,
        ordinary ? output_setup_entry::ordinary : output_setup_entry::optimized);
    w.block("Mapping of Acc register -> C Vgpr register");
}

// K1 uses SourceSwap=false. Within a wave, low bits select the N row;
// the four FP32 accumulators belong to consecutive M positions.
inline void emit_lane_coordinates(writer& w) {
    const auto& sides=grouped_gfx950;
    const auto& o=k1_lanes;
    const auto lane=named(serial),x=named(wg_m),y=named(wg_n);
    const auto wave=v(4),tmp=v(5);
    w.comment("computeStoreVgprs");
    w.op("4 = Serial / 64","v_lshrrev_b32",wave,std::countr_zero(sides.wavefront),lane);
    w.op("5 = 4 / 1","v_lshrrev_b32",tmp,std::countr_zero(sides.wave_group[0]),wave);
    w.op("wave coordination offset 1","v_lshlrev_b32",o.n,std::countr_zero(sides.mfma.n),tmp);
    w.op("v5 = v[vgprSerial] % 16","v_and_b32",tmp,sides.mfma.n-1,lane);
    w.op("coordination 1 = vwB *(wave_id1 + tid1)","v_add_lshl_u32",o.n,tmp,o.n,0);
    w.op(" offset 1","v_mul_lo_u32",o.c_row,o.n,named(stride_c));
    w.op(" offset 1","v_mul_lo_u32",o.d_row,o.n,named(k1_store_remap.stride_d));
    w.op("v5 = v4 % 1","v_and_b32",tmp,sides.wave_group[0]-1,wave);
    w.op("wave coordination offset 0","v_lshlrev_b32",tmp,std::countr_zero(sides.mfma.m),tmp);
    w.op("v0 = v[vgprSerial] % 64","v_and_b32",o.m,sides.wavefront-1,lane);
    w.op("0 = 0 / 16","v_lshrrev_b32",o.m,std::countr_zero(sides.mfma.m),o.m);
    w.op("thread0 * continuous_output","v_lshlrev_b32",o.m,std::countr_zero(sides.store_width),o.m);
    w.op("coordination 0 = vwA *(wave_id0 + tid0)","v_add_lshl_u32",o.m,tmp,o.m,0);
    w.op("wgp0 * MT0","s_mul_i32",s(8),sides.tile[0],x);
    w.op("coord 0 = (tid0/MI_m)*4 + waveG0*MIB_m + MT0*SG0","v_add_u32",o.m,s(8),o.m);
    w.op("wgp1 * MT1","s_mul_i32",s(8),sides.tile[1],y);
    w.op("coord 1 = (tid0%MI_m) + waveG1*MIB_n + MT1*SG1","v_add_u32",o.n,s(8),o.n);
}

inline void emit_remap_coordinates(writer& w) {
    const auto& c=grouped_gfx950;
    const auto& r=k1_store_remap;
    const auto lane=named(serial);
    const auto bpe=named({"sgprGSULog2BpeD",s(9)});
    constexpr auto vcc=std::string_view("vcc");
    const auto wave_shift=std::countr_zero(c.wavefront),matrix_n_shift=std::countr_zero(c.mfma.n);
    const auto threads_per_column=c.tile[0]/2;
    const auto wave_coord=[&](std::string_view desc) {
        w.op("5 = Serial / 64","v_lshrrev_b32",v(5),wave_shift,lane);
        w.op("4 = Serial % 64","v_and_b32",v(4),c.wavefront-1,lane);
        w.op(std::string(desc),"v_mul_lo_u32",v(13),hex(c.tile[1]),v(5));
    };
    const auto row=[&] {
        w.op("tid / nThreadPerCol","v_lshrrev_b32",v(10),hex(std::countr_zero(threads_per_column)),v(4));
        w.op("coord1 offset in MacroTile","v_add_u32",r.local_n,v(13),v(10));
    };
    w.comment("Store Remap Local Write address");
    wave_coord("coord1 offset of LDS for each Wave");
    w.op("coord1 offset of LDS for each thread","v_and_b32",v(5),hex(c.mfma.n-1),lane);
    w.op("coord1 offset in MacroTile","v_add_u32",v(5),v(13),v(5));
    w.op("lds stride = MT0 + PAD","v_mov_b32",v(11),hex(r.lds_row_stride));
    w.op("lds coord1 offset = Col-id* lds stride","v_mul_lo_u32",v(9),v(5),v(11));
    w.op("10 = 4 / 64","v_lshrrev_b32",v(10),wave_shift,v(4));
    w.op("4 = 4 % 64","v_and_b32",v(4),c.wavefront-1,v(4));
    w.op("tid / matrixInstN","v_lshrrev_b32",v(12),hex(matrix_n_shift),v(4));
    w.op("lds coord0 offset *= 4 (each thread hold 4 element)","v_lshlrev_b32",v(12),hex(std::countr_zero(c.store_width)),v(12));
    w.op("coord0 += waveCoord0 * wave M shape(blockM*MiM)","v_mad_u32_u24",v(12),c.mfma.m,v(10),v(12));
    w.op("local write C address","v_add_lshl_u32",r.lds_write,v(9),v(12),bpe);

    w.block("Store Remap Local Read address");
    wave_coord("coord1 offset of LDS for each Wave");
    row();
    w.op("lds coord1 offset = Col-id* lds stride","v_mul_lo_u32",v(9),r.local_n,v(11));
    w.op("coord0 offset of LDS for each thread","v_and_b32",v(12),hex(threads_per_column-1),v(4));
    w.op("lds coord0 offset *= gwvw (each thread hold gwvw element)","v_lshlrev_b32",v(12),hex(1),v(12));
    w.op("local read C address","v_add_lshl_u32",r.lds_read,v(9),v(12),bpe);

    w.block("Store Remap global write coord0 and coord1");
    wave_coord("coord1 offset of global memory for each Wave");
    w.op("5 = 4 / 64","v_lshrrev_b32",v(5),wave_shift,v(4));
    w.op("4 = 4 % 64","v_and_b32",v(4),c.wavefront-1,v(4));
    w.op("waveCoord1 += waveCoord0 * MiN / WaveGroupM","v_mad_u32_u24",v(13),c.mfma.n/c.wave_group[0],v(5),v(13));
    row();
    w.op("s12 = wg0*MT0","s_mul_i32",s(12),hex(c.tile[0]),named(wg_m));
    w.op("coord0 = coord0 + wg0 * MT0","v_add_co_u32",r.global_m,vcc,s(12),v(12));
    w.op("<- wg1*MT1","s_mul_i32",s(13),symbolic_integer{"MT1",c.tile[1]},named(wg_n));
    w.op("coord1 = tid1*VW + wg1*MT1","v_add_co_u32",r.global_n,vcc,s(13),r.local_n);
    w.blank();
    w.assembly.sections.emplace_back(reference_comment{"Skip barrier: NumThreads=64StoreRemap Start",reference_comment_style::line});
    w.blank();
}
} // namespace k1_setup_detail

inline codegen::kernel_assembly emit_k1_output_inputs(bool ordinary) {
    k1_setup_detail::writer w;
    k1_setup_detail::emit_epilogue_inputs(w,ordinary);
    if (!ordinary) {
        k1_setup_detail::emit_lane_coordinates(w);
        k1_setup_detail::emit_remap_coordinates(w);
    }
    return std::move(w.assembly);
}

inline codegen::kernel_assembly emit_k1_output_coordinates_after_shift() {
    k1_setup_detail::writer w;
    w.label("label_ShiftVectorComponents1_GLVW0","end shift0");
    w.block("not-LocalSplitU: global write indices");
    k1_setup_detail::emit_lane_coordinates(w);
    k1_setup_detail::emit_remap_coordinates(w);
    w.comment("not-LocalSplitU: global write");
    w.blank();
    return std::move(w.assembly);
}
} // namespace tensilelite::app
