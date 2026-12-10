// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-body.hpp"
#include "k1-body.hpp"

namespace tensilelite::kernel {

struct request {
    std::string_view solution,target;
    unsigned wavefront;
};
inline constexpr request k0_request{"k0","gfx950",64};
inline constexpr request k1_request{"k1","gfx950",64};

inline constexpr const codegen::KernelConfiguration& describe(const request& in) {
    if (in.target!="gfx950") throw std::invalid_argument("unsupported target: expected gfx950");
    if (in.wavefront!=64) throw std::invalid_argument("unsupported wavefront: expected 64");
    if (in.solution==k0_request.solution) return app::ordinary_gfx950;
    if (in.solution==k1_request.solution) return app::grouped_gfx950;
    throw std::invalid_argument("unsupported request identifier: "+std::string(in.solution));
}

struct launch_layout {
    std::span<const codegen::Slot> slots;
    unsigned payload_bytes,segment_bytes,segment_alignment;
};

inline constexpr launch_layout launch_arguments(codegen::LaunchAbi abi) {
    const auto as_view=[](const auto& layout)->launch_layout {
        return {layout.slots,layout.payload_bytes,layout.segment_bytes,layout.segment_alignment};
    };
    switch (abi) {
    case codegen::LaunchAbi::ordinary_offsets: return as_view(app::k0_launch_argument_layout);
    case codegen::LaunchAbi::grouped_external: return as_view(app::grouped_gfx950_launch);
    }
    throw std::invalid_argument("unsupported argument layout");
}
struct generation_info {
    std::string symbol;
    std::string_view target;
    launch_layout arguments;
    codegen::ResourceUsage resources;
    unsigned lds_bytes,wavefront;
};

struct source_unit {
    std::string_view name;
    std::string source;
};

struct product_worker_facts {
    unsigned cu_occupancy,prefetch_global_read,math_clocks_unrolled_loop,loop_iters,lds_offset_bias;
    std::optional<unsigned> subtile_unit_scale_vgpr;
    std::array<unsigned,3> macro_tile;
    unsigned threads;
};

struct generated {
    generation_info info;
    source_unit primary;
    std::vector<app::K0Region> regions;
    std::optional<product_worker_facts> worker;
};

struct generation_error { std::string message; };
template<class T> using result=std::variant<T,generation_error>;

namespace detail {

inline product_worker_facts k0_worker_facts(const codegen::KernelConfiguration& config) {
    const std::array tile{config.tile[0],config.tile[1],config.depth_u};
    constexpr unsigned prefetch_global_read=2;
    // gfx950 wave64 ownership in the pinned writer's hardware_caps.hpp
    // and KernelWriterAssembly.getOccupancy.
    constexpr unsigned physical_vgprs=512,physical_sgprs=800;
    constexpr unsigned waves_per_simd=8,lds_bytes=163840,lds_granule=256;
    const auto rounded=[](unsigned n,unsigned granule) { return ((n+granule-1)/granule)*granule; };
    const auto assigned_vgprs=rounded(config.registers.accumulator_offset+config.registers.accumulator_count,
        physical_vgprs/64);
    const auto occupancy=std::min({physical_vgprs/assigned_vgprs,physical_sgprs/config.registers.scalar,
        lds_bytes/rounded(config.lds_bytes,lds_granule),waves_per_simd});
    // The pinned instruction pass reported 452 cycles for this exact
    // schedule. A new schedule needs its own measured estimate.
    return {occupancy,prefetch_global_read,452,config.depth_u/config.mfma.k,0,std::nullopt,tile,static_cast<unsigned>(config.workgroup.threads())};
}

inline result<generated> generate(const request& in,std::optional<std::string_view> product_symbol) {
    try {
        auto config=describe(in);
        std::ostringstream stream;
        std::vector<app::K0Region> regions;
        if (config.arguments==codegen::LaunchAbi::grouped_external) {
            const auto layout=app::k1_reference_layout();
            const auto front=app::emit_k1_front(stream,layout,&regions);
            app::K0Source source(stream,&regions);
            app::emit_k1_body(source,front,layout);
            source.append("TL-14d","trailer",layout.trailer);
            return generated{{std::string(app::k1_reference_symbol),k1_request.target,launch_arguments(config.arguments),
                        config.registers,config.lds_bytes,config.wavefront},
                {"kernel.s",std::move(stream).str()},std::move(regions),std::nullopt};
        }

        const auto profile=product_symbol ? app::K0SourceProfile::product : app::K0SourceProfile::historical;
        const auto scratch=product_symbol ? std::optional{app::allocate_k0_wave_search_scratch()} : std::nullopt;
        const auto symbol=product_symbol.value_or(app::k0_reference_symbol);
        if (scratch) config.registers=app::k0_product_descriptor(symbol,*scratch).registers;
        const auto layout=app::reference_layout(symbol,config,app::k0_reference_layout_detail::early_vector);
        const auto front=app::emit_k0_front(stream,layout,&regions,config,symbol,scratch);
        app::K0Source source(stream,&regions);
        const auto ordinary=app::emit_k0_body(source,front,layout,config,profile);
        source.append("TL-07b","beta_zero_output",ordinary.beta_zero);
        source.append("TL-07c","beta_active_output",ordinary.beta_active);
        source.append("TL-14d","trailer",layout.trailer);
        return generated{{std::string(symbol),k0_request.target,launch_arguments(config.arguments),
                    config.registers,config.lds_bytes,config.wavefront},
            {"kernel.s",std::move(stream).str()},std::move(regions),
            product_symbol ? std::optional{k0_worker_facts(config)} : std::nullopt};
    } catch (const std::exception& error) {
        return generation_error{error.what()};
    }
}

} // namespace detail

inline result<generated> generate(const request& in) {
    return detail::generate(in,std::nullopt);
}

inline result<generated> generate_product_k0(std::string_view symbol) {
    return detail::generate(k0_request,symbol);
}

} // namespace tensilelite::kernel
