// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <type_traits>
#include <vector>

namespace tensilelite::codegen {
enum class argument_type { u32, u64, f32, f16_pointer, f32_pointer, void_pointer };
struct launch_argument { std::string_view name; argument_type type; };
constexpr unsigned bytes(argument_type type) {
    switch(type) {
    case argument_type::u32: case argument_type::f32: return 4;
    case argument_type::u64: case argument_type::f16_pointer: case argument_type::f32_pointer: case argument_type::void_pointer: return 8;
    }
    throw std::invalid_argument("unsupported value type");
}
constexpr bool pointer(argument_type type) {
    return type == argument_type::f16_pointer || type == argument_type::f32_pointer || type == argument_type::void_pointer;
}
struct argument_slot { launch_argument argument; unsigned offset; };
template<std::size_t slot_count> struct argument_layout {
    std::array<argument_slot,slot_count> slots;
    unsigned payload_bytes;
    unsigned segment_bytes;
    unsigned segment_alignment;
    constexpr argument_slot find(std::string_view name) const {
        for (const auto& slot: slots) if (slot.argument.name == name) return slot;
        throw std::invalid_argument("unknown argument");
    }
};
template<std::size_t slot_count> constexpr void validate_argument_layout(const argument_layout<slot_count>& layout) {
    if(layout.segment_alignment<8 || (layout.segment_alignment&(layout.segment_alignment-1)) ||
       layout.segment_bytes%layout.segment_alignment || layout.payload_bytes>layout.segment_bytes)
        throw std::invalid_argument("kernel argument segment");
    unsigned cursor=0;
    for(std::size_t i=0;i<layout.slots.size();++i) {
        const auto& slot=layout.slots[i];
        const auto name=slot.argument.name;
        if(name.empty()) throw std::invalid_argument("kernel argument name");
        for(char c:name)
            if(c<32 || c>126 || c=='\'') throw std::invalid_argument("kernel argument name");
        for(std::size_t j=0;j<i;++j)
            if(layout.slots[j].argument.name==name) throw std::invalid_argument("duplicate kernel argument");
        if(slot.offset!=cursor || bytes(slot.argument.type)>layout.payload_bytes-cursor)
            throw std::invalid_argument("kernel argument slots");
        cursor+=bytes(slot.argument.type);
    }
    if(cursor!=layout.payload_bytes) throw std::invalid_argument("kernel argument payload");
}
template<std::size_t field_count>
constexpr argument_layout<field_count> make_packed_launch_argument_layout(
    const std::array<launch_argument, field_count>& fields) {
    argument_layout<field_count> layout{};
    unsigned next_offset = 0;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        layout.slots[i] = {fields[i], next_offset};
        next_offset += bytes(fields[i].type);
    }
    layout.payload_bytes = next_offset;
    layout.segment_alignment = 8;
    layout.segment_bytes = (next_offset + 7u) & ~7u;
    validate_argument_layout(layout);
    return layout;
}

inline constexpr unsigned prototype_register_bound=128;
enum class operand_bank { scalar, vector };

// Distinguish the first register from the number of registers in a range.
enum class register_index : unsigned {};
enum class register_count : unsigned {};

