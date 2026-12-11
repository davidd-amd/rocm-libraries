// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "kernel.hpp"
namespace tensilelite::codegen {
struct DivisionRegisters { Reg numerator,denominator,quotient,remainder,bit,bit_value,carry; };
inline Sequence divide_u32(const DivisionRegisters& r,std::string_view prefix) {
    const std::array all{r.numerator,r.denominator,r.quotient,r.remainder,r.bit,r.bit_value,r.carry};
    for(std::size_t i=0;i<all.size();++i) {
        all[i].validate();
        if(all[i].bank!=Bank::Scalar || all[i].width!=1)
            throw std::invalid_argument("division role shape");
        for(std::size_t j=0;j<i;++j)
            if(all[i].first==all[j].first) throw std::invalid_argument("division roles overlap");
    }
    const auto loop=std::string(prefix)+"_divide_loop";
    const auto subtract=std::string(prefix)+"_divide_subtract";
    const auto next=std::string(prefix)+"_divide_next";
    Sequence out;
    out.emit("s_mov_b32",{r.quotient,std::int64_t(0)});
    out.emit("s_mov_b32",{r.remainder,std::int64_t(0)});
    out.emit("s_mov_b32",{r.bit,std::int64_t(31)});
    out.label(loop);
    out.emit("s_lshr_b32",{r.bit_value,r.numerator,r.bit});
    out.emit("s_and_b32",{r.bit_value,r.bit_value,std::int64_t(1)});
    out.emit("s_lshr_b32",{r.carry,r.remainder,std::int64_t(31)});
    out.emit("s_lshl_b32",{r.remainder,r.remainder,std::int64_t(1)});
    out.emit("s_or_b32",{r.remainder,r.remainder,r.bit_value});
    out.emit("s_cmp_lg_u32",{r.carry,std::int64_t(0)});
    out.emit("s_cbranch_scc1",{subtract});
    out.emit("s_cmp_ge_u32",{r.remainder,r.denominator});
    out.emit("s_cbranch_scc0",{next});
    out.label(subtract);
    out.emit("s_sub_u32",{r.remainder,r.remainder,r.denominator});
    out.emit("s_lshl_b32",{r.bit_value,std::int64_t(1),r.bit});
    out.emit("s_or_b32",{r.quotient,r.quotient,r.bit_value});
    out.label(next);
    out.emit("s_sub_i32",{r.bit,r.bit,std::int64_t(1)});
    out.emit("s_cmp_ge_i32",{r.bit,std::int64_t(0)});
    out.emit("s_cbranch_scc1",{loop});
    return out;
}
struct FlatWorkgroups {
    Reg serial,m,n,tile_m,tile_n,batch,groups_m,groups_n;
    Reg numerator,quotient,bit,bit_value,carry;
};
inline Sequence decode_flat_workgroups(const FlatWorkgroups& r,std::string_view prefix) {
    Sequence out;
    out.emit("s_lshr_b32",{r.groups_m,r.m,std::int64_t(5)});
    out.emit("s_and_b32",{r.carry,r.m,std::int64_t(31)});
    out.emit("s_cmp_lg_u32",{r.carry,std::int64_t(0)});
    out.emit("s_addc_u32",{r.groups_m,r.groups_m,std::int64_t(0)});
    out.emit("s_lshr_b32",{r.groups_n,r.n,std::int64_t(5)});
    out.emit("s_and_b32",{r.carry,r.n,std::int64_t(31)});
    out.emit("s_cmp_lg_u32",{r.carry,std::int64_t(0)});
    out.emit("s_addc_u32",{r.groups_n,r.groups_n,std::int64_t(0)});
    out.emit("s_mov_b32",{r.numerator,r.serial});
    out.append(divide_u32({r.numerator,r.groups_m,r.quotient,r.tile_m,r.bit,r.bit_value,r.carry},std::string(prefix)+"_m"));
    out.append(divide_u32({r.quotient,r.groups_n,r.batch,r.tile_n,r.bit,r.bit_value,r.carry},std::string(prefix)+"_n"));
    return out;
}
}
