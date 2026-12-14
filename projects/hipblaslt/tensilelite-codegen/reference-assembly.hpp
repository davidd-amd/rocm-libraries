// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "d-store-cache-policy.hpp"
#include "resources.hpp"
#include "target-architecture.hpp"

#include <array>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace tensilelite::codegen {

enum class integer_style { decimal, hexadecimal };

struct reference_integer {
    std::int64_t value;
    integer_style style= integer_style::decimal;
};

struct register_name {
    std::string_view name;
    register_operand range;
};

struct register_offset {
    register_name base;
    unsigned offset;
};

struct symbolic_register {
    register_offset reference;
    // Some of the original range expressions omit the first +0.
    std::optional<bool> spell_zero_offset=std::nullopt;
    bool explicit_base_zero=false;
    unsigned additional_zero_terms=0;
    bool range_end_from_start=false;
    std::optional<unsigned> extra_offset=std::nullopt;
};

struct symbolic_integer { std::string_view name; std::int64_t value; };
struct bracket_register { bool spell_zero_offset=false; };

using reference_operand = std::variant<std::monostate, symbolic_register, integer_style, symbolic_integer, bracket_register>;

struct reference_memory_offset {
    unsigned bytes;
    bool offen=false;
    reference_memory_cache cache=reference_memory_cache::none;
};
enum class reference_source_word { low, high };
struct reference_packed_high_select { std::array<bool, 3> lanes; };
struct reference_dpp_row_shift { unsigned lanes; };
using reference_instruction_modifier = std::variant<reference_source_word, reference_packed_high_select, reference_dpp_row_shift>;

struct reference_node_style {
    std::vector<reference_operand> operands;
    std::string comment;
    std::optional<reference_memory_offset> memory_offset;
    std::optional<reference_instruction_modifier> modifier;

    reference_node_style()=default;
    reference_node_style(std::vector<reference_operand> formats, std::string_view text)
        : operands(std::move(formats)), comment(text) {}
};

struct reference_instructions {
    instruction_sequence sequence;
    std::vector<reference_node_style> styles;
};

struct reference_alias {
    std::string_view name;
    std::variant<register_operand, register_offset, reference_integer> assignment;

    template<class assignment_type>
    reference_alias(std::string_view name, assignment_type value)
        : name(name), assignment(std::in_place_type<assignment_type>, value) {}
};
struct reference_label {
    std::string name;
    std::string comment;

    reference_label(std::string_view name, std::string_view comment={}) : name(name), comment(comment) {}
};
enum class reference_comment_style { block, line };
struct reference_comment {
    std::string text;
    reference_comment_style style=reference_comment_style::block;
    unsigned indentation=0;
};
struct reference_alignment { unsigned bytes; };
struct reference_alias_undef { std::string_view name; };
struct reference_banner { std::string_view title; };
struct reference_blank {};
struct reference_srd_upper_word { std::uint32_t bits; };
struct reference_declarations { std::string_view text; };

struct reference_heading {
    amdgpu_target target;
    std::string_view symbol;
    unsigned text_alignment=8, descriptor_alignment=6;
};

struct reference_config {
    resource_usage usage;
    std::array<unsigned, 2> thread_tile, subgroup, vector_width, global_read_width;
    std::array<bool, 2> direct_to_lds;
    bool scalar_global_read_offsets;
};

using reference_section = std::variant<reference_heading, reference_config, reference_declarations,
    reference_label, reference_alias, reference_instructions, reference_comment, reference_banner,
    reference_blank, reference_srd_upper_word, reference_alignment, reference_alias_undef>;
struct kernel_assembly { std::vector<reference_section> sections; };

struct reference_render_style {
    unsigned instruction_comment_column=51;
};