// A contiguous range in one register bank used as an instruction operand.
struct register_operand {
    operand_bank bank; unsigned first; unsigned width=1;
    constexpr void validate() const {
        if(!width || width>prototype_register_bound || first>prototype_register_bound-width)
            throw std::invalid_argument("prototype register bound");
    }
    register_operand part(unsigned position) const {
        validate();
        if(position>=width) throw std::out_of_range("register component");
        return {.bank=bank,.first=first+position,.width=1};
    }
};
inline std::ostream& operator<<(std::ostream& out,register_operand reg) {
    const char p=reg.bank==operand_bank::scalar?'s':'v';
    reg.validate();
    if(reg.width==1) return out<<p<<reg.first;
    return out<<p<<'['<<reg.first<<':'<<reg.first+reg.width-1<<']';
}
inline constexpr register_operand make_scalar_register_operand(
    register_index first, register_count count=register_count{1}) {
    return {.bank=operand_bank::scalar,.first=static_cast<unsigned>(first),.width=static_cast<unsigned>(count)};
}
inline constexpr register_operand make_vector_register_operand(
    register_index first, register_count count=register_count{1}) {
    return {.bank=operand_bank::vector,.first=static_cast<unsigned>(first),.width=static_cast<unsigned>(count)};
}
struct region_effects {
    std::vector<register_operand> register_writes;
    bool writes_vcc,writes_scc,writes_exec;
    unsigned accumulator_first,accumulator_count;
    bool reads_global,writes_global;
};
using instruction_operand=std::variant<register_operand,std::int64_t,std::string>;
struct assembly_instruction {
    std::string opcode;
    std::vector<instruction_operand> operands;
};
struct assembly_label { std::string name; };
using node=std::variant<assembly_instruction,assembly_label>;
class instruction_sequence {
    std::vector<node> nodes_;
public:
    void emit(assembly_instruction instruction) {
        nodes_.emplace_back(std::move(instruction));
    }
    void emit(std::string_view opcode,std::initializer_list<instruction_operand> operands={}) {
        emit(assembly_instruction{std::string(opcode),operands});
    }
    void label(std::string name) { nodes_.emplace_back(assembly_label{std::move(name)}); }
    void append(const instruction_sequence& other) {
        if(this==&other) throw std::invalid_argument("sequence cannot append itself");
        nodes_.insert(nodes_.end(),other.nodes_.begin(),other.nodes_.end());
    }
    const std::vector<node>& nodes() const { return nodes_; }
    friend std::ostream& operator<<(std::ostream& out,const instruction_sequence& sequence) {
        for(const auto& node:sequence.nodes_) std::visit([&](const auto& item) {
            using node_type=std::decay_t<decltype(item)>;
            if constexpr(std::is_same_v<node_type,assembly_label>) out<<item.name<<":\n";
            else {
                out<<"  "<<item.opcode;
                for(std::size_t i=0; i<item.operands.size(); ++i) {
                    out<<(i?", ":" ");
                    std::visit([&](const auto& operand) { out<<operand; },item.operands[i]);
                }
                out<<'\n';
            }
        },node);
        return out;
    }
};
constexpr void validate_argument_load(argument_slot slot,register_operand destination,register_operand kernarg) {
    destination.validate(); kernarg.validate();
    if(destination.bank!=operand_bank::scalar || destination.width!=bytes(slot.argument.type)/4
       || kernarg.bank!=operand_bank::scalar || kernarg.width!=2)
        throw std::invalid_argument("argument-load register shape");
    if(kernarg.first%2 || (destination.first<kernarg.first+2 && kernarg.first<destination.first+destination.width))
        throw std::invalid_argument("argument load base alignment or destination overlap");
    if(destination.width==2 && destination.first%2)
        throw std::invalid_argument("scalar pair alignment");
}
inline instruction_sequence load_argument(argument_slot slot,register_operand destination,register_operand kernarg) {
    validate_argument_load(slot,destination,kernarg);
    instruction_sequence out;
    out.emit(destination.width==1?"s_load_dword":"s_load_dwordx2",
             {destination,kernarg,std::int64_t(slot.offset)});
    return out;
}
enum class declaration_style { probe, tensile };

inline void metadata_value(std::ostream& out, std::string_view key, const auto& value,
                           std::size_t column=0) {
    out << key << ':' << std::string(column>key.size()+1 ? column-key.size()-1:1,' ')
        << value << '\n';
}

