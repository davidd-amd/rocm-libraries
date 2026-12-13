// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "gemm-register-budget.hpp"

#include <cassert>

namespace codegen=tensilelite::codegen;

namespace {

constexpr codegen::GemmRegisterCaps gfx1100_probe_caps{65536,1024,16,256,102,800};
constexpr codegen::GemmRegisterCaps gfx942_probe_caps{65536,256,8,256,102,800};
constexpr codegen::GemmRegisterCaps gfx950_probe_caps{163840,256,8,256,102,800};

template<class Check>
void rejects(Check check) {
    try {
        check();
    } catch(const std::invalid_argument&) {
        return;
    }
    assert(false && "expected rejected register request");
}

}

int main() {
    constexpr codegen::GemmRegisterDemand w09{256,12500,80,32};
    constexpr auto rdna=codegen::gemm_register_budget(gfx1100_probe_caps,w09);
    constexpr auto cdna=codegen::gemm_register_budget(gfx942_probe_caps,w09);
    static_assert(rdna.resident_workgroups==4 && rdna.rounded_lds_bytes==13312 && rdna.limits.vgpr==64);
    static_assert(cdna.resident_workgroups==5 && cdna.rounded_lds_bytes==12544 && cdna.limits.vgpr==48);
    constexpr auto old_rdna=[] {
        auto caps=gfx1100_probe_caps;
        caps.lds_granule=256;
        return caps;
    }();
    static_assert(codegen::gemm_register_budget(old_rdna,w09).limits.vgpr==48);

    constexpr codegen::GemmRegisterDemand wave32{256,12500,80,32,0,true};
    static_assert(codegen::gemm_register_budget(gfx1100_probe_caps,wave32).limits.vgpr==128);
    static_assert(codegen::gemm_register_budget(old_rdna,wave32).limits.vgpr==96);

    constexpr codegen::GemmRegisterCaps writer_caps{65536,1024,16,256,106,1696};
    constexpr codegen::GemmRegisterDemand wmma_store{128,12800,75,59,0,true};
    constexpr auto wmma=codegen::gemm_register_budget(writer_caps,wmma_store);
    static_assert(wmma.resident_workgroups==4 && wmma.rounded_lds_bytes==13312 && wmma.limits.vgpr==128);

    constexpr codegen::GemmRegisterDemand no_lds{1024,0,80,16};
    static_assert(codegen::gemm_occupancy(gfx1100_probe_caps,no_lds)==4);
    constexpr codegen::GemmRegisterDemand full_lds{256,65535,80,32};
    static_assert(codegen::gemm_register_budget(gfx1100_probe_caps,full_lds).rounded_lds_bytes==65536);
    static_assert(codegen::gemm_occupancy(gfx1100_probe_caps,full_lds)==1);
    constexpr codegen::GemmRegisterDemand unified{256,0,80,25,33,true};
    static_assert(codegen::gemm_occupancy(gfx950_probe_caps,unified)==7);
    constexpr codegen::GemmRegisterDemand exhausted{1024,0,80,129};
    static_assert(codegen::gemm_occupancy(gfx1100_probe_caps,exhausted)==0);
    constexpr auto fallback=codegen::gemm_register_budget(gfx1100_probe_caps,exhausted);
    static_assert(fallback.limits.vgpr==129 && fallback.resident_workgroups==1);

    constexpr auto vgpr=codegen::RegisterBank::vgpr;
    constexpr std::array roles{
        codegen::RegisterRole{"persistent",vgpr,32,4,{0,2},0},
        codegen::RegisterRole{"packing",vgpr,32,4,{1,1},std::nullopt}};
    const auto assigned=codegen::allocate_registers(roles,rdna.limits);
    assert(assigned.reg("packing").first==32 && assigned.usage().vector==64);
    rejects([&] { codegen::allocate_registers(roles,cdna.limits); });

    auto invalid=gfx1100_probe_caps;
    invalid.lds_granule=300;
    rejects([&] { codegen::gemm_register_budget(invalid,w09); });
    auto no_sgprs=w09;
    no_sgprs.sgprs=0;
    rejects([&] { codegen::gemm_occupancy(gfx1100_probe_caps,no_sgprs); });
}
