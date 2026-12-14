// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "launch-arguments.hpp"
#include <array>
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <ostream>
#include <sstream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <type_traits>
#include <vector>

namespace tensilelite::codegen {
inline constexpr unsigned kPrototypeRegisterBound=128;
enum class Bank { Scalar, Vector };
struct Reg {
    Bank bank; unsigned first; unsigned width=1;
    constexpr void validate() const {
        if(!width || width>kPrototypeRegisterBound || first>kPrototypeRegisterBound-width)
            throw std::invalid_argument("prototype register bound");
    }
    Reg part(unsigned position) const {
        validate();
        if(position>=width) throw std::out_of_range("register component");
        return {bank,first+position,1};
    }
};
inline std::ostream& operator<<(std::ostream& out,Reg reg) {
    const char p=reg.bank==Bank::Scalar?'s':'v';
    reg.validate();
    if(reg.width==1) return out<<p<<reg.first;
    return out<<p<<'['<<reg.first<<':'<<reg.first+reg.width-1<<']';
}
inline constexpr Reg s(unsigned first,unsigned width=1) { return {Bank::Scalar,first,width}; }
inline constexpr Reg v(unsigned first,unsigned width=1) { return {Bank::Vector,first,width}; }
struct RegionEffects {
    std::vector<Reg> register_writes;
    bool writes_vcc,writes_scc,writes_exec;
    unsigned accumulator_first,accumulator_count;
    bool reads_global,writes_global;
};
using Operand=std::variant<Reg,std::int64_t,std::string>;
struct Instruction {
    std::string opcode;
    std::vector<Operand> operands;
};
struct Label { std::string name; };
using Node=std::variant<Instruction,Label>;
class Sequence {
    std::vector<Node> nodes_;
public:
    void emit(std::string_view opcode,std::initializer_list<Operand> operands={}) {
        nodes_.emplace_back(Instruction{std::string(opcode),operands});
    }
    void label(std::string name) { nodes_.emplace_back(Label{std::move(name)}); }
    void append(const Sequence& other) {
        if(this==&other) throw std::invalid_argument("sequence cannot append itself");
        nodes_.insert(nodes_.end(),other.nodes_.begin(),other.nodes_.end());
    }
    const std::vector<Node>& nodes() const { return nodes_; }
    friend std::ostream& operator<<(std::ostream& out,const Sequence& sequence) {
        for(const auto& node:sequence.nodes_) std::visit([&](const auto& item) {
            using T=std::decay_t<decltype(item)>;
            if constexpr(std::is_same_v<T,Label>) out<<item.name<<":\n";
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
constexpr void validate_argument_load(Slot slot,Reg destination,Reg kernarg) {
    destination.validate(); kernarg.validate();
    if(destination.bank!=Bank::Scalar || destination.width!=bytes(slot.argument.type)/4
       || kernarg.bank!=Bank::Scalar || kernarg.width!=2)
        throw std::invalid_argument("argument-load register shape");
    if(kernarg.first%2 || (destination.first<kernarg.first+2 && kernarg.first<destination.first+destination.width))
        throw std::invalid_argument("argument load base alignment or destination overlap");
    if(destination.width==2 && destination.first%2)
        throw std::invalid_argument("scalar pair alignment");
}
inline Sequence load_argument(Slot slot,Reg destination,Reg kernarg) {
    validate_argument_load(slot,destination,kernarg);
    Sequence out;
    out.emit(destination.width==1?"s_load_dword":"s_load_dwordx2",
             {destination,kernarg,std::int64_t(slot.offset)});
    return out;
}
struct AddressTerm { Reg coordinate; Reg stride; };
inline Sequence tensor_address(Reg destination,Reg base,
                               std::initializer_list<AddressTerm> terms,
                               unsigned element_bytes,Reg scratch) {
    destination.validate(); base.validate(); scratch.validate();
    if(destination.bank!=Bank::Vector || destination.width!=2 ||
       base.bank!=Bank::Scalar || base.width!=2 ||
       scratch.bank!=Bank::Vector || scratch.width!=2 ||
       (element_bytes!=2 && element_bytes!=4))
        throw std::invalid_argument("tensor address register shape");
    if(destination.first < scratch.first+2 && scratch.first < destination.first+2)
        throw std::invalid_argument("tensor address scratch overlaps destination");
    for(const auto& term: terms) {
        term.coordinate.validate(); term.stride.validate();
        if(term.coordinate.bank!=Bank::Vector || term.coordinate.width!=1 ||
           term.stride.bank!=Bank::Scalar || term.stride.width!=1)
            throw std::invalid_argument("tensor address term register shape");
        const auto coordinate=term.coordinate.first;
        if((coordinate>=destination.first && coordinate<destination.first+2) ||
           (coordinate>=scratch.first && coordinate<scratch.first+2))
            throw std::invalid_argument("tensor address clobbers input coordinate");
    }
    Sequence out;
    out.emit("v_mov_b32",{destination.part(0),std::int64_t(0)});
    out.emit("v_mov_b32",{destination.part(1),std::int64_t(0)});
    for(const auto& term: terms) {
        if(term.coordinate.bank!=Bank::Vector || term.coordinate.width!=1 ||
           term.stride.bank!=Bank::Scalar || term.stride.width!=1)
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
inline Sequence flat_load(Reg destination,Reg address,unsigned element_bytes) {
    destination.validate(); address.validate();
    if(destination.bank!=Bank::Vector || destination.width!=1 ||
       address.bank!=Bank::Vector || address.width!=2 ||
       (element_bytes!=2 && element_bytes!=4))
        throw std::invalid_argument("flat load register shape");
    Sequence out;
    out.emit(element_bytes==2?"flat_load_ushort":"flat_load_dword",{destination,address});
    return out;
}
inline Sequence flat_store(Reg address,Reg source) {
    address.validate(); source.validate();
    if(source.bank!=Bank::Vector || source.width!=1 ||
       address.bank!=Bank::Vector || address.width!=2)
        throw std::invalid_argument("flat store register shape");
    Sequence out;
    out.emit("flat_store_dword",{address,source});
    return out;
}

}
