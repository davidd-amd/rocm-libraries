// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-schedule.hpp"

#include <bit>
#include <functional>
#include <limits>

namespace tensilelite::codegen {

struct TailTensorRegisters {
    Reg global_values,global_offset,srd,scalar_offsets,local_write,local_read,values;
    unsigned write_pitch,read_pitch,read_increment,read_padding;
    unsigned write_padding_interval=0,write_padding_bytes=0;
};

struct TailReductionRegisters {
    TailTensorRegisters a,b;
    Reg b_high_halves,loop_count,local_increments,summation_size,increment_scratch,serial;
    Reg lane_index,distance,shifted,edge_mask,shift_count;
    AccumulatorRange accumulators;
};

struct TailTensorNames {
    std::string global_base,global_values,global_offset,srd,scalar_offsets,local_write,local_read;
    std::string values_base,values_x0,values_x1;
};

struct TailReductionNames {
    TailTensorNames a,b;
    std::string b_high_base,b_high_x0,b_high_x1;
    std::string loop_count,local_increments,summation_size,serial;
    std::string begin_loop,end_loop,skip_loop,mask_done;
};

struct TailMacGeometry {
    unsigned lds_bank_bytes=8192;
    unsigned local_read_tile=32;
    unsigned b_padding_interval=256;
    bool a_first_mfma=false;
    bool single_wave=false;
};

struct TailReductionPrograms {
    ReferenceProgram guard,loads,macs;
    std::vector<ReferenceAlias> register_assignments;
    std::vector<std::string> released_load_aliases,released_mac_aliases;
    std::string cleanup;
};

inline ReferenceRegister tail_reference(const std::string& name,unsigned offset=0,bool range=false,
                                         unsigned zero_terms=0) {
    return {name,offset,true,{},range,zero_terms};
}

inline ReferenceRegister tail_mac_operand(const std::string& name,unsigned part,bool range=false,
                                           unsigned zero_terms=2) {
    return {name,0,true,part,range,zero_terms};
}

inline ReferenceProgram emit_reduction_tail_guard(const TailReductionRegisters& regs,const TailReductionNames& names) {
    ReferenceProgram p;
    p.emit("s_cmp_eq_u32",{regs.loop_count,std::int64_t(0)},
           {.comment="// numIterL == 0",.operands={ReferenceRegister{names.loop_count}}});
    p.emit("s_mov_b32",{regs.local_increments,std::int64_t(0)},
           {.comment="// repurpose to count each localRead increment",
            .operands={ReferenceRegister{names.local_increments}}});
    p.emit("s_cbranch_scc1",{names.skip_loop},{.comment="// skip to end of tail loop b/c numIter==0"});
    p.trailer="\n";
    return p;
}

inline void emit_tail_global(ReferenceProgram& p,const TailTensorRegisters& r,const TailTensorNames& n,
                             char side,std::string before) {
    before+="/* Update M0 for DTLDS */\n\n/* Tail global read "+std::string(1,side)+" */\n";
    for(unsigned i=0;i<r.global_values.width;++i) {
        const auto word=scalar_prefetch_word(i,r.global_values.width);
        const auto half=word-i/2;
        const Operand scalar=i?Operand{r.scalar_offsets.part(i-1)}:Operand{std::int64_t(0)};
        const ReferenceOperand scalar_format=i?ReferenceOperand{tail_reference(n.scalar_offsets,i-1)}
                                             :ReferenceOperand{};
        p.emit(half?"buffer_load_short_d16_hi":"buffer_load_short_d16",
               {r.global_values.part(word),r.global_offset,r.srd,scalar},
               {.before=i?"":before,.comment="// load one buffer value",
                .operands={ReferenceRegister{n.global_values,i/2,true,half},
                           tail_reference(n.global_offset),ReferenceRegister{n.srd},scalar_format},
                .instruction_modifier="offen offset:0"});
    }
}

inline void emit_tail_local_write(ReferenceProgram& p,const TailTensorRegisters& r,const TailTensorNames& n,
                                  bool side_a) {
    const BatchReadBinding local_write{r.local_write,n.local_write};
    const BatchReadBinding staging{r.global_values,n.global_values};
    for(unsigned i=0;i<r.global_values.width;++i) {
        const auto offset=scalar_lds_write_offset(i,r.write_pitch,r.write_padding_interval,r.write_padding_bytes);
        const auto before=i?"":side_a?"\n/* local write a */\n":"\n/* local write b */\n";
        emit_scalar_lds_write(p,local_write,staging,side_a?0:1,i,offset,0,before);
    }
}

inline void emit_tail_reset_offsets(ReferenceProgram& p,const TailTensorRegisters& r,const TailTensorNames& n,
                                    char side,unsigned lds_bank_bytes) {
    const auto lr=tail_reference(n.local_read);
    p.emit("v_and_b32",{r.local_read,std::int64_t(lds_bank_bytes-1),r.local_read},
           {.before="\n/* Tail: local read reset offsets "+std::string(1,side)+" */\n\n"
                    "/* localReadResetOffsets */\n/* handled internally */\n",
            .comment="// reset Red,Blk -> Red",.operands={lr,HexImmediate{},lr}});
}

inline void emit_tail_local_reads(ReferenceProgram& p,const TailReductionRegisters& r,const TailReductionNames& n,
                                  unsigned tile) {
    const auto read_comment=[tile](unsigned i) {
        return "// L -> Reg lro=0 swapByteOffset=0 ti="+std::to_string(tile)+" vIdx=0 eIdx=0 rIdx="+std::to_string(i)+
               " oIdx=0 buffer=0 iui=0 sync LDS0";
    };
    const auto a_pair=Reg{r.a.values.bank,r.a.values.first,2};
    p.emit("ds_read_b64",{a_pair,r.a.local_read},
           {.before="\n/* local read a */\n",.comment=read_comment(0),
            .operands={tail_reference(n.a.values_x0,0,true),tail_reference(n.a.local_read)},
            .instruction_modifier="offset:0"});
    for(unsigned i=0;i<4;++i) {
        const bool high=i%2;
        const auto value=high?r.b_high_halves.part(i/2):r.b.values.part(i/2);
        p.emit(high?"ds_read_u16_d16_hi":"ds_read_u16",{value,r.b.local_read},
               {.before=i?"":"\n/* local read b */\n",.comment=read_comment(i),
                .operands={tail_reference(high?n.b_high_x0:n.b.values_x0,i/2),tail_reference(n.b.local_read)},
                .instruction_modifier="offset:"+std::to_string(i*r.b.read_pitch)});
    }
}

inline void emit_tail_read_increment(ReferenceProgram& p,const TailTensorRegisters& r,
                                     const TailTensorNames& n,Reg scratch,bool side_a,
                                     unsigned padding_interval) {
    std::string before=side_a?"\n/* local read inc a */\n":"\n/* local read inc b */\n";
    if(r.read_padding)
        before+="/* Adding additional "+std::to_string(r.read_padding)+" pad since cumulative inc has reached "+
                std::to_string(padding_interval)+" */\n";
    p.emit("s_mov_b32",{scratch,std::int64_t(r.read_increment+r.read_padding)},
           {.before=std::move(before),.comment="// inc"});
    const auto lr=tail_reference(n.local_read);
    p.emit("v_add_co_u32",{r.local_read,std::string("vcc"),scratch,r.local_read},
           {.comment=std::string(side_a?"// lrA += ":"// lrB += ")+std::to_string(r.read_increment)+
                          (side_a?" (bpeDS)":" ((MT+PAD)*bpeDS)"),.operands={lr,{},{},lr}});
}

inline void emit_tail_masks(ReferenceProgram& p,const TailReductionRegisters& r,const TailReductionNames& n) {
    using Num=std::int64_t;
    const auto loop=ReferenceRegister{n.loop_count};
    p.emit("v_and_b32",{r.lane_index,Num(63),r.serial},
           {.comment="// v18 = v[vgprSerial] % 64",.operands={{},{},ReferenceRegister{n.serial}}});
    p.emit("v_lshrrev_b32",{r.lane_index,Num(4),r.lane_index},{.comment="// 18 = 18 / 16"});
    p.emit("v_lshlrev_b32",{r.lane_index,Num(2),r.lane_index},{.comment="// v18 = v18 * 4"});
    p.emit("v_cmp_ge_i32",{r.edge_mask,r.lane_index,r.loop_count},
           {.comment="// check K index >= Size L",.operands={{},{},loop}});
    const auto values=std::array{std::pair{r.a.values,std::cref(n.a.values_x0)},
                                 std::pair{r.b.values,std::cref(n.b.values_x0)}};
    for(const auto& [packed,name]:values)
        for(unsigned i=0;i<2;++i) {
            const auto value=packed.part(i);
            const auto spelling=tail_mac_operand(name.get(),i);
            p.emit("v_cndmask_b32",{value,value,Num(0),r.edge_mask},
                   {.comment="// set 0 if K_idx >= sizeL",.operands={spelling,spelling}});
        }
    p.emit("v_sub_u32",{r.distance,r.loop_count,r.lane_index},
           {.comment="// get distance between size and k index",.operands={{},loop}});
    p.emit("v_cmp_lt_i32",{r.edge_mask,r.distance,Num(4)},
           {.comment="// set partial 0 if distance less than input per thread"});
    p.emit("s_and_b32",{r.shift_count,r.summation_size,Num(7)},
           {.comment="// if summation is multiple of 8, skip masking",
            .operands={{},ReferenceRegister{n.summation_size}}});
    p.emit("s_cmp_eq_u32",{r.shift_count,Num(0)});
    p.emit("s_cbranch_scc1",{n.mask_done},{.comment="// skip mask"});
    p.emit("s_and_b32",{r.shift_count,r.loop_count,Num(3)},{.comment="// get inputs for edge thread",
                                                               .operands={{},loop}});
    p.emit("s_sub_u32",{r.shift_count,Num(4),r.shift_count},{.comment="// use shift to fill 0 for outside element"});
    p.emit("s_lshl_b32",{r.shift_count,r.shift_count,Num(4)},{.comment="// use shift to fill 0 for outside element"});
    for(const auto& [packed,name]:values) {
        const auto pair=Reg{packed.bank,packed.first,2};
        p.emit("v_lshlrev_b64",{r.shifted,r.shift_count,pair},
               {.operands={{},{},tail_mac_operand(name.get(),0,true)}});
        for(unsigned i=0;i<2;++i) {
            const auto value=packed.part(i);
            const auto spelling=tail_mac_operand(name.get(),i);
            p.emit("v_cndmask_b32",{value,value,r.shifted.part(i),r.edge_mask},
                   {.operands={spelling,spelling}});
        }
    }
    p.label(n.mask_done);
}

inline void emit_tail_mac_loop(ReferenceProgram& p,const TailReductionRegisters& r,const TailReductionNames& n,
                               TailMacGeometry geometry={}) {
    if(!std::has_single_bit(geometry.lds_bank_bytes) || !geometry.local_read_tile || !geometry.b_padding_interval)
        throw std::invalid_argument("invalid reduction tail geometry");
    using Num=std::int64_t;
    emit_tail_reset_offsets(p,r.a,n.a,'a',geometry.lds_bank_bytes);
    emit_tail_reset_offsets(p,r.b,n.b,'b',geometry.lds_bank_bytes);
    p.label(n.begin_loop,{.before="\n/* Tail: local read init pointers a */\n\n/* localReadInitPointers */\n"
                                  "\n/* Tail: local read init pointers b */\n\n/* localReadInitPointers */\n"
                                  "\n/* tail loop: macs */\n.align 16\n"});
    emit_tail_local_reads(p,r,n,geometry.local_read_tile);
    emit_tail_read_increment(p,r.a,n.a,r.increment_scratch,true,geometry.b_padding_interval);
    emit_tail_read_increment(p,r.b,n.b,r.increment_scratch,false,geometry.b_padding_interval);
    p.emit("s_waitcnt",{std::string("lgkmcnt(0)")},{.comment="// 4wait for local read"});
    emit_reduction_pack(p,{r.b.values,n.b.values_x0},{r.b_high_halves,n.b_high_x0});
    emit_tail_masks(p,r,n);
    p.emit("s_nop",{Num(1)});
    const auto pair=[](Reg source) { return Reg{source.bank,source.first,2}; };
    const BatchReadOperand a{pair(r.a.values),tail_mac_operand(n.a.values_x0,0,true,1)};
    const BatchReadOperand b{pair(r.b.values),tail_mac_operand(n.b.values_x0,0,true,1)};
    emit_reduction_dot(p,a,b,r.accumulators,
                       geometry.a_first_mfma?ReductionOperandOrder::AThenB:ReductionOperandOrder::BThenA);
    const auto loop=ReferenceRegister{n.loop_count};
    const auto consumed=ReferenceRegister{n.local_increments};
    p.emit("s_sub_i32",{r.loop_count,r.loop_count,Num(16)},
           {.before="\n/* closeLoop loopL finalLoop=1 tailLoop=1 */\n",.comment="// dec counterL (tailLoop)",
            .operands={loop,loop,HexImmediate{}}});
    p.emit("s_add_u32",{r.local_increments,r.local_increments,Num(16)},
           {.comment="// inc counterL",.operands={consumed,consumed,HexImmediate{}}});
    p.emit("s_cmp_le_i32",{r.loop_count,Num(0)},{.comment="// counterL<=0",.operands={loop,HexImmediate{}}});
    p.emit("s_cbranch_scc0",{n.begin_loop},{.comment="// restart LoopL"});
    p.label(n.end_loop);
    p.label(n.skip_loop);
}

inline void validate_reduction_tail(const TailReductionRegisters& r) {
    const auto shape=[](Reg reg,Bank bank,unsigned width) {
        reg.validate();
        if(reg.bank!=bank || reg.width!=width)
            throw std::invalid_argument("tail reduction register shape");
    };
    for(const auto& tensor:{r.a,r.b}) {
        const auto staging_words=tensor.global_values.width;
        shape(tensor.global_values,Bank::Vector,staging_words);
        scalar_prefetch_word(0,staging_words);
        scalar_lds_write_offset(staging_words-1,tensor.write_pitch,tensor.write_padding_interval,
                                tensor.write_padding_bytes);
        shape(tensor.srd,Bank::Scalar,4);
        shape(tensor.scalar_offsets,Bank::Scalar,staging_words-1);
        shape(tensor.values,Bank::Vector,4);
        for(const auto reg:{tensor.global_offset,tensor.local_write,tensor.local_read})
            shape(reg,Bank::Vector,1);
        constexpr unsigned max_lds_displacement=65535;
        if(tensor.srd.first%4 || tensor.values.first%2 ||
           tensor.read_pitch>max_lds_displacement/3 ||
           tensor.read_increment>std::numeric_limits<unsigned>::max()-tensor.read_padding)
            throw std::invalid_argument("tail buffer or LDS alignment and displacement");
    }
    shape(r.b_high_halves,Bank::Vector,4);
    shape(r.shifted,Bank::Vector,2);
    shape(r.edge_mask,Bank::Scalar,2);
    for(const auto reg:{r.serial,r.lane_index,r.distance}) shape(reg,Bank::Vector,1);
    for(const auto reg:{r.loop_count,r.local_increments,r.summation_size,r.increment_scratch,r.shift_count})
        shape(reg,Bank::Scalar,1);
    if(r.edge_mask.first%2 || r.shifted.first%2 || r.loop_count.first==r.local_increments.first)
        throw std::invalid_argument("tail mask pair alignment or counter overlap");
    if(r.accumulators.width!=4 || r.accumulators.first%4 || r.accumulators.first>kPrototypeRegisterBound-4)
        throw std::invalid_argument("tail MFMA accumulator range");
}

inline TailReductionPrograms prepare_tail_mac_stage(const TailReductionRegisters& r,const TailReductionNames& n,
                                                    TailMacGeometry geometry={}) {
    validate_reduction_tail(r);
    TailReductionPrograms programs{};
    programs.guard=emit_reduction_tail_guard(r,n);
    programs.released_load_aliases={n.a.global_base,n.a.global_values,n.b.global_base,n.b.global_values};
    for(const auto& [reg,names]:std::array{std::pair{r.a.values,std::cref(n.a)},
                                         std::pair{r.b.values,std::cref(n.b)}}) {
        programs.register_assignments.push_back({names.get().values_base,reg});
        programs.register_assignments.push_back({names.get().values_x0,ReferenceRelativeAlias{names.get().values_base,0}});
        programs.register_assignments.push_back({names.get().values_x1,ReferenceRelativeAlias{names.get().values_base,2}});
    }
    programs.register_assignments.insert(programs.register_assignments.end(),{
        {n.b_high_base,r.b_high_halves},{n.b_high_x0,ReferenceRelativeAlias{n.b_high_base,0}},
        {n.b_high_x1,ReferenceRelativeAlias{n.b_high_base,2}}});
    for(const auto& assignment:programs.register_assignments)
        programs.released_mac_aliases.push_back(assignment.name);
    emit_tail_mac_loop(programs.macs,r,n,geometry);
    return programs;
}

inline TailReductionPrograms emit_reduction_tail(const TailReductionRegisters& r,const TailReductionNames& n,
                                                  TailMacGeometry geometry={}) {
    auto programs=prepare_tail_mac_stage(r,n,geometry);
    auto& loads=programs.loads;
    emit_tail_global(loads,r.a,n.a,'A',"");
    emit_tail_global(loads,r.b,n.b,'B',"\n");
    loads.emit("s_waitcnt",{std::string("vmcnt(0)")},{.comment="// 2wait for global read"});
    if(!geometry.single_wave)
        loads.emit("s_barrier",{}, {.before="// Skip force waitcnt0\n"});
    const auto first_write=loads.formats.size();
    emit_tail_local_write(loads,r.a,n.a,true);
    if(geometry.single_wave)
        loads.formats.at(first_write).before.insert(0,"// Skip barrier: NumThreads=64\n");
    emit_tail_local_write(loads,r.b,n.b,false);
    loads.emit("s_waitcnt",{std::string("lgkmcnt(0)")},
               {.before="\n/* Recalc local read offsets */\n",.comment="// 5wait for local write"});
    if(geometry.single_wave) loads.trailer="// Skip barrier: NumThreads=64Tail loop LW->LR, sync LDS0\n";
    else loads.emit("s_barrier",{}, {.before="// Skip force waitcnt0\n",.comment="// Tail loop LW->LR, sync LDS0",
                                   .comment_column=51});
    return programs;
}

inline void render_tail_loads_and_macs(std::ostream& out,const TailReductionPrograms& programs,
                                       std::span<const ReferenceAlias> initial) {
    render_reference_program(out,programs.loads,initial);
    for(const auto& name:programs.released_load_aliases)
        out<<".set "<<name<<", UNDEF\n";
    render_reference_aliases(out,programs.register_assignments);
    auto current=programs.register_assignments;
    for(const auto& alias:initial)
        if(std::ranges::none_of(current,[&](const auto& existing){return existing.name==alias.name;}) &&
           std::ranges::find(programs.released_load_aliases,alias.name)==programs.released_load_aliases.end())
            current.push_back(alias);
    render_reference_program(out,programs.macs,current);
    for(const auto& name:programs.released_mac_aliases)
        out<<".set "<<name<<", UNDEF\n";
    out<<"\n/* Tail: add MISC Vgpr [0...6) to pool */\n"<<programs.cleanup;
}

}
