// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "entry.hpp"
#include "grouped-arguments.hpp"

namespace tensilelite::codegen {
struct BatchPrepadNames {
    std::string argument_type, a, b, skip;
};

inline ReferenceProgram emit_batch_address_prepad(const RoutedArguments& routed,
    Reg argument_type, Reg scratch, std::array<unsigned,2> padding, const BatchPrepadNames& names) {
    validate_guard_scalar(argument_type);
    validate_guard_scalar(scratch);
    const std::array bases{routed.fields.a,routed.fields.b};
    const std::array aliases{names.a,names.b};
    const auto in_pair=[](Reg reg,Reg pair) {
        return reg.first>=pair.first && reg.first-pair.first<pair.width;
    };
    if(scratch.first==argument_type.first || bases[0].first==bases[1].first)
        throw std::invalid_argument("overlapping batch pre-padding registers");
    for(const auto base:bases) {
        base.validate();
        if(base.bank!=Bank::Scalar || base.width!=2 || base.first%2 ||
           in_pair(scratch,base) || in_pair(argument_type,base))
            throw std::invalid_argument("invalid batch pre-padding base or overlap");
    }
    using Number=std::int64_t;
    ReferenceProgram program;
    program.emit("s_and_b32",{scratch,argument_type,Number(0xff)},{
        .comment="// mask ArgType domain (bits 8+ = TDM wave id)",
        .operands={{},ReferenceRegister{names.argument_type},HexImmediate{}}});
    program.emit("s_cmp_eq_u32",{scratch,Number(3)},{
        .comment="// ArgType == 3 for General Batched GEMM"});
    program.emit("s_cbranch_scc1",{names.skip});
    constexpr auto comment="// pre-pad to make room for possible pointer shift";
    for(std::size_t i=0;i<bases.size();++i) {
        const auto low=bases[i].part(0), high=bases[i].part(1);
        const ReferenceRegister low_alias{aliases[i],0,true}, high_alias{aliases[i],1};
        program.emit("s_sub_u32",{low,low,Number(padding[i])},
            {.comment=comment,.operands={low_alias,low_alias}});
        program.emit("s_subb_u32",{high,high,Number(0)},
            {.comment=comment,.operands={high_alias,high_alias}});
    }
    program.label(names.skip,{
        .comment="/// Skip pre-padding of address for pointer array case",
        .comment_column=names.skip.size()+3});
    program.trailer="\n";
    return program;
}
}
