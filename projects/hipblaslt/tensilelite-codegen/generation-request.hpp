// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "app/k0-product-profiles.hpp"

namespace tensilelite::kernel {

struct request {
    std::string_view solution, target;
    unsigned wavefront;
};
inline constexpr request k0_request{"k0", "gfx950", 64};
inline constexpr request k1_request{"k1", "gfx950", 64};

inline constexpr const app::k0_product_profile* replay_profile(std::string_view name) {
    for (const auto& profile : app::k0_product_profiles)
        if (profile.name == name) return &profile;
    return nullptr;
}

inline constexpr const app::k0_product_profile& describe(ordinary_profile_id id) {
    for (const auto& profile : app::k0_product_profiles)
        if (profile.id == id) return profile;
    throw std::invalid_argument("unsupported ordinary kernel profile");
}

inline constexpr const codegen::kernel_configuration& describe(const request& in) {
    if (in.target!="gfx950") throw std::invalid_argument("unsupported target: expected gfx950");
    if (in.wavefront!=64) throw std::invalid_argument("unsupported wavefront: expected 64");
    if (in.solution==k0_request.solution) return app::ordinary_gfx950;
    if (in.solution==k1_request.solution) return app::grouped_gfx950;
    if (const auto* profile=replay_profile(in.solution)) return profile->configuration;
    throw std::invalid_argument("unsupported request identifier: "+std::string(in.solution));
}

struct launch_layout {
    std::span<const codegen::argument_slot> slots;
    unsigned payload_bytes, segment_bytes, segment_alignment;
};

inline constexpr launch_layout launch_arguments(codegen::launch_abi abi) {
    const auto as_view=[](const auto& layout)->launch_layout {
        return {layout.slots, layout.payload_bytes, layout.segment_bytes, layout.segment_alignment};
    };
    switch (abi) {
    case codegen::launch_abi::ordinary_offsets: return as_view(app::k0_launch_argument_layout);
    case codegen::launch_abi::grouped_external: return as_view(app::grouped_gfx950_launch);
    }
    throw std::invalid_argument("unsupported argument layout");
}
struct product_worker_facts {
    unsigned cu_occupancy, prefetch_global_read, math_clocks_unrolled_loop, loop_iters, lds_offset_bias;
    std::optional<unsigned> subtile_unit_scale_vgpr;
    std::array<unsigned, 3> macro_tile;
    unsigned threads;
};

namespace detail {

inline product_worker_facts k0_worker_facts(const codegen::kernel_configuration& config, unsigned math_clocks) {
    const std::array tile{config.tile[0], config.tile[1], config.depth_u};
    constexpr unsigned prefetch_global_read=2;
    // gfx950 wave64 ownership in the pinned writer's hardware_caps.hpp
    // and KernelWriterAssembly.getOccupancy.
    constexpr unsigned physical_vgprs=512, physical_sgprs=800;
    constexpr unsigned waves_per_simd=8, lds_bytes=163840, lds_granule=256;
    const auto rounded=[](unsigned n, unsigned granule) { return ((n+granule-1)/granule)*granule; };
    const auto assigned_vgprs=rounded(config.registers.accumulator_offset+config.registers.accumulator_count,
        physical_vgprs/64);
    const auto occupancy=std::min({physical_vgprs/assigned_vgprs, physical_sgprs/config.registers.scalar,
        lds_bytes/rounded(config.lds_bytes, lds_granule), waves_per_simd});
    return {occupancy, prefetch_global_read, math_clocks, config.depth_u/config.mfma.k, 0,
        std::nullopt, tile, static_cast<unsigned>(config.workgroup.threads())};
}

} // namespace detail

} // namespace tensilelite::kernel
