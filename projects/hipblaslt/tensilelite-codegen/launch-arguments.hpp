// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <array>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string_view>

namespace tensilelite::codegen {

enum class Value { U32, U64, F32, F16Pointer, F32Pointer, VoidPointer, BF16Pointer, FP8FnuzPointer };
struct Argument { std::string_view name; Value type; };
constexpr unsigned bytes(Value type) {
    switch(type) {
    case Value::U32: case Value::F32: return 4;
    case Value::U64: case Value::F16Pointer: case Value::F32Pointer: case Value::VoidPointer: case Value::BF16Pointer: case Value::FP8FnuzPointer: return 8;
    }
    throw std::invalid_argument("unsupported value type");
}
constexpr bool pointer(Value type) {
    return type == Value::F16Pointer || type == Value::F32Pointer ||
           type == Value::VoidPointer || type == Value::BF16Pointer || type == Value::FP8FnuzPointer;
}
struct Slot { Argument argument; unsigned offset; };

struct layout_view {
    std::span<const Slot> slots;
    unsigned payload_bytes,segment_bytes,segment_alignment;
};

template<std::size_t N> struct Layout {
    std::array<Slot,N> slots;
    unsigned payload_bytes;
    unsigned segment_bytes;
    unsigned segment_alignment;
    constexpr operator layout_view() const {
        return {slots,payload_bytes,segment_bytes,segment_alignment};
    }
    constexpr Slot find(std::string_view name) const {
        for (const auto& slot: slots) if (slot.argument.name == name) return slot;
        throw std::invalid_argument("unknown argument");
    }
};
constexpr void validate_argument_layout(layout_view layout) {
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
template<std::size_t FieldCount>
constexpr Layout<FieldCount> make_packed_launch_argument_layout(
    const std::array<Argument, FieldCount>& fields) {
    Layout<FieldCount> layout{};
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

enum class ArgumentMetadataStyle { Compact, Reference };

inline void metadata_key(std::ostream& out,std::string_view key,std::size_t value_column=0) {
    constexpr std::string_view spaces="                                ";
    const auto padding=value_column>key.size()?value_column-key.size():1;
    out<<key<<spaces.substr(0,padding);
}

inline void argument_metadata(std::ostream& out,const auto& layout,
                              ArgumentMetadataStyle style=ArgumentMetadataStyle::Compact) {
    validate_argument_layout(layout);
    const bool reference=style==ArgumentMetadataStyle::Reference;
    if(reference) {
        for(const auto& slot:layout.slots) {
            const auto name=slot.argument.name;
            const auto plain=[](char c) {
                return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c==' ';
            };
            if(name.front()==' ' || name.back()==' ' || !std::ranges::all_of(name,plain))
                throw std::invalid_argument("reference argument metadata name");
        }
    }
    const auto property=[&](std::string_view key,const auto& value) {
        metadata_key(out,key,reference?26:0);
        out<<value<<'\n';
    };
    out<<"    .args:\n";
    for(const auto& slot:layout.slots) {
        const auto type=slot.argument.type;
        metadata_key(out,"      - .name:",reference?26:0);
        if(reference) out<<slot.argument.name<<'\n';
        else out<<'\''<<slot.argument.name<<"'\n";
        property("        .size:",bytes(type));
        property("        .offset:",slot.offset);
        property("        .value_kind:",pointer(type)?"global_buffer":"by_value");
        property("        .value_type:",type==Value::F16Pointer?"f16":type==Value::BF16Pointer?"bf16":
                                        type==Value::FP8FnuzPointer?"fp8":type==Value::VoidPointer?"void":
                                        type==Value::F32Pointer||type==Value::F32?"f32":
                                        type==Value::U64?"u64":"u32");
        if(pointer(type)) property("        .address_space:","generic");
    }
}

}
