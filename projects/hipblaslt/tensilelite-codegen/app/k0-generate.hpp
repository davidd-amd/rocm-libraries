// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation-request.hpp"
#include "k0-body.hpp"
#include "k1-body.hpp"

namespace tensilelite::kernel {

struct generation_info {
    std::string symbol;
    std::string_view target;
    launch_layout arguments;
    codegen::resource_usage resources;
    unsigned lds_bytes, wavefront;
};

struct source_unit {
    std::string_view name;
    std::string source;
};

struct generated {
    generation_info info;
    source_unit primary;
    std::vector<app::k0_region> regions;
    std::optional<product_worker_facts> worker;
};

struct generation_error { std::string message; };
template<class result_type> using result=std::variant<result_type, generation_error>;

namespace detail {

inline generated generate_ordinary(codegen::kernel_configuration config, std::string_view symbol,
    std::optional<unsigned> product_math_clocks) {
    const auto geometry=app::resolve_k0_reduction_geometry(config);
    if (config.lds_bytes!=geometry.lds_bytes)
        throw std::invalid_argument("ordinary LDS allocation does not match reduction layout");
    const auto profile=product_math_clocks ? app::k0_source_profile::product : app::k0_source_profile::historical;
    const auto scratch=product_math_clocks
        ? std::optional{app::allocate_k0_wave_search_scratch(geometry.serial())} : std::nullopt;
    if (scratch)
        config.registers=app::k0_product_descriptor(symbol, *scratch, geometry.serial().first+1,
            geometry.scalar_scratch().first+geometry.scalar_scratch().width).registers;
    const auto layout=app::k0_reference_layout(config, symbol);
    std::ostringstream stream;
    std::vector<app::k0_region> regions;
    const auto front=app::emit_k0_front(stream, layout, &regions, config, symbol, scratch);
    app::k0_source source(stream, &regions);
    const auto ordinary=app::emit_k0_body(source, front, layout, config, profile);
    source.append("TL-07b", "beta_zero_output", ordinary.beta_zero);
    source.append("TL-07c", "beta_active_output", ordinary.beta_active);
    source.append("TL-14d", "trailer", layout.trailer);
    return {{std::string(symbol), k0_request.target, launch_arguments(config.arguments),
                config.registers, config.lds_bytes, config.wavefront},
        {"kernel.s", std::move(stream).str()}, std::move(regions),
        product_math_clocks ? std::optional{k0_worker_facts(config, *product_math_clocks)} : std::nullopt};
}

} // namespace detail

inline result<generated> generate(const request& in) {
    try {
        const auto& config=describe(in);
        if (const auto* profile=replay_profile(in.solution))
            return detail::generate_ordinary(config, profile->replay_symbol, profile->math_clocks_unrolled_loop);
        if (config.arguments==codegen::launch_abi::ordinary_offsets)
            return detail::generate_ordinary(config, app::k0_reference_symbol, std::nullopt);
        std::ostringstream stream;
        std::vector<app::k0_region> regions;
        const auto layout=app::k1_reference_layout();
        const auto front=app::emit_k1_front(stream, layout, &regions);
        app::k0_source source(stream, &regions);
        app::emit_k1_body(source, front, layout);
        source.append("TL-14d", "trailer", layout.trailer);
        return generated{{std::string(app::k1_reference_symbol), k1_request.target, launch_arguments(config.arguments),
                    config.registers, config.lds_bytes, config.wavefront},
            {"kernel.s", std::move(stream).str()}, std::move(regions), std::nullopt};
    } catch (const std::exception& error) {
        return generation_error{error.what()};
    }
}

inline result<generated> generate_product_k0(std::string_view symbol,
    ordinary_profile_id id = ordinary_profile_id::product_k0) {
    try {
        const auto& profile = describe(id);
        return detail::generate_ordinary(profile.configuration, symbol, profile.math_clocks_unrolled_loop);
    } catch (const std::exception& error) {
        return generation_error{error.what()};
    }
}

} // namespace tensilelite::kernel