inline void argument_metadata(std::ostream& out,const auto& layout,
                              declaration_style style=declaration_style::probe) {
    validate_argument_layout(layout);
    out << "    .args:\n";
    const bool reference=style==declaration_style::tensile;
    const auto column=reference ? 26u:0u;
    for (const auto& slot:layout.slots) {
        const auto type=slot.argument.type;
        const auto name=slot.argument.name;
        constexpr std::string_view letters="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_";
        const bool plain=reference && letters.find(name.front())!=letters.npos && name.back()!=' ' &&
            name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789 ")==name.npos;
        metadata_value(out,"      - .name",plain ? std::string(name):"'" + std::string(name) + "'",column);
        metadata_value(out,"        .size",bytes(type),column);
        metadata_value(out,"        .offset",slot.offset,column);
        metadata_value(out,"        .value_kind",pointer(type) ? "global_buffer":"by_value",column);
        metadata_value(out,"        .value_type",type==argument_type::f16_pointer ? "f16":
            type==argument_type::void_pointer ? "void":type==argument_type::f32_pointer || type==argument_type::f32 ? "f32":
            type==argument_type::u64 ? "u64":"u32",column);
        if (pointer(type)) metadata_value(out,"        .address_space","generic",column);
    }
}
struct address_term { register_operand coordinate; register_operand stride; };
inline instruction_sequence tensor_address(register_operand destination,register_operand base,
                               std::initializer_list<address_term> terms,
                               unsigned element_bytes,register_operand scratch) {
    destination.validate(); base.validate(); scratch.validate();
    if(destination.bank!=operand_bank::vector || destination.width!=2 ||
       base.bank!=operand_bank::scalar || base.width!=2 ||
       scratch.bank!=operand_bank::vector || scratch.width!=2 ||
       (element_bytes!=2 && element_bytes!=4))
        throw std::invalid_argument("tensor address register shape");
    if(destination.first < scratch.first+2 && scratch.first < destination.first+2)
        throw std::invalid_argument("tensor address scratch overlaps destination");
    for(const auto& term: terms) {
        term.coordinate.validate(); term.stride.validate();
        if(term.coordinate.bank!=operand_bank::vector || term.coordinate.width!=1 ||
           term.stride.bank!=operand_bank::scalar || term.stride.width!=1)
            throw std::invalid_argument("tensor address term register shape");
        const auto coordinate=term.coordinate.first;
        if((coordinate>=destination.first && coordinate<destination.first+2) ||
           (coordinate>=scratch.first && coordinate<scratch.first+2))
            throw std::invalid_argument("tensor address clobbers input coordinate");
    }
    instruction_sequence out;
    out.emit("v_mov_b32",{destination.part(0),std::int64_t(0)});
    out.emit("v_mov_b32",{destination.part(1),std::int64_t(0)});
    for(const auto& term: terms) {
        if(term.coordinate.bank!=operand_bank::vector || term.coordinate.width!=1 ||
           term.stride.bank!=operand_bank::scalar || term.stride.width!=1)
            throw std::invalid_argument("tensor address term register shape");
        out.emit("v_mul_lo_u32",{scratch.part(0),term.stride,term.coordinate});
        out.emit("v_mul_hi_u32",{scratch.part(1),term.stride,term.coordinate});
        out.emit("v_add_co_u32",{destination.part(0),std::string("vcc"),destination.part(0),scratch.part(0)});
        out.emit("v_addc_co_u32",{destination.part(1),std::string("vcc"),destination.part(1),scratch.part(1),std::string("vcc")});
    }
    out.emit("v_lshlrev_b64",{destination,std::int64_t(element_bytes==2?1:2),destination});
    out.emit("v_mov_b32",{scratch.part(1),base.part(1)});
    out.emit("v_add_co_u32",{destination.part(0),std::string("vcc"),base.part(0),destination.part(0)});
    out.emit("v_addc_co_u32",{destination.part(1),std::string("vcc"),scratch.part(1),destination.part(1),std::string("vcc")});
    return out;
}
inline instruction_sequence flat_load(register_operand destination,register_operand address,unsigned element_bytes) {
    destination.validate(); address.validate();
    if(destination.bank!=operand_bank::vector || destination.width!=1 ||
       address.bank!=operand_bank::vector || address.width!=2 ||
       (element_bytes!=2 && element_bytes!=4))
        throw std::invalid_argument("flat load register shape");
    instruction_sequence out;
    out.emit(element_bytes==2?"flat_load_ushort":"flat_load_dword",{destination,address});
    return out;
}
inline instruction_sequence flat_store(register_operand address,register_operand source) {
    address.validate(); source.validate();
    if(source.bank!=operand_bank::vector || source.width!=1 ||
       address.bank!=operand_bank::vector || address.width!=2)
        throw std::invalid_argument("flat store register shape");
    instruction_sequence out;
    out.emit("flat_store_dword",{address,source});
    return out;
}

}
