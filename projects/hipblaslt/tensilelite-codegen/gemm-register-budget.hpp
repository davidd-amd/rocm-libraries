// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "register-allocation.hpp"

#include <bit>

namespace tensilelite::codegen {

struct GemmRegisterCaps {
    unsigned lds_capacity, lds_granule, max_waves_per_simd;
    unsigned max_vgprs, max_sgprs, physical_sgprs;
};

struct GemmRegisterDemand {
    unsigned threads, lds_bytes, sgprs, vgprs, agprs=0;
    bool double_vgpr=false;
};

struct GemmRegisterBudget {
    unsigned resident_workgroups, rounded_lds_bytes;
    RegisterLimits limits;
};

namespace detail {

constexpr std::uint64_t round_up_register_resource(std::uint64_t bytes,unsigned granule) {
    return ((bytes+granule-1)/granule)*granule;
}

constexpr void validate_register_resources(const GemmRegisterCaps& caps,const GemmRegisterDemand& demand) {
    if(!std::has_single_bit(caps.lds_granule) || !caps.lds_capacity || caps.lds_capacity%caps.lds_granule ||
       !caps.max_waves_per_simd || !caps.max_vgprs || !caps.max_sgprs || !caps.physical_sgprs)
        throw std::invalid_argument("invalid GEMM register capabilities");
    if(!demand.threads || !demand.sgprs)
        throw std::invalid_argument("GEMM occupancy needs a workgroup and scalar registers");
}

constexpr unsigned rounded_lds_bytes(const GemmRegisterCaps& caps,unsigned raw_bytes) {
    return static_cast<unsigned>(std::min<std::uint64_t>(
        round_up_register_resource(raw_bytes,caps.lds_granule),caps.lds_capacity));
}

struct VgprOccupancy {
    explicit constexpr VgprOccupancy(const GemmRegisterCaps& caps,const GemmRegisterDemand& demand)
        : multiplier(round_up_register_resource(demand.threads,256)/256),
          wave_limit(static_cast<unsigned>(caps.max_waves_per_simd/multiplier)),
          alignment(demand.double_vgpr?8:4),
          capacity(std::uint64_t{caps.max_vgprs}*(demand.double_vgpr?2:1)) {}

    constexpr unsigned workgroups(std::uint64_t vgprs) const {
        if(!vgprs) return wave_limit;
        const auto allocation=round_up_register_resource(vgprs,alignment)*multiplier;
        return static_cast<unsigned>(std::min<std::uint64_t>(capacity/allocation,wave_limit));
    }

    std::uint64_t multiplier;
    unsigned wave_limit, alignment;
    std::uint64_t capacity;
};

constexpr std::uint64_t vgpr_requirement(const GemmRegisterDemand& demand,unsigned vgprs) {
    return demand.double_vgpr?round_up_register_resource(vgprs,8)+demand.agprs:vgprs;
}

constexpr unsigned gemm_occupancy(const GemmRegisterCaps& caps,const GemmRegisterDemand& demand,
                                  const VgprOccupancy& vector,unsigned lds_bytes) {
    const auto scalar_groups=caps.physical_sgprs/demand.sgprs;
    const auto lds_groups=caps.lds_capacity/(lds_bytes?lds_bytes:caps.lds_granule);
    const auto vector_groups=vector.workgroups(vgpr_requirement(demand,demand.vgprs));
    const auto accumulator_groups=demand.double_vgpr?vector_groups:vector.workgroups(demand.agprs);
    return std::min({scalar_groups,lds_groups,vector_groups,accumulator_groups});
}

}

constexpr unsigned gemm_occupancy(const GemmRegisterCaps& caps,const GemmRegisterDemand& demand) {
    detail::validate_register_resources(caps,demand);
    const auto lds_bytes=detail::rounded_lds_bytes(caps,demand.lds_bytes);
    return detail::gemm_occupancy(caps,demand,detail::VgprOccupancy(caps,demand),lds_bytes);
}

constexpr GemmRegisterBudget gemm_register_budget(const GemmRegisterCaps& caps,const GemmRegisterDemand& demand) {
    detail::validate_register_resources(caps,demand);
    const auto lds_bytes=detail::rounded_lds_bytes(caps,demand.lds_bytes);
    const detail::VgprOccupancy vector(caps,demand);
    const auto occupancy=detail::gemm_occupancy(caps,demand,vector,lds_bytes);
    auto vgprs=demand.vgprs;

    // Match getMaxRegsForOccupancy's fallback for an already over-budget pool.
    const auto groups=std::max(occupancy,1u);
    if(occupancy) {
        while(vgprs<caps.max_vgprs && detail::vgpr_requirement(demand,vgprs)<vector.capacity &&
              vector.workgroups(detail::vgpr_requirement(demand,vgprs+1))>=occupancy)
            ++vgprs;
    }
    const auto sgprs=std::min(caps.max_sgprs,caps.physical_sgprs/groups);
    return {groups,lds_bytes,{sgprs,vgprs,demand.agprs}};
}

}
