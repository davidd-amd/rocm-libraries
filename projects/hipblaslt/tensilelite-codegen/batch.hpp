// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "entry.hpp"
namespace tensilelite::codegen {
inline Sequence pointer_array_base(Reg base,Reg byte_offset,Reg batch,Reg scratch) {
    const std::array roles{base,byte_offset,batch,scratch};
    for(std::size_t i=0;i<roles.size();++i) {
        const auto r=roles[i]; r.validate();
        if(r.bank!=Bank::Scalar || r.width!=(i==2?1u:2u) || (r.width==2 && r.first%2))
            throw std::invalid_argument("pointer-array register shape");
        for(std::size_t j=0;j<i;++j)
            if(r.first<roles[j].first+roles[j].width && roles[j].first<r.first+r.width)
                throw std::invalid_argument("pointer-array register overlap");
    }
    Sequence out;
    out.emit("s_mul_i32",{scratch.part(0),batch,std::int64_t(8)});
    out.emit("s_mov_b32",{scratch.part(1),std::int64_t(0)});
    out.emit("s_add_u32",{scratch.part(0),scratch.part(0),base.part(0)});
    out.emit("s_addc_u32",{scratch.part(1),scratch.part(1),base.part(1)});
    out.emit("s_load_dwordx2",{base,scratch,std::int64_t(0)});
    out.emit("s_waitcnt",{std::string("lgkmcnt(0)")});
    out.emit("s_add_u32",{base.part(0),base.part(0),byte_offset.part(0)});
    out.emit("s_addc_u32",{base.part(1),base.part(1),byte_offset.part(1)});
    return out;
}
}
