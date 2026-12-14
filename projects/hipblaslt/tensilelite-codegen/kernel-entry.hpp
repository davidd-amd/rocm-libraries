// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "host-argument-policy.hpp"
#include "reference-assembly.hpp"

#include <optional>

namespace tensilelite::codegen {

struct entry_path_labels {
    std::string_view inline_args, hbm_args, loaded;
};

struct kernel_entry_labels {
    entry_path_labels legacy, preload;
    std::string_view preload_start, common, ordinary, grouped, stop, continue_grouped;
};

struct entry_preload {
    unsigned dwords, dword_offset, hardware_entry_offset, reference_padding_nops;

    constexpr unsigned user_sgprs() const { return 2+dwords; }
};

struct register_pool_range { unsigned first, count; };

struct kernel_entry_inputs {
    std::array<argument_slot, 4> header;
    entry_preload preload;
    kernel_entry_labels labels;
    unsigned lds_bytes;
    std::optional<unsigned> store_priority;
    std::array<register_pool_range, 2> vgpr_pool;
    register_pool_range agpr_pool;
};

struct kernel_entry_registers {
    register_name kernarg, workgroups, wgm, stagger, gsu, arg_type, serial, grouped_n;
    register_operand gemm_count, decoded_type, packed_info, workgroup_count;
    register_operand incoming_preload, incoming_workgroups, payload, incoming_serial;
};

enum class entry_path { legacy, preload };
enum class entry_payload { ready, pending, absent };

struct kernel_entry_bindings {
    register_name argument_base, workgroups, wgm, stagger, gsu, arg_type, serial;
    register_operand gemm_count, decoded_type, workgroup_count, inline_payload;

    static constexpr bool uses_inline_arguments(argument_form form) {
        return form==argument_form::inline_arguments || form==argument_form::pointer_array;
    }

    static constexpr entry_payload inline_state(entry_path path, argument_form form) {
        if (!uses_inline_arguments(form)) return entry_payload::absent;
        return path==entry_path::legacy ? entry_payload::ready : entry_payload::pending;
    }
};

struct kernel_entry {
    kernel_assembly legacy, preload, common, dispatch, grouped_early_stop;
    kernel_entry_bindings bindings;
};

namespace entry_detail {

struct writer {
    kernel_assembly assembly;

