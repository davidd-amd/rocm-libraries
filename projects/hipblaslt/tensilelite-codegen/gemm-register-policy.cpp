// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "gemm-register-budget.hpp"

extern "C" int tensilelite_gemm_register_budget(
    const unsigned* arch_caps,const unsigned* demand,unsigned* result) noexcept {
    if(!arch_caps || !demand || !result || demand[5]>1)
        return 1;

    namespace codegen=tensilelite::codegen;
    const codegen::GemmRegisterCaps caps{
        arch_caps[0],arch_caps[1],arch_caps[2],arch_caps[3],arch_caps[4],arch_caps[5]};
    const codegen::GemmRegisterDemand resources{
        demand[0],demand[1],demand[2],demand[3],demand[4],demand[5]!=0};
    try {
        const auto occupancy=codegen::gemm_occupancy(caps,resources);
        const auto budget=codegen::gemm_register_budget(caps,resources);
        result[0]=occupancy;
        result[1]=budget.limits.vgpr;
        result[2]=budget.resident_workgroups;
        result[3]=budget.rounded_lds_bytes;
        return 0;
    } catch(const std::exception&) {
        return 1;
    }
}
