// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "grouped-arguments.hpp"

#include <limits>

namespace tensilelite::codegen {

enum class ExternalField {
    m,n,batch_count,k,d,c,a,b,strides_d,strides_c,strides_a,strides_b,alpha,beta,
    scale_alpha_vector,bias,bias_type,stride_bias,activation_alpha,activation_beta,activation_type,count
};

struct ExternalRecordLayout {
    unsigned stride;
    std::array<Slot,static_cast<std::size_t>(ExternalField::count)> slots;

    constexpr Slot field(ExternalField field) const {
        return slots.at(static_cast<std::size_t>(field));
    }

    constexpr void validate() const {
        constexpr std::array widths{4u,4u,4u,4u,8u,8u,8u,8u,8u,8u,8u,8u,4u,4u,8u,8u,4u,4u,4u,4u,4u};
        static_assert(widths.size()==static_cast<std::size_t>(ExternalField::count));
        if(stride%4)
            throw std::invalid_argument("external record stride must be a multiple of a dword");
        unsigned end=0;
        for(std::size_t i=0;i<slots.size();++i) {
            const auto slot=slots[i];
            if(bytes(slot.argument.type)!=widths[i] || slot.offset%4 ||
               slot.offset<end || slot.offset>stride || widths[i]>stride-slot.offset)
                throw std::invalid_argument("invalid external record field width, range or order");
            if(i<4 && slot.offset!=4*i)
                throw std::invalid_argument("external record dimensions must occupy the first four dwords");
            end=slot.offset+widths[i];
        }
    }

    constexpr std::uint64_t field_address(unsigned index, ExternalField argument) const {
        validate();
        const auto offset=std::uint64_t(index)*stride;
        if(offset>std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("external record index exceeds the 32-bit address offset");
        return offset+field(argument).offset;
    }
};

struct ExternalDestination { Reg reg; std::string_view alias{}; };

struct ExternalLoadRegisters {
    Reg record_base, index_scratch;
    ExternalDestination d, c, a, b, strides_d, strides_c, strides_a, strides_b, alpha;
    Reg beta;
};

inline void validate_external_registers(const GroupedSelection& selection, Reg external_records,
                                        const ExternalLoadRegisters& r) {
    const auto overlaps=[](Reg lhs,Reg rhs) {
        return lhs.first<rhs.first+rhs.width && rhs.first<lhs.first+lhs.width;
    };
    const auto live=std::array{external_records,selection.problem_index,selection.local_workgroup,
        selection.dimensions,r.d.reg,r.c.reg,r.a.reg,r.b.reg,r.strides_d.reg,r.strides_c.reg,
        r.strides_a.reg,r.strides_b.reg,r.alpha.reg,r.beta};
    constexpr std::array widths{2u,1u,1u,4u,2u,2u,2u,2u,2u,2u,2u,2u,1u,1u};
    for(std::size_t i=0;i<live.size();++i) {
        const auto reg=live[i];
        reg.validate();
        if(reg.bank!=Bank::Scalar || reg.width!=widths[i] || reg.first%reg.width)
            throw std::invalid_argument("external record load register shape");
        for(std::size_t j=0;j<i;++j)
            if(overlaps(reg,live[j]))
                throw std::invalid_argument("overlapping external record load registers");
    }
    r.record_base.validate();
    r.index_scratch.validate();
    if(r.record_base.bank!=Bank::Scalar || r.record_base.width!=2 || r.record_base.first%2 ||
       r.index_scratch.bank!=Bank::Scalar || r.index_scratch.width!=1 ||
       overlaps(r.record_base,r.index_scratch))
        throw std::invalid_argument("external record address register shape");
    for(std::size_t i=0;i<live.size();++i) {
        if((i!=0 || r.record_base.first!=external_records.first) && overlaps(r.record_base,live[i]))
            throw std::invalid_argument("external record base overlaps a live register");
        if((i!=1 || r.index_scratch.first!=selection.problem_index.first) && overlaps(r.index_scratch,live[i]))
            throw std::invalid_argument("external record offset overlaps a live register");
    }
}

inline RoutedArguments emit_external_arguments(const GroupedSelection& selection, Reg external_records,
    const ExternalRecordLayout& layout, const ExternalLoadRegisters& r, const GroupedRouteNames& names) {
    layout.validate();
    validate_external_registers(selection,external_records,r);
    using Field=ExternalField;
    using Number=std::int64_t;
    const auto base=r.record_base;
    const auto dimensions=selection.dimensions;
    const ReferenceRegister addr{names.table_base}, addr_hi{names.table_base,1};
    const auto remaining_index=r.index_scratch.first==selection.problem_index.first
        ? std::nullopt : std::optional{selection.problem_index};
    RoutedArguments result{{},{},ArgumentRoute::GroupedExternal,selection.local_workgroup,base,
        remaining_index,{
            dimensions.part(0),dimensions.part(1),dimensions.part(2),dimensions.part(3),
            r.a.reg,r.b.reg,r.c.reg,r.d.reg,r.alpha.reg,r.beta,
            r.strides_a.reg.part(0),r.strides_a.reg.part(1),
            r.strides_b.reg.part(0),r.strides_b.reg.part(1),
            r.strides_c.reg.part(0),r.strides_c.reg.part(1),
            r.strides_d.reg.part(0),r.strides_d.reg.part(1)},
        std::nullopt};
    auto& p=result.instructions;
    p.label(names.external_load);
    p.emit("s_mul_i32",{r.index_scratch,selection.problem_index,Number(layout.stride)},{
        .before="/* Grouped Gemm: offset address from args_start to gemm_start */\n"});
    if(base.first!=external_records.first)
        p.emit("s_mov_b64",{base,external_records},{.operands={addr}});
    p.emit("s_add_u32",{base.part(0),base.part(0),r.index_scratch},{.operands={addr,addr}});
    p.emit("s_addc_u32",{base.part(1),base.part(1),Number(0)},{.operands={addr_hi,addr_hi}});

    const auto append_load=[&](Slot slot,Reg destination,ReferenceFormat format) {
        const auto load=load_argument(slot,destination,base);
        const auto& op=std::get<Instruction>(load.nodes().front());
        p.emit(op.opcode,{op.operands[0],op.operands[1],op.operands[2]},std::move(format));
    };
    const std::array loads{
        std::pair{Field::d,r.d},std::pair{Field::c,r.c},std::pair{Field::a,r.a},std::pair{Field::b,r.b},
        std::pair{Field::strides_d,r.strides_d},std::pair{Field::strides_c,r.strides_c},
        std::pair{Field::strides_a,r.strides_a},std::pair{Field::strides_b,r.strides_b},
        std::pair{Field::alpha,r.alpha}};
    for(const auto& [field,destination]:loads) {
        ReferenceOperand alias;
        if(!destination.alias.empty())
            alias=ReferenceRegister{std::string(destination.alias)};
        append_load(layout.field(field),destination.reg,{.operands={alias,addr,HexImmediate{}}});
    }
    const auto beta=layout.field(Field::beta);
    append_load(beta,r.beta,{.before="// Read Beta\n",.comment="// "+std::to_string(beta.offset),
                            .operands={{},addr}});
    p.label(names.loaded);
    result.join.label(names.route_join);
    return result;
}

}