    void comment(std::string value) { assembly.sections.emplace_back(reference_comment{std::move(value)}); }
    void blank() { assembly.sections.emplace_back(reference_blank{}); }
    void block(std::string value) { blank(); comment(std::move(value)); }
    void label(std::string_view name, std::string_view comment={}) {
        assembly.sections.emplace_back(reference_label{name, comment});
    }
    void append_instruction(assembly_instruction instruction, reference_node_style style) {
        auto& sections=assembly.sections;
        if (sections.empty() || !std::holds_alternative<reference_instructions>(sections.back()))
            sections.emplace_back(reference_instructions{});
        auto& block=std::get<reference_instructions>(sections.back());
        block.styles.push_back(std::move(style));
        try {
            block.sequence.emit(std::move(instruction));
        } catch (...) {
            block.styles.pop_back();
            throw;
        }
    }
    void instruction(std::string_view opcode, std::initializer_list<instruction_operand> operands={},
        std::initializer_list<reference_operand> format={}, std::string comment={}) {
        append_instruction({std::string(opcode), operands}, {format, comment});
    }
    void branch(std::string_view opcode, std::string_view target) {
        instruction(opcode, {std::string(target)});
    }
    void wait(std::string comment) {
        instruction("s_waitcnt", {std::string("lgkmcnt(0)")}, {}, std::move(comment));
    }
};

inline symbolic_register named(register_name reg, unsigned offset=0, bool plus_zero=false) {
    return {{reg, offset}, plus_zero};
}

inline void scalar(register_operand reg, unsigned width) {
    reg.validate();
    if (reg.bank!=operand_bank::scalar || reg.width!=width)
        throw std::invalid_argument("kernel entry scalar binding");
}

inline bool overlaps(register_operand a, register_operand b) {
    return a.bank==b.bank && a.first<b.first+b.width && b.first<a.first+a.width;
}

inline void validate(const kernel_entry_inputs& in, const kernel_entry_registers& reg) {
    const auto header_words=in.header.size();
    for (unsigned i=0;i<header_words;++i) {
        if (in.header[i].argument.type!=argument_type::u32 || in.header[i].offset!=i*4u)
            throw std::invalid_argument("kernel entry requires the four packed header dwords");
    }
    const auto p=in.preload;
    if (p.dwords<header_words+2 || p.dwords>=header_words+reg.payload.width || p.dword_offset!=0
        || p.hardware_entry_offset!=0x100 || !p.reference_padding_nops || p.reference_padding_nops>64
        || (in.store_priority && *in.store_priority>3))
        throw std::invalid_argument("unsupported kernel entry preload configuration");
    scalar(reg.kernarg.range, 2);
    scalar(reg.workgroups.range, 3);
    scalar(reg.incoming_preload, p.dwords);
    scalar(reg.incoming_workgroups, reg.workgroups.range.width);
    scalar(reg.payload, reg.payload.width);
    for (auto binding : {reg.wgm, reg.stagger, reg.gsu, reg.arg_type, reg.grouped_n}) scalar(binding.range, 1);
    reg.serial.range.validate();
    reg.incoming_serial.validate();
    if (reg.serial.range.bank!=operand_bank::vector || reg.incoming_serial.bank!=operand_bank::vector
        || reg.serial.range.width!=1 || reg.incoming_serial.width!=1
        || reg.kernarg.range.first%2 || reg.payload.first%4
        || reg.incoming_preload.first!=reg.kernarg.range.first+reg.kernarg.range.width
        || reg.incoming_workgroups.first!=reg.incoming_preload.first+p.dwords
        || overlaps(reg.payload, reg.incoming_preload)
        || overlaps(reg.payload, reg.incoming_workgroups)
        || overlaps(reg.wgm.range, reg.incoming_preload.part(3))
        || overlaps(reg.workgroups.range, reg.incoming_workgroups) || overlaps(reg.wgm.range, reg.incoming_workgroups))
        throw std::invalid_argument("kernel entry ABI register ranges");
    const std::array common{reg.kernarg.range, reg.workgroups.range, reg.wgm.range, reg.stagger.range,
                            reg.gsu.range, reg.arg_type.range, reg.payload};
    for (unsigned i=0;i<common.size();++i)
        for(unsigned j=0;j<i;++j)
            if (overlaps(common[i], common[j])) throw std::invalid_argument("kernel entry common bindings overlap");
    const std::array scratch{reg.gemm_count, reg.decoded_type, reg.packed_info, reg.workgroup_count};
    for (unsigned i=0;i<scratch.size();++i) {
        scalar(scratch[i], 1);
        for (auto live : {reg.kernarg.range, reg.incoming_preload, reg.incoming_workgroups,
                          reg.payload, reg.wgm.range, reg.workgroups.range, reg.stagger.range,
                          reg.gsu.range, reg.arg_type.range}) {
            if (overlaps(scratch[i], live)) throw std::invalid_argument("entry scratch clobbers a live register");
        }
        for (unsigned j=0;j<i;++j)
            if (overlaps(scratch[i], scratch[j])) throw std::invalid_argument("entry scratch overlap");
    }
}

inline void choose_inline(writer& out, register_operand type, std::string_view ordinary, std::string_view grouped,
    std::string pointer_comment={}, std::string inline_comment={}) {
    out.instruction("s_cmp_eq_u32", {type, std::int64_t(argument_form::pointer_array)}, {}, std::move(pointer_comment));
    out.branch("s_cbranch_scc1", ordinary);
    out.instruction("s_cmp_eq_u32", {type, std::int64_t(argument_form::inline_arguments)}, {}, std::move(inline_comment));
    out.branch("s_cbranch_scc0", grouped);
    out.label(ordinary);
}

inline void inline_loads(writer& out, register_name kernarg, register_operand payload, unsigned preloaded,
    unsigned header_bytes) {
    constexpr auto hex=integer_style::hexadecimal;
    const auto low=kernarg.range.part(0);
    const auto high=kernarg.range.part(1);
    out.instruction("s_add_u32", {low, low, std::int64_t(header_bytes)},
        {named(kernarg), named(kernarg), hex}, "Shift common args");
    out.instruction("s_addc_u32", {high, high, std::int64_t(0)}, {named(kernarg, 1), named(kernarg, 1), {}});
    out.block("Load Kernel Args");
    constexpr std::array widths{16u, 8u, 4u, 2u, 1u};
    constexpr std::array opcodes{"s_load_dwordx16", "s_load_dwordx8", "s_load_dwordx4", "s_load_dwordx2", "s_load_dword"};
    for (unsigned first=preloaded;first<payload.width;) {
        const auto start=payload.part(first).first;
        unsigned index=0;
        while (widths[index]>payload.width-first || start%std::min(widths[index], 4u)!=0) ++index;
        const auto byte=first*4;
        out.instruction(opcodes[index], {make_scalar_register_operand(register_index{start}, register_count{widths[index]}), kernarg.range, std::int64_t(byte)},
            {{}, named(kernarg), {}}, std::to_string(byte));
        first+=widths[index];
    }
}

inline void decode_gemm_info(writer& out, const kernel_entry_registers& r, entry_path path) {
    constexpr auto hex=integer_style::hexadecimal;
    const auto info=path==entry_path::legacy ? r.gemm_count : r.incoming_preload.part(0);
    const auto type=[&] {
        out.instruction("s_lshr_b32", {r.decoded_type, info, std::int64_t(30)}, {{}, {}, hex}, "Get arg type");
    };
    const auto count=[&] {
        out.instruction("s_and_b32", {r.gemm_count, std::int64_t(0x3fffffff), info}, {{}, hex, {}}, "Get nums of gemm");
    };
    if (path==entry_path::legacy) { type(); count(); }
    else { count(); type(); }
}

inline writer legacy_path(const kernel_entry_inputs& in, const kernel_entry_registers& r) {
    writer out;
    out.assembly.sections.emplace_back(reference_banner{"Allocate Resources"});
    const auto& l=in.labels.legacy;
    const std::array destinations{r.gemm_count, r.packed_info, r.wgm.range, r.workgroup_count};
    constexpr std::array comments{"Load num of Gemms", "Load packed kernel args (StaggerU/GSU)",
        "Load WGM data", "Load num of WGs"};
    for (unsigned i=0;i<destinations.size();++i) {
        out.block(comments[i]);
        out.assembly.sections.emplace_back(reference_instructions{
            load_argument(in.header[i], destinations[i], r.kernarg.range),
            {{{i==2 ? reference_operand{named(r.wgm)} : reference_operand{}, named(r.kernarg), {}}, {}}}});
    }
    out.wait("load args");
    decode_gemm_info(out, r, entry_path::legacy);
    choose_inline(out, r.decoded_type, l.inline_args, l.hbm_args, "Is kernel argType == 3", "Is kernel args");
    const auto header_bytes=static_cast<unsigned>(in.header.size()*4);
    inline_loads(out, r.kernarg, r.payload, 0, header_bytes);
    out.wait("preload");
    out.branch("s_branch", l.loaded);
    out.label(l.hbm_args);
    out.block("Load address of kernel arguments");
    out.instruction("s_load_dwordx2", {r.kernarg.range, r.kernarg.range, std::int64_t(header_bytes)},
        {named(r.kernarg), named(r.kernarg), {}});
    out.wait("wait for args to load");
    out.label(l.loaded);
    out.branch("s_branch", in.labels.common);
    out.block("pad "+std::to_string(in.preload.reference_padding_nops)
        +" snops to satisfy 0x100 code size for Preload Backward Compatibility Prologue");
    for (unsigned i=0;i<in.preload.reference_padding_nops;++i) out.instruction("s_nop", {std::int64_t(0)});
    return out;
}

inline writer preload_path(const kernel_entry_inputs& in, const kernel_entry_registers& r) {
    writer out;
    const auto& l=in.labels.preload;
    out.label(in.labels.preload_start);
    decode_gemm_info(out, r, entry_path::preload);
    out.instruction("s_mov_b32", {r.packed_info, r.incoming_preload.part(1)}, {}, "Preload internal args");
    choose_inline(out, r.decoded_type, l.inline_args, l.hbm_args, "Is kernel argType == 3", "Is kernel args");
    const auto header_words=static_cast<unsigned>(in.header.size());
    const auto payload_words=in.preload.dwords-header_words;
    inline_loads(out, r.kernarg, r.payload, payload_words, header_words*4);
    for (unsigned i=0;i<payload_words;) {
        const auto src=r.incoming_preload.part(header_words+i), dst=r.payload.part(i);
        const auto width=i+1<payload_words && src.first%2==0 && dst.first%2==0 ? 2u : 1u;
        out.instruction(width==2?"s_mov_b64":"s_mov_b32", {make_scalar_register_operand(register_index{dst.first}, register_count{width}), make_scalar_register_operand(register_index{src.first}, register_count{width})},
            {}, "move preload data to correct sgpr");
        i+=width;
    }
    out.branch("s_branch", l.loaded);
    out.label(l.hbm_args);
    out.instruction("s_mov_b64", {r.kernarg.range, make_scalar_register_operand(register_index{r.incoming_preload.part(header_words).first}, register_count{2})},
        {named(r.kernarg), {}}, "Load address of kernel arguments");
    out.label(l.loaded);
    out.instruction("s_mov_b32", {r.wgm.range, r.incoming_preload.part(2)}, {named(r.wgm), {}},
        "Preload internal args2");
    out.instruction("s_mov_b32", {r.workgroup_count, r.incoming_preload.part(3)}, {}, "Load num of WGs");
    return out;
}

inline writer common_path(const kernel_entry_inputs& in, const kernel_entry_registers& r) {
    constexpr auto hex=integer_style::hexadecimal;
    writer out;
    out.label(in.labels.common, "for both preload/non-preload common code");
    for (unsigned i=0;i<r.workgroups.range.width;++i)
        out.instruction("s_mov_b32", {r.workgroups.range.part(i), r.incoming_workgroups.part(i)},
            {named(r.workgroups, i, true), {}}, "restore workgroup id");
    out.instruction("s_and_b32", {r.stagger.range, r.packed_info, std::int64_t(0xffff0000)},
        {named(r.stagger), {}, hex}, "Restore StaggerU related vars");
    out.instruction("s_lshr_b32", {r.stagger.range, r.stagger.range, std::int64_t(16)},
        {named(r.stagger), named(r.stagger), hex});
    out.instruction("s_and_b32", {r.gsu.range, r.packed_info, std::int64_t(0xffff)},
        {named(r.gsu), {}, hex}, "Restore GSUConfig and GSU");
    out.instruction("s_mov_b32", {r.arg_type.range, r.decoded_type}, {named(r.arg_type), {}});
    if (in.store_priority)
        out.instruction("s_setprio", {std::int64_t(*in.store_priority)}, {}, "optimization store");
    out.instruction("s_mov_b32", {std::string("m0"), std::int64_t(in.lds_bytes)},
        {{}, hex}, "LDS clamp at "+std::to_string(in.lds_bytes)+" bytes");
    out.instruction("v_mov_b32", {r.serial.range, r.incoming_serial}, {named(r.serial), {}}, "thread serial id");
    out.blank();
    return out;
}

inline void pool_note(writer& out, std::string_view bank, register_pool_range range) {
    out.comment("init: add "+std::string(bank)+" ["+std::to_string(range.first)+"..."
        +std::to_string(range.first+range.count)+") to pool");
}

} // namespace entry_detail

inline kernel_entry emit_kernel_entry(const kernel_entry_inputs& in, const kernel_entry_registers& reg) {
    using namespace entry_detail;
    validate(in, reg);
    auto legacy=legacy_path(in, reg), preload=preload_path(in, reg), common=common_path(in, reg);
    writer dispatch, stop;
    choose_inline(dispatch, reg.decoded_type, in.labels.ordinary, in.labels.grouped);
    for (const auto& range:in.vgpr_pool) pool_note(dispatch, "vgpr", range);
    pool_note(dispatch, "agpr", in.agpr_pool);
    dispatch.blank();
    stop.comment("Early stop if N(SizeFreeJ) == 0");
    stop.instruction("s_cmp_eq_u32", {reg.grouped_n.range, std::int64_t(0)}, {named(reg.grouped_n), {}});
    stop.branch("s_cbranch_scc0", in.labels.continue_grouped);
    stop.label(in.labels.stop);
    stop.instruction("s_endpgm");
    stop.label(in.labels.continue_grouped);
    stop.blank();
    return {std::move(legacy.assembly), std::move(preload.assembly), std::move(common.assembly),
        std::move(dispatch.assembly), std::move(stop.assembly),
        {reg.kernarg, reg.workgroups, reg.wgm, reg.stagger, reg.gsu, reg.arg_type, reg.serial,
         reg.gemm_count, reg.decoded_type, reg.workgroup_count, reg.payload}};
}

} // namespace tensilelite::codegen
