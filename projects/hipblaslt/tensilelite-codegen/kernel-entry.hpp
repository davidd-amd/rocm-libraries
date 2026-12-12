// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reference-assembly.hpp"

namespace tensilelite::codegen {

struct KernelEntryLabels {
    std::string ordinary_inline, ordinary_grouped, ordinary_end;
    std::string preload_start, preload_inline, preload_grouped, preload_end;
    std::string join, route_inline, multi_gemm, stop, continue_after_stop;
};

struct KernelEntryAliases {
    std::string kernarg{},wgm{},workgroups{},stagger{},gsu{},argument_type{},serial{},size_n{};
};

struct KernelEntryInputs {
    std::array<unsigned,4> header_offsets;
    unsigned header_bytes, payload_bytes, preload_length, preload_offset, alternate_offset, preload_label_offset, lds_bytes;
    KernelEntryLabels labels;
    KernelEntryAliases aliases{};
    std::string ordinary_pool_setup{};
    bool use_store_priority=true;
};

struct KernelEntryRegisters {
    Reg kernarg, preloaded_words, incoming_workgroups;
    Reg gemm_count, packed, wgm, num_workgroups, decoded_type, payload;
    Reg workgroups, stagger, gsu, argument_type, serial, size_n;
};

struct KernelEntryBindings {
    Reg kernarg, gemm_count, packed, wgm, num_workgroups, decoded_type, workgroups, argument_type, split_config;
};

struct KernelEntryRoutes {
    unsigned inline_form, pointer_array_form;
    std::string grouped, ordinary;
};

struct KernelEntry {
    ReferenceProgram ordinary, preload, common, ordinary_dispatch, grouped_early_stop;
    KernelEntryBindings bindings;
    KernelEntryRoutes routes;
};

inline void validate_kernel_entry(const KernelEntryInputs& in,const KernelEntryRegisters& r) {
    const auto shape=[](Reg reg,Bank bank,unsigned width){
        reg.validate();
        if(reg.bank!=bank || reg.width!=width)
            throw std::invalid_argument("kernel entry register shape");
    };
    shape(r.kernarg,Bank::Scalar,2);
    shape(r.preloaded_words,Bank::Scalar,in.preload_length);
    shape(r.incoming_workgroups,Bank::Scalar,3);
    shape(r.workgroups,Bank::Scalar,3);
    shape(r.serial,Bank::Vector,1);
    for(const auto reg:{r.gemm_count,r.packed,r.wgm,r.num_workgroups,r.decoded_type,
                        r.stagger,r.gsu,r.argument_type,r.size_n})
        shape(reg,Bank::Scalar,1);
    if(in.header_offsets!=std::array<unsigned,4>{0,4,8,12} || in.header_bytes!=16 ||
       in.preload_offset || in.preload_length<6 || in.payload_bytes%4 || r.kernarg.first%2 ||
       in.payload_bytes/4<in.preload_length-4 || (r.preloaded_words.first+4)%2)
        throw std::invalid_argument("kernel entry requires contiguous dword preloads and a four-word header");
    if(r.wgm.first==r.preloaded_words.part(3).first)
        throw std::invalid_argument("preloaded WGM clobbers the workgroup count");
    shape(r.payload,Bank::Scalar,in.payload_bytes/4);
    if(r.size_n.first<r.payload.first || r.size_n.first>=r.payload.first+r.payload.width)
        throw std::invalid_argument("kernel entry N must be in the payload");
    const auto disjoint=[](std::initializer_list<Reg> regs){
        for(auto a=regs.begin();a!=regs.end();++a)
            for(auto b=a+1;b!=regs.end();++b)
                if(a->first<b->first+b->width && b->first<a->first+a->width)
                    throw std::invalid_argument("kernel entry register lifetime overlap");
    };
    disjoint({r.kernarg,r.preloaded_words,r.incoming_workgroups,r.gemm_count,r.packed,r.decoded_type,r.payload});
    disjoint({r.kernarg,r.wgm,r.num_workgroups,r.gemm_count,r.packed,r.decoded_type,r.payload,r.incoming_workgroups});
    disjoint({r.kernarg,r.workgroups,r.incoming_workgroups,r.wgm,r.num_workgroups,r.gemm_count,r.packed,
              r.decoded_type,r.payload,r.stagger,r.gsu,r.argument_type});
}

inline ReferenceOperand entry_alias(const std::string& name,unsigned offset=0,bool explicit_zero=false) {
    if(name.empty()) return {};
    return ReferenceRegister{name,offset,explicit_zero};
}

inline void emit_entry_load(ReferenceProgram& out,Reg destination,Reg kernarg,unsigned offset,
                            ReferenceOperand destination_alias,ReferenceOperand kernarg_alias,
                            std::string prefix={},bool annotate_offset=false) {
    const auto opcode=destination.width==1?"s_load_dword":"s_load_dwordx"+std::to_string(destination.width);
    out.emit(opcode,{destination,kernarg,std::int64_t(offset)},
             {.before=std::move(prefix),.comment=annotate_offset?"// "+std::to_string(offset):"",
              .operands={std::move(destination_alias),std::move(kernarg_alias)}});
}

inline void emit_entry_payload(ReferenceProgram& out,Reg payload,Reg kernarg,unsigned first,
                               const ReferenceOperand& kernarg_alias) {
    std::string prefix="\n/* Load Kernel Args */\n";
    for(unsigned word=first;word<payload.width;) {
        unsigned count=16;
        while(count>payload.width-word || (payload.first+word)%std::min(count,4u))
            count/=2;
        emit_entry_load(out,{Bank::Scalar,payload.first+word,count},kernarg,word*4,{},kernarg_alias,prefix,true);
        prefix.clear();
        word+=count;
    }
}

// The ordinary gfx950 scalar prologue uses four-byte SOP instructions and eight-byte SMEM loads.
inline unsigned ordinary_entry_bytes(const ReferenceProgram& program) {
    unsigned bytes=0;
    for(const auto& node:program.instructions.nodes()) {
        const auto* instruction=std::get_if<Instruction>(&node);
        if(!instruction) continue;
        const auto& op=instruction->opcode;
        if(op.starts_with("s_load_dword")) {
            bytes+=8;
            continue;
        }
        bytes+=4;
        if(op!="s_and_b32" && op!="s_add_u32" && op!="s_addc_u32" &&
           op!="s_lshr_b32" && op!="s_cmp_eq_u32")
            continue;
        for(const auto& operand:instruction->operands)
            if(const auto* value=std::get_if<std::int64_t>(&operand);value && (*value < -16 || *value >64))
                bytes+=4;
    }
    return bytes;
}

inline KernelEntry emit_kernel_entry(const KernelEntryInputs& in,const KernelEntryRegisters& r) {
    validate_kernel_entry(in,r);
    const auto& l=in.labels;
    const auto& a=in.aliases;
    const auto kernarg=entry_alias(a.kernarg);
    const auto wgm=entry_alias(a.wgm);
    constexpr unsigned inline_form=0,pointer_array_form=3;
    const auto decode=[&](ReferenceProgram& out,std::string_view op,std::initializer_list<Operand> operands,
                          unsigned immediate_position,std::string comment){
        std::vector<ReferenceOperand> formats(immediate_position+1);
        formats[immediate_position]=HexImmediate{};
        out.emit(op,operands,{.comment=std::move(comment),.operands=std::move(formats)});
    };
    const auto wait=[](ReferenceProgram& out,std::string comment){
        out.emit("s_waitcnt",{std::string("lgkmcnt(0)")},{.comment=std::move(comment)});
    };
    const auto route=[&](ReferenceProgram& out,const std::string& inline_label,const std::string& grouped_label,
                         bool annotate){
        out.emit("s_cmp_eq_u32",{r.decoded_type,std::int64_t(pointer_array_form)},
                 {.comment=annotate?"// Is kernel argType == 3":""});
        out.emit("s_cbranch_scc1",{inline_label});
        out.emit("s_cmp_eq_u32",{r.decoded_type,std::int64_t(inline_form)},{.comment=annotate?"// Is kernel args":""});
        out.emit("s_cbranch_scc0",{grouped_label});
        out.label(inline_label);
    };
    const auto shift_header=[&](ReferenceProgram& out){
        const auto high=entry_alias(a.kernarg,1);
        out.emit("s_add_u32",{r.kernarg.part(0),r.kernarg.part(0),std::int64_t(in.header_bytes)},
                 {.comment="// Shift common args",.operands={kernarg,kernarg,HexImmediate{}}});
        out.emit("s_addc_u32",{r.kernarg.part(1),r.kernarg.part(1),std::int64_t(0)},
                 {.operands={high,high}});
    };

    KernelEntry entry{{},{},{},{},{},{r.kernarg,r.gemm_count,r.packed,r.wgm,r.num_workgroups,r.decoded_type,r.workgroups,
                                      r.argument_type,r.gsu},
                       {inline_form,pointer_array_form,l.multi_gemm,l.route_inline}};
    auto& ordinary=entry.ordinary;
    emit_entry_load(ordinary,r.gemm_count,r.kernarg,in.header_offsets[0],{},kernarg,
                    reference_banner("Allocate Resources")+"\n/* Load num of Gemms */\n");
    emit_entry_load(ordinary,r.packed,r.kernarg,in.header_offsets[1],{},kernarg,
                    "\n/* Load packed kernel args (StaggerU/GSU) */\n");
    emit_entry_load(ordinary,r.wgm,r.kernarg,in.header_offsets[2],wgm,kernarg,"\n/* Load WGM data */\n");
    emit_entry_load(ordinary,r.num_workgroups,r.kernarg,in.header_offsets[3],{},kernarg,"\n/* Load num of WGs */\n");
    wait(ordinary,"// load args");
    decode(ordinary,"s_lshr_b32",{r.decoded_type,r.gemm_count,std::int64_t(30)},2,"// Get arg type");
    decode(ordinary,"s_and_b32",{r.gemm_count,std::int64_t(0x3fffffff),r.gemm_count},1,"// Get nums of gemm");
    route(ordinary,l.ordinary_inline,l.ordinary_grouped,true);
    shift_header(ordinary);
    emit_entry_payload(ordinary,r.payload,r.kernarg,0,kernarg);
    wait(ordinary,"// preload");
    ordinary.emit("s_branch",{l.ordinary_end});
    ordinary.label(l.ordinary_grouped);
    emit_entry_load(ordinary,r.kernarg,r.kernarg,in.header_bytes,kernarg,kernarg,
                    "\n/* Load address of kernel arguments */\n");
    wait(ordinary,"// wait for args to load");
    ordinary.label(l.ordinary_end);
    ordinary.emit("s_branch",{l.join});
    const unsigned emitted=ordinary_entry_bytes(ordinary);
    if(in.alternate_offset<emitted || in.alternate_offset%4 ||
       in.preload_label_offset<in.alternate_offset || in.preload_label_offset%4)
        throw std::invalid_argument("kernel entry offset does not fit ordinary prologue");
    const auto nops=(in.preload_label_offset-emitted)/4;
    if(nops) {
        std::ostringstream comment;
        comment<<"\n/* pad "<<nops<<" snops to satisfy 0x"<<std::hex<<in.alternate_offset
               <<" code size for Preload Backward Compatibility Prologue */\n";
        ordinary.emit("s_nop",{std::int64_t(0)},{.before=comment.str()});
        for(unsigned i=1;i<nops;++i)
            ordinary.emit("s_nop",{std::int64_t(0)});
    }

    auto& preload=entry.preload;
    preload.label(l.preload_start);
    decode(preload,"s_and_b32",{r.gemm_count,std::int64_t(0x3fffffff),r.preloaded_words.part(0)},1,"// Get nums of gemm");
    decode(preload,"s_lshr_b32",{r.decoded_type,r.preloaded_words.part(0),std::int64_t(30)},2,"// Get arg type");
    preload.emit("s_mov_b32",{r.packed,r.preloaded_words.part(1)},{.comment="// Preload internal args"});
    route(preload,l.preload_inline,l.preload_grouped,true);
    shift_header(preload);
    const unsigned prefix=in.preload_length-4;
    emit_entry_payload(preload,r.payload,r.kernarg,prefix,kernarg);
    for(unsigned word=0;word<prefix;) {
        const unsigned source=r.preloaded_words.first+4+word,destination=r.payload.first+word;
        const unsigned count=(word+1<prefix && !(source%2) && !(destination%2))?2:1;
        preload.emit(count==2?"s_mov_b64":"s_mov_b32",{s(destination,count),s(source,count)},
                     {.comment="// move preload data to correct sgpr"});
        word+=count;
    }
    preload.emit("s_branch",{l.preload_end});
    preload.label(l.preload_grouped);
    preload.emit("s_mov_b64",{r.kernarg,s(r.preloaded_words.first+4,2)},
                 {.comment="// Load address of kernel arguments",.operands={kernarg}});
    preload.label(l.preload_end);
    preload.emit("s_mov_b32",{r.wgm,r.preloaded_words.part(2)},
                 {.comment="// Preload internal args2",.operands={wgm}});
    preload.emit("s_mov_b32",{r.num_workgroups,r.preloaded_words.part(3)},{.comment="// Load num of WGs"});

    auto& common=entry.common;
    common.label(l.join,{.comment="/// for both preload/non-preload common code",.comment_column=l.join.size()+3});
    for(unsigned i=0;i<3;++i)
        common.emit("s_mov_b32",{r.workgroups.part(i),r.incoming_workgroups.part(i)},
                    {.comment="// restore workgroup id",.operands={entry_alias(a.workgroups,i,true)}});
    const auto stagger=entry_alias(a.stagger);
    common.emit("s_and_b32",{r.stagger,r.packed,std::int64_t(0xffff0000)},
                {.comment="// Restore StaggerU related vars",.operands={stagger,{},HexImmediate{}}});
    common.emit("s_lshr_b32",{r.stagger,r.stagger,std::int64_t(16)},
                {.operands={stagger,stagger,HexImmediate{}}});
    common.emit("s_and_b32",{r.gsu,r.packed,std::int64_t(0xffff)},
                {.comment="// Restore GSUConfig and GSU",.operands={entry_alias(a.gsu),{},HexImmediate{}}});
    common.emit("s_mov_b32",{r.argument_type,r.decoded_type},{.operands={entry_alias(a.argument_type)}});
    if(in.use_store_priority)
        common.emit("s_setprio",{std::int64_t(3)},{.comment="// optimization store"});
    common.emit("s_mov_b32",{std::string("m0"),std::int64_t(in.lds_bytes)},
                {.comment="// LDS clamp at "+std::to_string(in.lds_bytes)+" bytes",.operands={{},HexImmediate{}}});
    common.emit("v_mov_b32",{r.serial,v(0)},{.comment="// thread serial id",.operands={entry_alias(a.serial)}});
    common.trailer="\n";

    route(entry.ordinary_dispatch,l.route_inline,l.multi_gemm,false);
    entry.ordinary_dispatch.trailer=in.ordinary_pool_setup;
    auto& stop=entry.grouped_early_stop;
    stop.emit("s_cmp_eq_u32",{r.size_n,std::int64_t(0)},
              {.before="/* Early stop if N(SizeFreeJ) == 0 */\n",.operands={entry_alias(a.size_n)}});
    stop.emit("s_cbranch_scc0",{l.continue_after_stop});
    stop.label(l.stop);
    stop.emit("s_endpgm",{});
    stop.label(l.continue_after_stop);
    stop.trailer="\n";
    return entry;
}
}
