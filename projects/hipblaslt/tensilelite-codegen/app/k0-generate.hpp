// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-body.hpp"

namespace tensilelite::kernel {

struct request {
    std::string_view solution,target;
    unsigned wavefront;
};
inline constexpr request k0_request{"k0","gfx950",64};

using launch_layout=std::remove_cv_t<decltype(app::k0_launch_argument_layout)>;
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
    if (in.solution!=k0_request.solution || in.target!=k0_request.target || in.wavefront!=k0_request.wavefront)
        return generation_error{"Only the captured K0 gfx950 wave64 request is supported."};
    try {
        std::ostringstream stream;
        std::vector<app::K0Region> regions;
        const auto layout=app::k0_reference_layout();
        const auto front=app::emit_k0_front(stream,layout,&regions);
        app::K0Source source(stream,&regions);
        const auto ordinary=app::emit_k0_body(source,front,layout);
        source.append("TL-07b","beta_zero_output",ordinary.beta_zero);
        source.append("TL-07c","beta_active_output",ordinary.beta_active);
        source.append("TL-14d","trailer",layout.trailer);

        const auto& descriptor=app::k0_reference_descriptor;
        return generated{{descriptor.symbol,k0_request.target,app::k0_launch_argument_layout,descriptor.registers,
                    descriptor.group_segment_bytes,k0_request.wavefront},
            {"kernel.s",std::move(stream).str()},std::move(regions)};
    } catch (const std::exception& error) {
        return generation_error{error.what()};
    }
}

} // namespace tensilelite::kernel
