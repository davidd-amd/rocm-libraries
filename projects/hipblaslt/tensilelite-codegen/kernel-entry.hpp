// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "host-argument-policy.hpp"
#include "reference-assembly.hpp"

#include <optional>

namespace tensilelite::codegen {

struct EntryPathLabels {
    std::string_view inline_args, hbm_args, loaded;
};

struct KernelEntryLabels {
    EntryPathLabels legacy, preload;
    std::string_view preload_start, common, ordinary, grouped, stop, continue_grouped;
};

struct EntryPreload {
    unsigned dwords, dword_offset, hardware_entry_offset, reference_padding_nops;

    constexpr unsigned user_sgprs() const { return 2+dwords; }
};

struct RegisterPoolRange { unsigned first, count; };

struct KernelEntryInputs {
    std::array<Slot,4> header;
    EntryPreload preload;
    KernelEntryLabels labels;
    unsigned lds_bytes;
    std::optional<unsigned> store_priority;
    std::array<RegisterPoolRange,2> vgpr_pool;
    RegisterPoolRange agpr_pool;
};

struct KernelEntryRegisters {
    RegisterName kernarg, workgroups, wgm, stagger, gsu, arg_type, serial, grouped_n;
    Reg gemm_count, decoded_type, packed_info, workgroup_count;
    Reg incoming_preload, incoming_workgroups, payload, incoming_serial;
};

enum class EntryPath { legacy, preload };
enum class EntryPayload { ready, pending, absent };

struct KernelEntryBindings {
    RegisterName argument_base, workgroups, wgm, stagger, gsu, arg_type, serial;
    Reg gemm_count, decoded_type, workgroup_count, inline_payload;

    static constexpr bool uses_inline_arguments(ArgumentForm form) {
        return form==ArgumentForm::Inline || form==ArgumentForm::PointerArray;
    }

    static constexpr EntryPayload inline_state(EntryPath path,ArgumentForm form) {
        if (!uses_inline_arguments(form)) return EntryPayload::absent;
        return path==EntryPath::legacy ? EntryPayload::ready : EntryPayload::pending;
    }
};

struct KernelEntry {
    KernelAssembly legacy, preload, common, dispatch, grouped_early_stop;
    KernelEntryBindings bindings;
};

namespace entry_detail {

struct Writer {
    KernelAssembly assembly;

