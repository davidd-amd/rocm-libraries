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
    std::optional<unsigned> product_math_clocks, codegen::amdgpu_target target=codegen::gfx950_target,
    codegen::d_store_cache_policy d_cache_policy=codegen::d_store_cache_policy::temporal) {
    const auto d_store_cache = codegen::resolve_d_store_cache_policy(target, d_cache_policy);
    const auto execution = app::resolve_k0_execution_policy(target);
    const auto geometry=app::resolve_k0_reduction_geometry(config);
    if (config.lds_bytes!=geometry.lds_bytes)
        throw std::invalid_argument("ordinary LDS allocation does not match reduction layout");
    const auto profile=product_math_clocks ? app::k0_source_profile::product : app::k0_source_profile::historical;
    std::optional<codegen::register_operand> scratch;
    if (product_math_clocks && execution.grouped_search == app::grouped_search_method::wave_parallel) {
        const auto serial = geometry.serial();
        const auto scalar_scratch = geometry.scalar_scratch();
        const unsigned live_vgprs = serial.first + serial.width;
        const unsigned live_sgprs = scalar_scratch.first + scalar_scratch.width;
        const auto budget = codegen::estimate_cdna_workgroup_budget(target,
            {.threads = geometry.workgroup_threads, .lds_bytes = config.lds_bytes,
             .scalar_registers = live_sgprs, .vector_registers = live_vgprs,
             .accumulator_registers = config.registers.accumulator_count});
        scratch = app::allocate_k0_wave_search_scratch(serial, budget.vector_register_limit);
        config.registers = app::k0_product_descriptor(symbol, *scratch, live_vgprs, live_sgprs).registers;
    }
    const auto layout=app::k0_reference_layout(config, symbol, target);
    std::ostringstream stream;
    std::vector<app::k0_region> regions;
    const auto front=app::emit_k0_front(stream, layout, &regions, config, symbol, profile, scratch, target);
    app::k0_source source(stream, &regions);
    const auto ordinary=app::emit_k0_body(source, front, layout, config, profile, d_store_cache, execution);
    source.append("TL-07b", "beta_zero_output", ordinary.beta_zero);
    source.append("TL-07c", "beta_active_output", ordinary.beta_active);
    source.append("TL-14d", "trailer", layout.trailer);
    return {{std::string(symbol), target.processor(), launch_arguments(config.arguments),
                config.registers, config.lds_bytes, config.wavefront},
        {"kernel.s", std::move(stream).str()}, std::move(regions),
        product_math_clocks ? std::optional{k0_worker_facts(config, *product_math_clocks, target)} : std::nullopt};
}

} // namespace detail

inline result<generated> generate(const request& in) {
    try {
        const auto& config=describe(in);
        if (const auto* profile=replay_profile(in.solution))
            return detail::generate_ordinary(config, profile->replay_symbol, profile->math_clocks_unrolled_loop,
                profile->target, profile->d_cache_policy);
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
        return detail::generate_ordinary(profile.configuration, symbol, profile.math_clocks_unrolled_loop,
            profile.target, profile.d_cache_policy);
    } catch (const std::exception& error) {
        return generation_error{error.what()};
    }
}

} // namespace tensilelite::kernel
