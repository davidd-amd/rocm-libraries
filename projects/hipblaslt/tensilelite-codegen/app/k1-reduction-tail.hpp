// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-reduction-tail.hpp"
#include "../reduction-no-load.hpp"
#include "../split-counts.hpp"
#include "../stagger-tail.hpp"

namespace tensilelite::codegen::k1 {

inline constexpr TailReductionRegisters reduction_tail_registers(AccumulatorRange accumulators) {
    return {{v(6,4),v(0),s(48,4),s(66,3),v(3),v(26),v(6,4),544,0,32,0},
            {v(10,4),v(2),s(52,4),s(69,3),v(4),v(5),v(10,4),0,32,512,128},
            v(14,4),s(12),s(13),s(27),s(8),v(27),v(18),v(19),v(20,2),s(28,2),s(30),accumulators};
}

inline constexpr BatchReadBinding reduction_tail_gsu{s(46),"sgprGSU"};
inline constexpr BatchReadBinding reduction_tail_split{s(6,2),"sgprGSUSumIdx"};
inline constexpr std::string_view reduction_tail_k_name="sgprSizesSum";

inline ReferenceProgram emit_reduction_tail_count(const TailReductionRegisters& r,const TailReductionNames& n) {
    const SplitCountBindings bindings{{r.summation_size,reduction_tail_k_name},reduction_tail_gsu,
                                       reduction_tail_split,{r.loop_count,n.loop_count},
                                       {r.local_increments,n.local_increments}};
    return emit_split_counts(bindings,{32,k0_gsu_encoding,"label_GSU_1","label_GSUC_TL","label_GSUC_TL_End"},
                             {s(16),v(6),v(7),s(66),s(67),s(68),v(14),v(15)}).tail_count;
}

inline ReductionTailTransition emit_reduction_tail_preparation(const TailReductionRegisters& r,
                                                               const TailReductionNames& n) {
    const std::array local_write{BatchReadBinding{r.a.local_write,n.a.local_write},
                                 BatchReadBinding{r.b.local_write,n.b.local_write}};
    const std::array staging{BatchReadBinding{r.a.global_values,n.a.global_values},
                             BatchReadBinding{r.b.global_values,n.b.global_values}};
    return emit_tail_staging_reset({},local_write,staging,0xf00fff);
}

inline std::array<VectorPrefetchTensor,2> reduction_tail_transfers(const TailReductionRegisters& r,
                                                                   const TailReductionNames& n) {
    return {{{{r.a.global_values,n.a.global_values},{v(r.a.global_offset.first,2),n.a.global_offset},
              {r.a.srd,n.a.srd},{r.a.local_write,n.a.local_write},2,r.a.write_pitch},
             {{r.b.global_values,n.b.global_values},{r.b.global_offset,n.b.global_offset},
              {r.b.srd,n.b.srd},{r.b.local_write,n.b.local_write},4,r.b.write_pitch}}};
}

inline TailReductionPrograms emit_reduction_tail_suffix(const TailReductionRegisters& r,const TailReductionNames& n,
                                                        TailMacGeometry geometry={4096,16,128,true}) {
    auto result=prepare_tail_mac_stage(r,n,geometry);
    auto& loads=result.loads;
    loads.label("label_TailGlobalLoadEnd",{.before="/* global read for tail done */\n"});
    loads.emit("s_waitcnt",{std::string("vmcnt(0)")},{.comment="// 2wait for global read"});
    const auto first_write=loads.formats.size();
    emit_vector_lds_writes(loads,reduction_tail_transfers(r,n));
    loads.formats.at(first_write).before.insert(0,"// Skip barrier: NumThreads=64\n");
    loads.emit("s_waitcnt",{std::string("lgkmcnt(0)")},{
        .before="\n/* Recalc local read offsets */\n",.comment="// 5wait for local write"});
    loads.trailer="// Skip barrier: NumThreads=64Tail loop LW->LR, sync LDS0\n";
    result.cleanup="\n/* Tail: add LocalReadAddrA Vgpr ["+std::to_string(r.a.local_read.first)+"..."+
                   std::to_string(r.a.local_read.first+r.a.local_read.width)+") to pool */\n";
    return result;
}

struct TailReloadInputs {
    BatchReadBinding tile_m, size_m, size_k;
};

inline void emit_tail_reload_a(ReferenceProgram& p,const VectorPrefetchTensor& a,const TailReloadInputs& in) {
    using Op=BatchReadOperand;
    const auto emit=[&](std::string_view opcode,std::initializer_list<Op> operands,
                        std::string comment={},std::string before={}) {
        emit_batch_read_instruction(p,opcode,operands,std::move(comment),std::move(before));
    };
    const auto mark=[&](const std::string& label,std::string before={}) {
        p.label(label,{.before=std::move(before)});
    };
    constexpr unsigned macro_tile_m=16,depth_u=32,element_bytes=2,vector_elements=4;
    constexpr auto subtile=s(8),partial=s(28),valid_count=s(30),valid_bytes=s(32),visited=s(34);
    constexpr auto mask=s(40,2),end_mask=s(56,2),start=v(14),stop=v(15);
    constexpr auto remaining="// Calculate the remaining dimension along I/J direction.";
    emit("s_mul_i32",{subtile,in.tile_m.full(),macro_tile_m},remaining,
         "\n/* find the last element location for a */\n// Calculate SizeI % MacroTile0\n");
    emit("s_sub_u32",{subtile,in.size_m.full(),subtile},remaining);
    emit("s_mul_i32",{subtile,subtile,element_bytes},"// In bytes");
    emit("s_and_b32",{valid_count,in.size_k.full(),depth_u-1},
         "// Calculate the remaining dimension along L direction.");
    emit("s_lshr_b32",{end_mask.part(0),valid_count,{std::countr_zero(depth_u),HexImmediate{}}},
         "// Divided by lsc(32)");
    emit("s_mul_hi_u32",{partial,subtile,valid_count},"// Calculate total number of valid elements.");
    emit("s_mul_i32",{valid_bytes,subtile,valid_count},"// Calculate total number of valid elements.");
    emit("s_cmp_gt_u32",{partial,0});
    emit("s_cmov_b32",{valid_bytes,{0xffffffff,HexImmediate{}}},
         "// If valid elements > max(U32), set the value to max");
    emit("s_sub_u32",{valid_count,in.size_m.full(),1},"// sLoadTileIdx starts from 0");
    emit("s_lshr_b32",{visited,valid_count,std::countr_zero(macro_tile_m)},"// s34 = s30 / 16",
         "// Calculate SizeI - 1 % MacroTile0\n");
    emit("s_and_b32",{visited,macro_tile_m-1,valid_count},"// s34 = s30 % 16");
    emit("s_lshr_b32",{subtile,visited,std::countr_zero(macro_tile_m)},"// s8 = s34 / 16",
         "// Calculate 34 % (nlp * lsp)\n");
    emit("s_and_b32",{subtile,macro_tile_m-1,visited},"// s8 = s34 % 16");
    emit("s_lshr_b32",{subtile,subtile,{3,HexImmediate{}}},"// Divide lsp to get the load tile index");
    emit("s_mul_i32",{subtile,subtile,1},"// Multiply nlc");
    emit("s_add_i32",{subtile,subtile,end_mask.part(0)});
    emit("s_and_b32",{valid_count,depth_u-1,{in.size_k.reg,ReferenceRegister{"sgprSizesSum",0,true}}},
         "// s30 = s[sgprSizesSum+0] % 32");
    emit("s_and_b32",{valid_count,valid_count,vector_elements-1},
         "// sLoadNum = (SizesSum+0 mod DU) & glvw");
    emit("s_and_b32",{partial,valid_count,{1,HexImmediate{}}});
    emit("s_mov_b32",{visited,0},"// Set loop count = 0","\n/* find the last element location for b */\n");

    mark("label_LoadA","\n/* load single element for A */\n");
    emit("s_cmp_eq_u32",{partial,0},"// Valid loading size per thread is multiples of 4 bytes");
    emit("s_cbranch_scc1",{Op{"label_MergeA"}},"// Skip loading A");
    emit("s_cmp_eq_u32",{subtile,1});
    emit("s_cbranch_scc1",{Op{"label_LOAD_A1"}});
    for(unsigned tile=0;tile<2;++tile) {
        const auto group="label_LOAD_A"+std::to_string(tile);
        mark(group);
        for(unsigned word=0;word<2;++word) {
            const auto component=word*2;
            mark(group+"_K"+std::to_string(component+1));
            emit("s_cmp_ge_u32",{valid_count,component+1});
            emit("s_cbranch_scc0",{Op{"label_MergeA"}});
            const auto offset=a.vector_offsets.word(tile), descriptor=a.descriptor.full();
            p.emit("buffer_load_short_d16",{v(start.first+word),offset.value,descriptor.value,std::int64_t{0}},{
                .before="/* g2l="+std::to_string(tile*2)+", load component "+std::to_string(component)+" */\n",
                .comment="// load one buffer value",.operands={{},offset.display,descriptor.display},
                .instruction_modifier="offen offset:"+std::to_string(component*element_bytes)});
        }
        emit("s_branch",{Op{"label_MergeA"}});
    }

    mark("label_MergeA","\n/* merge single element for A */\n");
    emit("s_cmp_eq_u32",{partial,0},"// Valid loading size per thread is multiples of 4 bytes");
    emit("s_cbranch_scc1",{Op{"label_CheckOtherLoadA"}},"// Skip mergeing A");
    emit("s_cmp_eq_u32",{subtile,1});
    emit("s_cbranch_scc1",{Op{"label_MERGE_A1"}});
    for(unsigned tile=0;tile<2;++tile) {
        const auto group="label_MERGE_A"+std::to_string(tile);
        mark(group);
        for(unsigned word=0;word<2;++word) {
            mark(group+"_K"+std::to_string(word*2+1));
            emit("s_cmp_ge_u32",{valid_count,word*2+1});
            emit("s_cbranch_scc0",{Op{"label_CheckOtherLoadA"}});
            emit("s_waitcnt",{Op{"vmcnt(0)"}});
            const Op reg{v(a.staging.reg.first+tile*2+word),
                         ReferenceRegister{std::string(a.staging.alias),tile*2,true,word}};
            emit("v_or_b32",{reg,reg,v(start.first+word)},"// HasEccHalf: pack");
        }
        emit("s_branch",{Op{"label_CheckOtherLoadA"}});
    }

    mark("label_CheckOtherLoadA","\n/* reload loop for a: check if there's other load range need to be reloaded */\n");
    emit("s_cmp_eq_u32",{partial,0},"// Noneed to load single element fo A?");
    emit("s_cbranch_scc1",{Op{"label_TailGlobalLoadEnd"}});
    emit("s_add_u32",{visited,visited,1});
    emit("s_cmp_eq_u32",{visited,2},"// Have reloaded all subtiles?");
    emit("s_cbranch_scc1",{Op{"label_TailGlobalLoadEnd"}});
    emit("s_sub_i32",{subtile,subtile,1},"// Check the upper subtile");
    emit("s_cmp_lt_i32",{subtile,0});
    emit("s_cselect_b32",{mask.part(0),2,0},"// Back to the last subtile");
    emit("s_add_i32",{subtile,subtile,mask.part(0)},
         "// If currently reload the first subtile,                                   check the last subtile next.");
    emit("s_cmp_eq_u32",{subtile,1});
    emit("s_cbranch_scc1",{Op{"label_A1"}});
    mark("label_A0");
    emit("v_mov_b32",{start,a.vector_offsets.word(0)});
    emit("s_branch",{Op{"label_CheckAddrA"}});
    mark("label_A1");
    emit("v_mov_b32",{start,a.vector_offsets.word(1)});
    mark("label_CheckAddrA");
    constexpr unsigned prepad=vector_elements*element_bytes;
    emit("v_sub_u32",{start,start,prepad},"// sub prepad");
    emit("v_add_u32",{stop,start,prepad-1},"// Calculate load range per thread");
    emit("v_cmp_lt_i32",{mask,start,valid_bytes},"// If loading start address < total valid bytes?");
    emit("v_cmp_ge_i32",{end_mask,stop,valid_bytes},"// If loading end address >= total valid bytes?");
    emit("s_and_b32",{mask.part(0),mask.part(0),end_mask.part(0)},"// Find threads which access the last element");
    emit("s_and_b32",{mask.part(1),mask.part(1),end_mask.part(1)},"// Find thread that access the last element");
    emit("s_add_u32",{mask.part(0),mask.part(0),mask.part(1)},"// Find thread that access the last element");
    emit("s_cmp_lg_u32",{mask.part(0),0},"// Have threads access the last element?");
    emit("s_cbranch_scc1",{Op{"label_LoadA"}},"// Reload A");

    mark("label_CheckOtherLoadB","\n/* reload loop for b: check if there's other load range need to be reloaded */\n");
}

inline TailReductionPrograms emit_reduction_tail(const TailReductionRegisters& r,const TailReductionNames& n,
                                                 const TailReloadInputs& in,
                                                 TailMacGeometry geometry={4096,16,128,true}) {
    auto result=emit_reduction_tail_suffix(r,n,geometry);
    ReferenceProgram loads;
    const auto transfers=reduction_tail_transfers(r,n);
    emit_vector_prefetch_loads(loads,transfers,{
        "/* Update M0 for DTLDS */\n\n/* Tail global read A */\n",
        "\n/* Update M0 for DTLDS */\n\n/* Tail global read B */\n"});
    std::string released="\n/* release sgprs that will not be used */\n";
    for(const auto alias:{"sgprWGM","sgprAddressA","sgprAddressB","sgprStridesA","sgprStridesB",
                         "sgprStaggerUIter","sgprShadowLimitA","sgprShadowLimitB","sgprWrapUA","sgprWrapUB",
                         "sgprGlobalReadIncsA","sgprGlobalReadIncsB"})
        released+=".set "+std::string(alias)+", UNDEF\n";
    const auto reload_begin=loads.formats.size();
    emit_tail_reload_a(loads,transfers[0],in);
    loads.formats.at(reload_begin).before.insert(0,released);
    result.loads.formats.front().before.insert(0,"\n");
    loads.instructions.append(result.loads.instructions);
    loads.formats.insert(loads.formats.end(),std::make_move_iterator(result.loads.formats.begin()),
                         std::make_move_iterator(result.loads.formats.end()));
    loads.trailer=std::move(result.loads.trailer);
    result.loads=std::move(loads);
    return result;
}

inline std::array<StaggerReadBindings,2> reduction_tail_stagger_bindings(const TailReductionRegisters& r) {
    return {
        StaggerReadBindings{{r.a.srd,"sgprSrdA"},{s(56,2),"sgprShadowLimitA"},{s(60,2),"sgprWrapUA"},
                            {s(64),"sgprGlobalReadIncsA"}},
        StaggerReadBindings{{r.b.srd,"sgprSrdB"},{s(58,2),"sgprShadowLimitB"},{s(62,2),"sgprWrapUB"},
                            {s(65),"sgprGlobalReadIncsB"}}};

}

inline constexpr BatchReadBinding reduction_tail_stagger_iteration{s(47),"sgprStaggerUIter"};

inline ReferenceProgram emit_tail_stagger_removal(const std::array<StaggerReadBindings,2>& reads,
                                                  BatchReadBinding iteration) {
    const std::array tensors{
        StaggerTailTensor{'A',reads[0],"label_Negative_2","label_MultiplyDone_3"},
        StaggerTailTensor{'B',reads[1],"label_Negative_4","label_MultiplyDone_5"}};
    return emit_stagger_tail_removal(tensors,{iteration,s(66,2),3});
}

inline std::vector<ReferenceAlias> tail_aliases(const TailReductionRegisters& r,const TailReductionNames& n,
                                          const std::array<StaggerReadBindings,2>& stagger) {
    std::vector<ReferenceAlias> result {{n.a.global_base,r.a.global_values},{n.a.global_values,r.a.global_values},
            {n.b.global_base,r.b.global_values},{n.b.global_values,r.b.global_values},
            {n.a.global_offset,v(r.a.global_offset.first,2)},{n.b.global_offset,r.b.global_offset},
            {n.a.srd,r.a.srd},{n.b.srd,r.b.srd},
            {n.a.local_write,r.a.local_write},{n.b.local_write,r.b.local_write},
            {n.a.local_read,r.a.local_read},{n.b.local_read,r.b.local_read},
            {n.loop_count,r.loop_count},{n.local_increments,r.local_increments},
            {n.summation_size,r.summation_size},{n.serial,r.serial},
            {"sgprSizesSum",r.summation_size},{"sgprWorkGroup0",s(2)},{"sgprSizeI",s(24)},
            {std::string(reduction_tail_gsu.alias),reduction_tail_gsu.reg},
            {std::string(reduction_tail_split.alias),reduction_tail_split.reg},
            {"BufferLimit",std::int64_t(0xffffffff),true},
            {std::string(reduction_tail_stagger_iteration.alias),reduction_tail_stagger_iteration.reg}};
    for(const auto& read:stagger)
        for(const auto entry:{read.shadow_limit,read.wrap,read.increment})
            result.push_back({std::string(entry.alias),entry.reg});
    return result;
}

inline void write_reduction_tail(std::ostream& out,AccumulatorRange accumulators) {
    const auto registers=reduction_tail_registers(accumulators);
    const auto names=k0::reduction_tail_names();
    const auto bindings=reduction_tail_stagger_bindings(registers);
    const TailReloadInputs reload{
        {s(2),"sgprWorkGroup0"},{s(24),"sgprSizeI"},{registers.summation_size,names.summation_size}};
    auto aliases=tail_aliases(registers,names,bindings);
    const auto tail=emit_reduction_tail(registers,names,reload);
    render_reduction_tail_transition(out,emit_reduction_tail_preparation(registers,names),aliases);
    render_reference_program(out,emit_reduction_tail_count(registers,names),aliases);
    render_reference_program(out,tail.guard,aliases);
    render_reference_program(out,emit_tail_stagger_removal(bindings,reduction_tail_stagger_iteration),aliases);
    render_tail_loads_and_macs(out,tail,aliases);
}

}