    void comment(std::string value) { assembly.sections.emplace_back(ReferenceComment{std::move(value)}); }
    void blank() { assembly.sections.emplace_back(ReferenceBlank{}); }
    void block(std::string value) { blank(); comment(std::move(value)); }
    void label(std::string_view name,std::string_view comment={}) {
        assembly.sections.emplace_back(ReferenceLabel{name,comment});
    }
    void instruction(std::string_view opcode,std::initializer_list<Operand> operands={},
        std::initializer_list<ReferenceOperand> format={},std::string comment={}) {
        auto& sections=assembly.sections;
        if (sections.empty() || !std::holds_alternative<ReferenceInstructions>(sections.back()))
            sections.emplace_back(ReferenceInstructions{});
        auto& block=std::get<ReferenceInstructions>(sections.back());
        block.sequence.emit(opcode,operands);
        block.styles.push_back({format,comment});
    }
    void branch(std::string_view opcode,std::string_view target) {
        instruction(opcode,{std::string(target)});
    }
    void wait(std::string comment) {
        instruction("s_waitcnt",{std::string("lgkmcnt(0)")},{},std::move(comment));
    }
};

inline SymbolicRegister named(RegisterName reg,unsigned offset=0,bool plus_zero=false) {
    return {{reg,offset},plus_zero};
}

inline void scalar(Reg reg,unsigned width) {
    reg.validate();
    if (reg.bank!=Bank::Scalar || reg.width!=width)
        throw std::invalid_argument("kernel entry scalar binding");
}

inline bool overlaps(Reg a,Reg b) {
    return a.bank==b.bank && a.first<b.first+b.width && b.first<a.first+a.width;
}

inline void validate(const KernelEntryInputs& in,const KernelEntryRegisters& reg) {
    const auto header_words=in.header.size();
    for (unsigned i=0;i<header_words;++i) {
        if (in.header[i].argument.type!=Value::U32 || in.header[i].offset!=i*4u)
            throw std::invalid_argument("kernel entry requires the four packed header dwords");
    }
    const auto p=in.preload;
    if (p.dwords<header_words+2 || p.dwords>=header_words+reg.payload.width || p.dword_offset!=0
        || p.hardware_entry_offset!=0x100 || !p.reference_padding_nops || p.reference_padding_nops>64
        || (in.store_priority && *in.store_priority>3))
        throw std::invalid_argument("unsupported kernel entry preload configuration");
    scalar(reg.kernarg.range,2);
    scalar(reg.workgroups.range,3);
    scalar(reg.incoming_preload,p.dwords);
    scalar(reg.incoming_workgroups,reg.workgroups.range.width);
    scalar(reg.payload,reg.payload.width);
    for (auto binding : {reg.wgm,reg.stagger,reg.gsu,reg.arg_type,reg.grouped_n}) scalar(binding.range,1);
    reg.serial.range.validate();
    reg.incoming_serial.validate();
    if (reg.serial.range.bank!=Bank::Vector || reg.incoming_serial.bank!=Bank::Vector
        || reg.serial.range.width!=1 || reg.incoming_serial.width!=1
        || reg.kernarg.range.first%2 || reg.payload.first%4
        || reg.incoming_preload.first!=reg.kernarg.range.first+reg.kernarg.range.width
        || reg.incoming_workgroups.first!=reg.incoming_preload.first+p.dwords
        || overlaps(reg.payload,reg.incoming_preload)
        || overlaps(reg.payload,reg.incoming_workgroups)
        || overlaps(reg.wgm.range,reg.incoming_preload.part(3))
        || overlaps(reg.workgroups.range,reg.incoming_workgroups) || overlaps(reg.wgm.range,reg.incoming_workgroups))
        throw std::invalid_argument("kernel entry ABI register ranges");
    const std::array common{reg.kernarg.range,reg.workgroups.range,reg.wgm.range,reg.stagger.range,
                            reg.gsu.range,reg.arg_type.range,reg.payload};
    for (unsigned i=0;i<common.size();++i)
        for(unsigned j=0;j<i;++j)
            if (overlaps(common[i],common[j])) throw std::invalid_argument("kernel entry common bindings overlap");
    const std::array scratch{reg.gemm_count,reg.decoded_type,reg.packed_info,reg.workgroup_count};
    for (unsigned i=0;i<scratch.size();++i) {
        scalar(scratch[i],1);
        for (auto live : {reg.kernarg.range,reg.incoming_preload,reg.incoming_workgroups,
                          reg.payload,reg.wgm.range,reg.workgroups.range,reg.stagger.range,
                          reg.gsu.range,reg.arg_type.range}) {
            if (overlaps(scratch[i],live)) throw std::invalid_argument("entry scratch clobbers a live register");
        }
        for (unsigned j=0;j<i;++j)
            if (overlaps(scratch[i],scratch[j])) throw std::invalid_argument("entry scratch overlap");
    }
}

inline void choose_inline(Writer& out,Reg type,std::string_view ordinary,std::string_view grouped,
    std::string pointer_comment={},std::string inline_comment={}) {
    out.instruction("s_cmp_eq_u32",{type,std::int64_t(ArgumentForm::PointerArray)},{},std::move(pointer_comment));
    out.branch("s_cbranch_scc1",ordinary);
    out.instruction("s_cmp_eq_u32",{type,std::int64_t(ArgumentForm::Inline)},{},std::move(inline_comment));
    out.branch("s_cbranch_scc0",grouped);
    out.label(ordinary);
}

inline void inline_loads(Writer& out,RegisterName kernarg,Reg payload,unsigned preloaded,
    unsigned header_bytes) {
    constexpr auto hex=IntegerStyle::hexadecimal;
    const auto low=kernarg.range.part(0);
    const auto high=kernarg.range.part(1);
    out.instruction("s_add_u32",{low,low,std::int64_t(header_bytes)},
        {named(kernarg),named(kernarg),hex},"Shift common args");
    out.instruction("s_addc_u32",{high,high,std::int64_t(0)},{named(kernarg,1),named(kernarg,1),{}});
    out.block("Load Kernel Args");
    constexpr std::array widths{16u,8u,4u,2u,1u};
    constexpr std::array opcodes{"s_load_dwordx16","s_load_dwordx8","s_load_dwordx4","s_load_dwordx2","s_load_dword"};
    for (unsigned first=preloaded;first<payload.width;) {
        const auto start=payload.part(first).first;
        unsigned index=0;
        while (widths[index]>payload.width-first || start%std::min(widths[index],4u)!=0) ++index;
        const auto byte=first*4;
        out.instruction(opcodes[index],{s(start,widths[index]),kernarg.range,std::int64_t(byte)},
            {{},named(kernarg),{}},std::to_string(byte));
        first+=widths[index];
    }
}

inline void decode_gemm_info(Writer& out,const KernelEntryRegisters& r,EntryPath path) {
    constexpr auto hex=IntegerStyle::hexadecimal;
    const auto info=path==EntryPath::legacy ? r.gemm_count : r.incoming_preload.part(0);
    const auto type=[&] {
        out.instruction("s_lshr_b32",{r.decoded_type,info,std::int64_t(30)},{{},{},hex},"Get arg type");
    };
    const auto count=[&] {
        out.instruction("s_and_b32",{r.gemm_count,std::int64_t(0x3fffffff),info},{{},hex,{}},"Get nums of gemm");
    };
    if (path==EntryPath::legacy) { type(); count(); }
    else { count(); type(); }
}

inline Writer legacy_path(const KernelEntryInputs& in,const KernelEntryRegisters& r) {
    Writer out;
    out.assembly.sections.emplace_back(ReferenceBanner{"Allocate Resources"});
    const auto& l=in.labels.legacy;
    const std::array destinations{r.gemm_count,r.packed_info,r.wgm.range,r.workgroup_count};
    constexpr std::array comments{"Load num of Gemms","Load packed kernel args (StaggerU/GSU)",
        "Load WGM data","Load num of WGs"};
    for (unsigned i=0;i<destinations.size();++i) {
        out.block(comments[i]);
        out.assembly.sections.emplace_back(ReferenceInstructions{
            load_argument(in.header[i],destinations[i],r.kernarg.range),
            {{{i==2 ? ReferenceOperand{named(r.wgm)} : ReferenceOperand{},named(r.kernarg),{}},{}}}});
    }
    out.wait("load args");
    decode_gemm_info(out,r,EntryPath::legacy);
    choose_inline(out,r.decoded_type,l.inline_args,l.hbm_args,"Is kernel argType == 3","Is kernel args");
    const auto header_bytes=static_cast<unsigned>(in.header.size()*4);
    inline_loads(out,r.kernarg,r.payload,0,header_bytes);
    out.wait("preload");
    out.branch("s_branch",l.loaded);
    out.label(l.hbm_args);
    out.block("Load address of kernel arguments");
    out.instruction("s_load_dwordx2",{r.kernarg.range,r.kernarg.range,std::int64_t(header_bytes)},
        {named(r.kernarg),named(r.kernarg),{}});
    out.wait("wait for args to load");
    out.label(l.loaded);
    out.branch("s_branch",in.labels.common);
    out.block("pad "+std::to_string(in.preload.reference_padding_nops)
        +" snops to satisfy 0x100 code size for Preload Backward Compatibility Prologue");
    for (unsigned i=0;i<in.preload.reference_padding_nops;++i) out.instruction("s_nop",{std::int64_t(0)});
    return out;
}

inline Writer preload_path(const KernelEntryInputs& in,const KernelEntryRegisters& r) {
    Writer out;
    const auto& l=in.labels.preload;
    out.label(in.labels.preload_start);
    decode_gemm_info(out,r,EntryPath::preload);
    out.instruction("s_mov_b32",{r.packed_info,r.incoming_preload.part(1)},{},"Preload internal args");
    choose_inline(out,r.decoded_type,l.inline_args,l.hbm_args,"Is kernel argType == 3","Is kernel args");
    const auto header_words=static_cast<unsigned>(in.header.size());
    const auto payload_words=in.preload.dwords-header_words;
    inline_loads(out,r.kernarg,r.payload,payload_words,header_words*4);
    for (unsigned i=0;i<payload_words;) {
        const auto src=r.incoming_preload.part(header_words+i), dst=r.payload.part(i);
        const auto width=i+1<payload_words && src.first%2==0 && dst.first%2==0 ? 2u : 1u;
        out.instruction(width==2?"s_mov_b64":"s_mov_b32",{s(dst.first,width),s(src.first,width)},
            {},"move preload data to correct sgpr");
        i+=width;
    }
    out.branch("s_branch",l.loaded);
    out.label(l.hbm_args);
    out.instruction("s_mov_b64",{r.kernarg.range,s(r.incoming_preload.part(header_words).first,2)},
        {named(r.kernarg),{}},"Load address of kernel arguments");
    out.label(l.loaded);
    out.instruction("s_mov_b32",{r.wgm.range,r.incoming_preload.part(2)},{named(r.wgm),{}},
        "Preload internal args2");
    out.instruction("s_mov_b32",{r.workgroup_count,r.incoming_preload.part(3)},{},"Load num of WGs");
    return out;
}

inline Writer common_path(const KernelEntryInputs& in,const KernelEntryRegisters& r) {
    constexpr auto hex=IntegerStyle::hexadecimal;
    Writer out;
    out.label(in.labels.common,"for both preload/non-preload common code");
    for (unsigned i=0;i<r.workgroups.range.width;++i)
        out.instruction("s_mov_b32",{r.workgroups.range.part(i),r.incoming_workgroups.part(i)},
            {named(r.workgroups,i,true),{}},"restore workgroup id");
    out.instruction("s_and_b32",{r.stagger.range,r.packed_info,std::int64_t(0xffff0000)},
        {named(r.stagger),{},hex},"Restore StaggerU related vars");
    out.instruction("s_lshr_b32",{r.stagger.range,r.stagger.range,std::int64_t(16)},
        {named(r.stagger),named(r.stagger),hex});
    out.instruction("s_and_b32",{r.gsu.range,r.packed_info,std::int64_t(0xffff)},
        {named(r.gsu),{},hex},"Restore GSUConfig and GSU");
    out.instruction("s_mov_b32",{r.arg_type.range,r.decoded_type},{named(r.arg_type),{}});
    if (in.store_priority)
        out.instruction("s_setprio",{std::int64_t(*in.store_priority)},{},"optimization store");
    out.instruction("s_mov_b32",{std::string("m0"),std::int64_t(in.lds_bytes)},
        {{},hex},"LDS clamp at "+std::to_string(in.lds_bytes)+" bytes");
    out.instruction("v_mov_b32",{r.serial.range,r.incoming_serial},{named(r.serial),{}},"thread serial id");
    out.blank();
    return out;
}

inline void pool_note(Writer& out,std::string_view bank,RegisterPoolRange range) {
    out.comment("init: add "+std::string(bank)+" ["+std::to_string(range.first)+"..."
        +std::to_string(range.first+range.count)+") to pool");
}

} // namespace entry_detail

inline KernelEntry emit_kernel_entry(const KernelEntryInputs& in,const KernelEntryRegisters& reg) {
    using namespace entry_detail;
    validate(in,reg);
    auto legacy=legacy_path(in,reg), preload=preload_path(in,reg), common=common_path(in,reg);
    Writer dispatch, stop;
    choose_inline(dispatch,reg.decoded_type,in.labels.ordinary,in.labels.grouped);
    for (const auto& range:in.vgpr_pool) pool_note(dispatch,"vgpr",range);
    pool_note(dispatch,"agpr",in.agpr_pool);
    dispatch.blank();
    stop.comment("Early stop if N(SizeFreeJ) == 0");
    stop.instruction("s_cmp_eq_u32",{reg.grouped_n.range,std::int64_t(0)},{named(reg.grouped_n),{}});
    stop.branch("s_cbranch_scc0",in.labels.continue_grouped);
    stop.label(in.labels.stop);
    stop.instruction("s_endpgm");
    stop.label(in.labels.continue_grouped);
    stop.blank();
    return {std::move(legacy.assembly),std::move(preload.assembly),std::move(common.assembly),
        std::move(dispatch.assembly),std::move(stop.assembly),
        {reg.kernarg,reg.workgroups,reg.wgm,reg.stagger,reg.gsu,reg.arg_type,reg.serial,
         reg.gemm_count,reg.decoded_type,reg.workgroup_count,reg.payload}};
}

} // namespace tensilelite::codegen
