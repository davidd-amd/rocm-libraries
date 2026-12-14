// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-test-model.hpp"
#include "output-variant-input-fixture.hpp"
#include "typed-assembly-test-model.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace o=tensilelite::test::ordinary_output;
namespace c=tensilelite::codegen;
namespace fixture=tensilelite::test::output_variant;

TEST_CASE("Beta-zero output skips C reads and applies activation on full and edge tiles", "[isolated-unit]") {
    const auto& inputs=fixture::variant_inputs;
    const auto& labels=fixture::zero_labels;
    const auto active=fixture::active_labels.entry;
    const auto end=labels.output_end;
    const auto zero=c::emit_beta_zero_output(inputs, fixture::variant_registers, labels, active);
    for (const bool edge:{false, true}) {
        for (unsigned i=0;i<o::activation_codes.size();++i) {
            CAPTURE(edge, o::activation_codes[i]);
            const auto result=o::run_lane(zero, inputs, {0, o::activation_codes[i], edge}, end, active);
            REQUIRE((result.exit==end && result.read_c.empty()));
            o::check_stores(result, edge, o::activation_values[i]);
        }
    }
    const auto absent=o::run_lane(zero, inputs, {0, 0, false, 1, 0}, end, active);
    o::check_stores(absent, false, 1.5f);
}

TEST_CASE("Beta-zero output redirects other beta bit patterns before reading or storing", "[isolated-unit]") {
    const auto& inputs=fixture::variant_inputs;
    const auto& labels=fixture::zero_labels;
    const auto active=fixture::active_labels.entry;
    const auto end=labels.output_end;
    const auto zero=c::emit_beta_zero_output(inputs, fixture::variant_registers, labels, active);
    for (const auto beta:{0x80000000u, 0x3f000000u}) {
        CAPTURE(beta);
        const auto result=o::run_lane(zero, inputs, {beta}, end, active);
        REQUIRE((result.exit==active && result.read_c.empty() && result.stores.empty()));
    }
}

TEST_CASE("Ordinary output changes the cache policy of D stores without changing C or LDS reads",
    "[isolated-unit][output-variant][d-store-cache]") {
    using c::reference_memory_cache;
    const bool non_temporal = GENERATE(false, true);
    CAPTURE(non_temporal);
    auto inputs = fixture::variant_inputs;
    if (non_temporal) inputs.d_store_cache = reference_memory_cache::cdna_nt;
    const auto expected = non_temporal ? reference_memory_cache::cdna_nt : reference_memory_cache::none;
    const auto d_descriptor = inputs.descriptors[1].range;
    // Four elements for each of two edge paths and six inline activations.
    constexpr std::size_t stores_per_beta_route = 48;

    SECTION("Beta zero uses the policy at the D writes") {
        const auto output = c::emit_beta_zero_output(inputs, fixture::variant_registers,
            fixture::zero_labels, fixture::active_labels.entry);
        tensilelite::test::typed_assembly::check_d_store_cache(output, d_descriptor, expected, stores_per_beta_route);
    }
    SECTION("Beta active keeps the policy off the C reads") {
        const auto output = c::emit_beta_active_output(inputs, fixture::variant_registers,
            fixture::beta_reads, fixture::active_labels);
        tensilelite::test::typed_assembly::check_d_store_cache(output, d_descriptor, expected, stores_per_beta_route);
    }
}

TEST_CASE("Ordinary stores keep their store delays when activation needs no transcendental waits",
    "[isolated-unit][output-variant][cdna-emission]") {
    auto inputs = fixture::variant_inputs;
    inputs.transcendental_wait = c::activation_transcendental_wait::not_required;

    // Three activation arms have an exponential and a reciprocal. Each writes four
    // outputs for each edge condition. There is still a store delay after each batch.
    constexpr std::size_t transcendentals = 48;
    constexpr std::size_t store_delays = 24;
    SECTION("Beta zero") {
        const auto output = c::emit_beta_zero_output(inputs, fixture::variant_registers,
            fixture::zero_labels, fixture::active_labels.entry);
        tensilelite::test::typed_assembly::check_activation_waits(output, transcendentals, store_delays, false);
    }
    SECTION("Beta active") {
        const auto output = c::emit_beta_active_output(inputs, fixture::variant_registers,
            fixture::beta_reads, fixture::active_labels);
        tensilelite::test::typed_assembly::check_activation_waits(output, transcendentals, store_delays, false);
    }
}

TEST_CASE("Beta-zero output clips 32x16 tiles", "[integration]") {
    o::check_narrow_tile(o::fixture{}, false);
}
