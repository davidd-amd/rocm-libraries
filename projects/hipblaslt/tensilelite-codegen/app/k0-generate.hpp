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
    std::string_view symbol,target;
    launch_layout arguments;
    codegen::ResourceUsage resources;
    unsigned lds_bytes,wavefront;
};

struct source_unit {
    std::string_view name;
    std::string source;
};

struct generated {
    generation_info info;
    source_unit primary;
    std::vector<app::K0Region> regions;
};

struct generation_error { std::string message; };
template<class T> using result=std::variant<T,generation_error>;

inline result<generated> generate(const request& in) {
    try {
        const auto& config=describe(in);
        std::ostringstream stream;
        std::vector<app::K0Region> regions;
        if (config.arguments==codegen::LaunchAbi::grouped_external) {
            const auto layout=app::k1_reference_layout();
            const auto front=app::emit_k1_front(stream,layout,&regions);
            app::K0Source source(stream,&regions);
            app::emit_k1_body(source,front,layout);
            source.append("TL-14d","trailer",layout.trailer);
            return generated{{app::k1_reference_symbol,k1_request.target,launch_arguments(config.arguments),config.registers,
                        config.lds_bytes,config.wavefront},
                {"kernel.s",std::move(stream).str()},std::move(regions)};
        }
        const auto layout=app::k0_reference_layout();
        const auto front=app::emit_k0_front(stream,layout,&regions,config);
        app::K0Source source(stream,&regions);
        const auto ordinary=app::emit_k0_body(source,front,layout,config);
        source.append("TL-07b","beta_zero_output",ordinary.beta_zero);
        source.append("TL-07c","beta_active_output",ordinary.beta_active);
        source.append("TL-14d","trailer",layout.trailer);

        const auto descriptor=app::configure_descriptor(app::k0_reference_descriptor,config);
        return generated{{descriptor.symbol,k0_request.target,launch_arguments(config.arguments),descriptor.registers,
                    descriptor.group_segment_bytes,config.wavefront},
            {"kernel.s",std::move(stream).str()},std::move(regions)};
    } catch (const std::exception& error) {
        return generation_error{error.what()};
    }
}

} // namespace tensilelite::kernel