namespace reference_detail {
inline constexpr std::string_view divider = "/******************************************/\n";

inline void named_banner_line(std::ostream& out, std::string_view text) {
    out << "/* " << std::left << std::setw(38) << text << " */\n";
}

inline void banner(std::ostream& out, std::string_view title) {
    out << divider;
    named_banner_line(out, title);
    out << divider;
}

inline const char* python_boolean(bool value) { return value ? "True" : "False"; }

inline void integer(std::ostream& out, reference_integer value) {
    if (value.style == integer_style::decimal) {
        out << value.value;
        return;
    }
    const auto bits=static_cast<std::uint64_t>(value.value);
    if (value.value < 0) out << '-';
    out << "0x" << std::hex << (value.value<0 ? std::uint64_t{0}-bits : bits) << std::dec;
}

inline void label(std::ostream& out, std::string_view name, std::string_view comment) {
    out << name << ':';
    if (!comment.empty()) out << "  /// " << comment;
    out << '\n';
}

inline void offset(std::ostream& out, const register_offset& value, bool force) {
    value.base.range.part(value.offset);
    out << value.base.name;
    if (force || value.offset) out << '+' << value.offset;
}

inline void instruction(std::ostream& out, const assembly_instruction& instruction,
    const reference_node_style& node_style, const reference_render_style& style) {
    if (!node_style.operands.empty() && node_style.operands.size()!=instruction.operands.size())
        throw std::invalid_argument("reference style operand count");
    std::ostringstream line;
    line.imbue(std::locale::classic());
    line << instruction.opcode;
    for (std::size_t i=0;i<instruction.operands.size();++i) {
        line << (i ? ", " : " ");
        const auto& operand=instruction.operands[i];
        const auto format=node_style.operands.empty() ? reference_operand{} : node_style.operands[i];
        if (const auto* symbolic=std::get_if<symbolic_register>(&format)) {
            const auto* reg=std::get_if<register_operand>(&operand);
            const auto& ref=symbolic->reference;
            ref.base.range.part(ref.offset);
            const auto extra=symbolic->extra_offset.value_or(0);
            if (extra>=ref.base.range.width-ref.offset || symbolic->additional_zero_terms>3)
                throw std::invalid_argument("reference register expression");
            const auto offset=ref.offset+extra;
            const auto base=ref.base.range.part(offset);
            if (!reg || reg->bank!=base.bank || reg->first!=base.first ||
                reg->width>ref.base.range.width-offset ||
                (symbolic->extra_offset && reg->width>1 && !symbolic->range_end_from_start))
                throw std::invalid_argument("reference alias does not match the assigned register");
            reg->validate();
            const auto expression=[&] {
                line << ref.base.name;
                if (symbolic->explicit_base_zero) line << "+0";
                for (unsigned i=0;i<symbolic->additional_zero_terms;++i) line << "+0";
                if (ref.offset || symbolic->spell_zero_offset.value_or(reg->width>1)) line << '+' << ref.offset;
                if (symbolic->extra_offset) line << '+' << extra;
            };
            line << (reg->bank==operand_bank::scalar?'s':'v') << '[';
            expression();
            if (reg->width>1) {
                line << ':';
                if (symbolic->range_end_from_start) {
                    expression();
                    line << '+' << reg->width-1;
                } else {
                    line << ref.base.name << (symbolic->explicit_base_zero ? "+0" : "") << '+'
                        << (offset+reg->width-1);
                }
            }
            line << ']';
        } else if (const auto* spelling=std::get_if<bracket_register>(&format)) {
            const auto* reg=std::get_if<register_operand>(&operand);
            if (!reg || reg->width!=1) throw std::invalid_argument("expected a single bracketed register");
            reg->validate();
            line << (reg->bank==operand_bank::scalar?'s':'v') << '[' << reg->first
                << (spelling->spell_zero_offset ? "+0" : "") << ']';
        } else if (const auto* immediate=std::get_if<symbolic_integer>(&format)) {
            const auto* number=std::get_if<std::int64_t>(&operand);
            if (!number || *number!=immediate->value || immediate->name.empty())
                throw std::invalid_argument("reference symbol does not match the assigned integer");
            line << immediate->name;
        } else if (const auto* base=std::get_if<integer_style>(&format)) {
            const auto* value=std::get_if<std::int64_t>(&operand);
            if (!value) throw std::invalid_argument("reference integer style on a non-integer operand");
            integer(line, {*value, *base});
        } else {
            std::visit([&](const auto& item){ line << item; }, operand);
        }
    }
    if (node_style.memory_offset) {
        const auto [offset, offen, cache]=*node_style.memory_offset;
        if (offen) line << " offen";
        line << " offset:" << offset;
        switch (cache) {
        case reference_memory_cache::none:
            break;
        case reference_memory_cache::cdna_nt:
            if (!instruction.opcode.starts_with("buffer_store_"))
                throw std::invalid_argument("CDNA non-temporal modifier requires a buffer store");
            line << " nt";
            break;
        default:
            throw std::invalid_argument("invalid reference memory cache modifier");
        }
    }
    if (node_style.modifier) std::visit([&](const auto& modifier) {
        using item_type=std::decay_t<decltype(modifier)>;
        if constexpr (std::is_same_v<item_type, reference_source_word>)
            line << " src0_sel:WORD_" << (modifier==reference_source_word::low ? 0 : 1);
        else if constexpr (std::is_same_v<item_type, reference_packed_high_select>)
            line << " op_sel_hi:[" << int(modifier.lanes[0]) << ',' << int(modifier.lanes[1])
                 << ',' << int(modifier.lanes[2]) << ']';
        else {
            if (instruction.opcode!="v_mov_b32" || modifier.lanes==0 || modifier.lanes>15)
                throw std::invalid_argument("invalid DPP row shift");
            line << " row_shr:" << modifier.lanes << " bound_ctrl:0";
        }
    }, *node_style.modifier);
    const auto text=line.str();
    out << text;
    if (!node_style.comment.empty()) {
        const auto padding=style.instruction_comment_column>text.size()
            ? style.instruction_comment_column-text.size():1;
        out << std::string(padding, ' ') << "// " << node_style.comment;
    }
    out << '\n';
}

inline void section(std::ostream& out, const reference_heading& value, const reference_render_style&) {
    out << '\n';
    banner(out, "Begin Kernel");
    emit_target_directive(out, value.target);
    out << ".text\n.protected " << value.symbol << "\n.globl " << value.symbol
        << "\n.p2align " << value.text_alignment << "\n.type " << value.symbol
        << ",@function\n.section .rodata,#alloc\n.p2align " << value.descriptor_alignment << '\n';
}

inline void section(std::ostream& out, const reference_config& value, const reference_render_style&) {
    out << ".text\n/* Num VGPR   =" << value.usage.vector << " */\n"
        << "/* Num AccVGPR=" << value.usage.accumulator_count << " */\n"
        << "/* Num SGPR   =" << value.usage.scalar << " */\n\n";
    banner(out, "Optimizations and Config:");
    out << "/* ThreadTile= " << value.thread_tile[0] << " x " << value.thread_tile[1] << " */\n"
        << "/* SubGroup= " << value.subgroup[0] << " x " << value.subgroup[1] << " */\n"
        << "/* VectorWidthA=" << value.vector_width[0] << " */\n"
        << "/* VectorWidthB=" << value.vector_width[1] << " */\n"
        << "/* GlobalReadVectorWidthA=" << value.global_read_width[0]
            << ", GlobalReadVectorWidthB=" << value.global_read_width[1] << " */\n"
        << "/* DirectToLdsA=" << python_boolean(value.direct_to_lds[0]) << " */\n"
        << "/* DirectToLdsB=" << python_boolean(value.direct_to_lds[1]) << " */\n"
        << "/* UseSgprForGRO=" << python_boolean(value.scalar_global_read_offsets) << " */\n";
}

inline void section(std::ostream& out, const reference_declarations& value, const reference_render_style&) {
    out << value.text;
}

inline void section(std::ostream& out, const reference_label& value, const reference_render_style&) {
    label(out, value.name, value.comment);
}

inline void section(std::ostream& out, const reference_alias& value, const reference_render_style&) {
    out << ".set " << value.name << ", ";
    std::visit([&](const auto& assignment) {
        using item_type=std::decay_t<decltype(assignment)>;
        if constexpr(std::is_same_v<item_type, register_operand>) {
            assignment.validate();
            out << assignment.first;
        } else if constexpr(std::is_same_v<item_type, register_offset>) {
            offset(out, assignment, true);
        } else {
            integer(out, assignment);
        }
    }, value.assignment);
    out << '\n';
}

inline void section(std::ostream& out, const reference_instructions& value, const reference_render_style& style) {
    const auto& nodes=value.sequence.nodes();
    if (!value.styles.empty() && value.styles.size()!=nodes.size())
        throw std::invalid_argument("reference style instruction count");
    const reference_node_style default_style{};
    for (std::size_t i=0;i<nodes.size();++i) {
        const auto& node_style=value.styles.empty() ? default_style:value.styles[i];
        if (const auto* item=std::get_if<assembly_instruction>(&nodes[i]))
            instruction(out, *item, node_style, style);
        else
            label(out, std::get<assembly_label>(nodes[i]).name, node_style.comment);
    }
}

inline void section(std::ostream& out, const reference_comment& value, const reference_render_style&) {
    out << std::string(value.indentation, ' ');
    if (value.style==reference_comment_style::line) out << "// " << value.text << '\n';
    else out << "/* " << value.text << " */\n";
}

inline void section(std::ostream& out, const reference_banner& value, const reference_render_style&) {
    banner(out, value.title);
}

inline void section(std::ostream& out, reference_alignment value, const reference_render_style&) {
    if (!value.bytes || (value.bytes & (value.bytes-1))) throw std::invalid_argument("reference alignment");
    out << ".align " << value.bytes << '\n';
}

inline void section(std::ostream& out, reference_alias_undef value, const reference_render_style&) {
    out << ".set " << value.name << ", UNDEF\n";
}

inline void section(std::ostream& out, reference_blank, const reference_render_style&) {
    out << '\n';
}

inline void section(std::ostream& out, const reference_srd_upper_word& value, const reference_render_style& style) {
    struct field { std::string_view name; unsigned width; };
    constexpr field fields[]={
        {"dst_sel_x", 3}, {"dst_sel_y", 3}, {"dst_sel_z", 3}, {"dst_sel_w", 3},
        {"num_format", 3}, {"data_format", 4}, {"user_vm_enable", 1}, {"user_vm_mode", 1},
        {"index_stride", 2}, {"add_tid_enable", 1}, {"_unusedA", 3}, {"nv", 1}, {"_unusedB", 2}, {"type", 2},
    };
    out << divider;
    named_banner_line(out, "Bits 127:96 of SRD.");
    std::ostringstream hex;
    hex.imbue(std::locale::classic());
    hex << "hex: ";
    integer(hex, {value.bits, integer_style::hexadecimal});
    named_banner_line(out, hex.str());
    unsigned offset=0;
    for (const auto& field:fields) {
        const auto mask=(std::uint32_t{1}<<field.width)-1;
        const auto bits=(value.bits>>offset)&mask;
        named_banner_line(out, std::string(field.name)+" ("+std::to_string(field.width)+"b): "+std::to_string(bits));
        offset+=field.width;
    }
    out << divider;
    section(out, reference_alias{"Srd127_96", reference_integer{value.bits, integer_style::hexadecimal}}, style);
}
}

inline std::string render_reference_assembly(const kernel_assembly& kernel, const reference_render_style& style={}) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    for (const auto& part:kernel.sections)
        std::visit([&](const auto& item){ reference_detail::section(out, item, style); }, part);
    return out.str();
}
}
