// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "target-architecture.hpp"

namespace tensilelite::codegen {

struct cdna_workgroup_resources {
    unsigned threads, lds_bytes, scalar_registers, vector_registers, accumulator_registers;
};

struct cdna_workgroup_budget {
    unsigned resident_workgroups, vector_register_limit;
};

inline constexpr unsigned cdna_accumulator_alignment = 8;

// The incumbent unified CDNA model in KernelWriterAssembly.getOccupancy and
// getMaxRegsForOccupancy. RDNA and the separate CDNA register files have
// other occupancy rules.
inline constexpr cdna_workgroup_budget estimate_cdna_workgroup_budget(
    amdgpu_target target, cdna_workgroup_resources resources) {
    const auto& caps = target.descriptor();
    if (caps.accumulators != accumulator_file::unified)
        throw std::invalid_argument("CDNA workgroup budget requires unified accumulator registers");

    constexpr unsigned max_threads_per_group = 1024;
    if (!resources.threads || resources.threads > max_threads_per_group
        || !resources.scalar_registers || resources.scalar_registers > caps.scalar_register_limit
        || resources.vector_registers > caps.vector_register_limit
        || resources.accumulator_registers > caps.vector_register_limit)
        throw std::invalid_argument("invalid CDNA workgroup resources");

    constexpr unsigned kibibyte = 1024, lds_granule = 256;
    const unsigned lds_pool = (target.processor() == "gfx950" ? 160 : 64) * kibibyte;
    if (resources.lds_bytes > lds_pool)
        return {0, 0};
    const auto ceiling = [](unsigned n, unsigned d) { return n / d + (n % d != 0); };
    const unsigned lds_blocks = ceiling(resources.lds_bytes, lds_granule);

    constexpr unsigned simds_per_cu = 4, wave_size = 64, waves_per_simd = 8;
    constexpr unsigned physical_vgprs = 512, physical_sgprs = 800;
    constexpr unsigned vgpr_granule = physical_vgprs / 64; // hardware allocation blocks
    const unsigned group_waves_per_simd = ceiling(resources.threads, simds_per_cu * wave_size);
    const unsigned wave_limit = waves_per_simd / group_waves_per_simd;
    const unsigned lds_limit = lds_blocks ? lds_pool / (lds_blocks * lds_granule) : wave_limit;
    const unsigned accum_offset = ceiling(resources.vector_registers, cdna_accumulator_alignment)
        * cdna_accumulator_alignment;
    const unsigned vgprs_per_wave = ceiling(accum_offset + resources.accumulator_registers, vgpr_granule)
        * vgpr_granule;
    const unsigned vector_limit = vgprs_per_wave
        ? physical_vgprs / (vgprs_per_wave * group_waves_per_simd) : wave_limit;
    const unsigned groups = std::min({wave_limit, lds_limit, vector_limit,
        physical_sgprs / resources.scalar_registers});
    if (!groups)
        return {0, 0};

    // Preserve that residency while increasing the normal VGPR budget. The
    // shared allocation still has to leave space for the existing AGPRs.
    const unsigned registers_per_wave = physical_vgprs / (groups * group_waves_per_simd);
    const unsigned whole_blocks = registers_per_wave / vgpr_granule * vgpr_granule;
    const unsigned vgpr_budget = (whole_blocks - resources.accumulator_registers)
        / cdna_accumulator_alignment * cdna_accumulator_alignment;
    return {groups, std::min(vgpr_budget, caps.vector_register_limit)};
}

} // namespace tensilelite::codegen
