// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

#include <bit>

namespace tensilelite::codegen {

struct GroupedWaveSearch {
    static constexpr unsigned lanes=64, rows=4, row_lanes=lanes/rows, chunks=5, dimension_words=4;
    static constexpr unsigned temporary_words=5;
    Reg scratch; // Active dimension blocks followed by lane id, offset, count, prefix and temporary.
    std::array<unsigned,2> macro_tile{32,32};
    unsigned active_chunks=chunks;

    static constexpr unsigned scratch_words(unsigned active) { return active*dimension_words+temporary_words; }
};

struct GroupedWaveLabels {
    std::string_view one,loop,loads_done,has_tile;
    std::array<std::string_view,GroupedWaveSearch::chunks> last,hit,select;
};

namespace grouped_wave_detail {

using batch_detail::Writer;
using batch_detail::hex;
using batch_detail::named;
using Shape=GroupedWaveSearch;

inline constexpr std::string_view product_mask_comment="mask ArgType domain (bits 8+ are internal flags)";

inline void validate(const KernelEntryBindings& entry,const GroupedSelectionRegisters& scalar,
    const GroupedWaveSearch& wave,const GroupedWaveLabels& labels) {
    if (!wave.active_chunks || wave.active_chunks>Shape::chunks)
        throw std::invalid_argument("grouped wave chunk count exceeds scratch capacity or is zero");
    batch_detail::shape(wave.scratch,Bank::Vector,Shape::scratch_words(wave.active_chunks),Shape::dimension_words);
    batch_detail::shape(entry.serial.range,Bank::Vector,1);
    grouped_detail::disjoint(wave.scratch,std::array{entry.serial.range});
    const auto remainder=scalar.remainder;
    if (remainder.first%2) throw std::invalid_argument("grouped wave mask must start at an even SGPR");
    const auto high=s(remainder.first+1);
    high.validate();
    grouped_detail::disjoint(high,grouped_detail::live_entry(entry));
    grouped_detail::disjoint(high,std::array{scalar.walk_base,scalar.prefetched_dimensions,scalar.position,
        scalar.route,scalar.stride,scalar.walk_offset,scalar.cumulative,scalar.problem_tiles,scalar.tiles_n});
    for (auto tile:wave.macro_tile)
        if (!std::has_single_bit(tile)) throw std::invalid_argument("grouped wave tile must be a power of two");
    std::array<std::string_view,4+3*Shape::chunks> names{
        labels.one,labels.loop,labels.loads_done,labels.has_tile};
    std::copy(labels.last.begin(),labels.last.end(),names.begin()+4);
    std::copy(labels.hit.begin(),labels.hit.end(),names.begin()+4+Shape::chunks);
    std::copy(labels.select.begin(),labels.select.end(),names.begin()+4+2*Shape::chunks);
    for (auto name:names)
        if (name.empty() || std::count(names.begin(),names.end(),name)!=1)
            throw std::invalid_argument("invalid grouped wave search label");
}

struct Scratch {
    Reg vectors, mask;
    unsigned active_chunks;
    unsigned staged_words() const { return active_chunks*Shape::dimension_words; }
    Reg lane() const { return vectors.part(staged_words()); }
    Reg address() const { return vectors.part(staged_words()+1); }
    Reg tiles() const { return vectors.part(staged_words()+2); }
    Reg prefix() const { return vectors.part(staged_words()+3); }
    Reg temporary() const { return vectors.part(staged_words()+4); }
    Reg dimensions(unsigned chunk) const {
        return v(vectors.part(chunk*Shape::dimension_words).first,Shape::dimension_words);
    }
};

inline void locate_chunk_lane(Writer& w,const KernelEntryBindings& e,const GroupedSelectionRegisters& r,
    const Scratch& vg,unsigned chunk) {
    const auto addr=vg.address();
    w.op("gemm index","v_add_u32",addr,r.position,vg.lane());
    if (chunk) w.op("","v_add_u32",addr,chunk*Shape::lanes,addr);
    w.op("index < gemm count","v_cmp_gt_u32",vg.mask,e.gemm_count,addr);
}

inline void prefetch_chunks(Writer& w,const KernelEntryBindings& e,const GroupedSelectionRegisters& r,
    const Scratch& vg,const GroupedWaveLabels& l) {
    const auto addr=vg.address();
    for (unsigned chunk=0;chunk<vg.active_chunks;++chunk) {
        if (chunk) {
            w.op("","s_add_u32",r.problem_tiles,r.position,chunk*Shape::lanes);
            w.op("chunk "+std::to_string(chunk)+" past the last gemm?","s_cmp_ge_u32",r.problem_tiles,e.gemm_count);
            w.branch("s_cbranch_scc1",l.loads_done);
        }
        locate_chunk_lane(w,e,r,vg,chunk);
        // Inactive lanes read a valid address, and are masked before counting tiles.
        w.op("out-of-range lanes read gemm 0","v_cndmask_b32",addr,0,addr,vg.mask);
        w.op("gemm index * arg stride","v_mul_lo_u32",addr,addr,r.stride);
        w.op("+ offset of the first gemm","v_add_u32",addr,r.walk_offset,addr);
        w.op("chunk "+std::to_string(chunk)+": load M, N, B, K","global_load_dwordx4",vg.dimensions(chunk),addr,r.walk_base);
    }
    w.label(l.loads_done);
    w.op("","s_waitcnt",std::string_view("vmcnt(0)"));
}

inline void count_tiles(Writer& w,const KernelEntryBindings& e,const GroupedSelectionRegisters& r,
    const Scratch& vg,const std::array<unsigned,2>& macro_tile,unsigned chunk) {
    const auto dims=vg.dimensions(chunk);
    const auto ceil_tiles=[&](Reg dst,Reg rem,Reg size,unsigned tile) {
        w.op("","v_lshrrev_b32",dst,std::countr_zero(tile),size);
        w.op("","v_and_b32",rem,tile-1,size);
        w.op("","v_cmp_lt_u32",std::string_view("vcc"),0,rem);
        w.op("ceil(size / MT)","v_addc_co_u32",dst,std::string_view("vcc"),dst,0,std::string_view("vcc"));
    };
    ceil_tiles(vg.tiles(),vg.temporary(),dims.part(0),macro_tile[0]);
    ceil_tiles(vg.temporary(),vg.address(),dims.part(1),macro_tile[1]);
    const auto count=vg.tiles();
    w.op("","v_mul_lo_u32",count,count,vg.temporary());
    w.op("* batch","v_mul_lo_u32",count,count,dims.part(2));
    w.op("Restore GSU","s_and_b32",r.problem_tiles,named(e.gsu),hex(0xfff));
    w.op("* GSU","v_mul_lo_u32",count,count,r.problem_tiles);
    w.op("out-of-range lanes own no tiles","v_cndmask_b32",count,0,count,vg.mask);
}

inline void inclusive_prefix(Writer& w,const GroupedSelectionRegisters& r,const Scratch& vg) {
    const auto prefix=vg.prefix(),tmp=vg.temporary(),row_base=vg.address();
    w.comment("inclusive scan within each row of "+std::to_string(Shape::row_lanes)+" lanes");
    w.op("","v_mov_b32",prefix,vg.tiles());
    for (unsigned shift=1;shift<Shape::row_lanes;shift*=2) {
        w.op("","v_mov_b32",tmp,0);
        w.op("VALU write -> DPP read","s_nop",1);
        w.op("","v_mov_b32",tmp,prefix);
        auto& style=std::get<ReferenceInstructions>(w.assembly.sections.back()).styles.back();
        style.modifier=ReferenceDppRowShift{shift};
        w.op("","v_add_u32",prefix,prefix,tmp);
    }
    w.op("","s_nop",1);
    for (unsigned row=0;row<Shape::rows;++row)
        w.op("row "+std::to_string(row)+" total","v_readlane_b32",r.prefetched_dimensions.part(row),prefix,
            (row+1)*Shape::row_lanes-1);
    w.op("","s_nop",4);
    for (unsigned row=0;row<Shape::rows;++row) {
        const auto total=r.prefetched_dimensions.part(row);
        const auto prior=row ? r.prefetched_dimensions.part(row-1) : r.cumulative;
        w.op(row ? "tiles through row "+std::to_string(row) : "","s_add_u32",total,total,prior);
    }
    w.op("tiles before this lane's row","v_mov_b32",row_base,r.cumulative);
    for (unsigned row=0;row+1<Shape::rows;++row) {
        w.op("","v_mov_b32",tmp,r.prefetched_dimensions.part(row));
        w.op("","v_cmp_lt_u32",vg.mask,(row+1)*Shape::row_lanes-1,vg.lane());
        w.op("","v_cndmask_b32",row_base,row_base,tmp,vg.mask);
    }
    w.op("inclusive tile prefix","v_add_u32",prefix,prefix,row_base);
}

inline void check_chunks(Writer& w,const KernelEntryBindings& e,const GroupedSelectionRegisters& r,
    const GroupedWaveSearch& config,const Scratch& vg,const GroupedWaveLabels& labels) {
    const auto flat=named(e.workgroups);
    for (unsigned chunk=0;chunk<vg.active_chunks;++chunk) {
        w.comment("chunk "+std::to_string(chunk));
        locate_chunk_lane(w,e,r,vg,chunk);
        count_tiles(w,e,r,vg,config.macro_tile,chunk);
        inclusive_prefix(w,r,vg);
        w.op("wg < prefix","v_cmp_lt_u32",vg.mask,flat,vg.prefix());
        w.op("","s_or_b32",r.problem_tiles,vg.mask.part(0),vg.mask.part(1));
        w.branch("s_cbranch_scc1",labels.hit[chunk]);
        w.op("","s_mov_b32",r.cumulative,r.prefetched_dimensions.part(Shape::rows-1));
        w.op("","s_add_u32",r.problem_tiles,r.position,(chunk+1)*Shape::lanes);
        w.op("last chunk?","s_cmp_ge_u32",r.problem_tiles,e.gemm_count);
        w.branch("s_cbranch_scc1",labels.last[chunk]);
    }
}

inline void select_hits(Writer& w,const GroupedSelectionRegisters& r,const Scratch& vg,
    const GroupedWaveLabels& labels,std::string_view found) {
    const auto high=r.problem_tiles,first=r.tiles_n;
    for (unsigned chunk=0;chunk<vg.active_chunks;++chunk) {
        w.label(labels.last[chunk]);
        w.op("past the last tile of every gemm: no work","s_endpgm");
        w.label(labels.hit[chunk]);
        w.op("ff1(cmp_hi)","s_ff1_i32_b32",high,vg.mask.part(1));
        w.op("","s_add_u32",high,high,32);
        w.op("ff1(cmp_lo)","s_ff1_i32_b32",first,vg.mask.part(0));
        w.op("","s_cmp_eq_i32",first,-1);
        w.op("","s_cselect_b32",first,high,first);
        w.label(labels.select[chunk]);
        for (unsigned i=0;i<Shape::dimension_words;++i)
            w.op("","v_readlane_b32",r.prefetched_dimensions.part(i),vg.dimensions(chunk).part(i),first);
        w.op("tiles of the gemm","v_readlane_b32",r.problem_tiles,vg.tiles(),first);
        w.op("inclusive tile prefix","v_readlane_b32",r.cumulative,vg.prefix(),first);
        w.op("","s_add_u32",r.position,r.position,first);
        w.op("gemm index + 1","s_add_u32",r.position,r.position,chunk*Shape::lanes+1);
        w.op("","s_nop",4);
        w.branch("s_branch",found);
    }
}

} // namespace grouped_wave_detail

inline GroupedSelection emit_grouped_wave_selection(const KernelEntryBindings& entry,GroupedStrides strides,
    const GroupedSelectionRegisters& r,const GroupedLabels& labels,const GroupedWaveSearch& config,
    const GroupedWaveLabels& wave) {
    using namespace grouped_wave_detail;
    grouped_detail::validate_selection(entry,r,strides,labels);
    validate(entry,r,config,wave);
    const Scratch vg{config.scratch,s(r.remainder.first,2),config.active_chunks};
    Writer w;
    grouped_detail::begin_selection(w,entry,strides,r,labels,product_mask_comment);
    w.op("if gemm_count is 1?","s_cmpk_eq_u32",entry.gemm_count,1);
    w.op("one gemm: the scalar path below","s_cbranch_scc1",wave.one);
    w.block("Grouped Gemm:: wave-parallel search, "+std::to_string(Shape::lanes)+" gemms per chunk, "+
        std::to_string(vg.active_chunks)+" chunks per load");
    w.wait({});
    w.op("lane id","v_and_b32",vg.lane(),Shape::lanes-1,named(entry.serial));
    w.op("first gemm of the load","s_mov_b32",r.position,0);
    w.op("tiles before the chunk","s_mov_b32",r.cumulative,0);
    w.label(wave.loop);
    prefetch_chunks(w,entry,r,vg,wave);
    check_chunks(w,entry,r,config,vg,wave);
    w.op("","s_add_u32",r.position,r.position,Shape::lanes*vg.active_chunks);
    w.branch("s_branch",wave.loop);
    select_hits(w,r,vg,wave,labels.found);

    w.label(wave.one);
    w.block("Grouped Gemm:: prefetch 1 arg load");
    w.op("","s_mov_b32",r.position,1);
    w.op("","s_mov_b32",r.cumulative,0);
    w.op("","s_load_dwordx4",r.prefetched_dimensions,r.walk_base,r.walk_offset);
    w.block("Grouped Gemm:: noLoadLoop");
    w.label(labels.last);
    grouped_detail::emit_group_tiles(w,entry,r,r.walk_base.part(0),config.macro_tile);
    w.op("wg < tiles of every gemm?","s_cmp_lt_u32",named(entry.workgroups),r.cumulative);
    w.branch("s_cbranch_scc1",wave.has_tile);
    w.op("past the last tile of every gemm: no work","s_endpgm");
    w.label(wave.has_tile);
    return grouped_detail::finish_selection(w,entry,strides,r,labels,product_mask_comment);
}

} // namespace tensilelite::codegen
