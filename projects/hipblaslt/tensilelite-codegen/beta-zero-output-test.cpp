// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-test-model.hpp"
#include "output-variant-input-fixture.hpp"

#include <catch2/catch_test_macros.hpp>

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

TEST_CASE("Beta-zero output clips 32x16 tiles", "[integration]") {
    o::check_narrow_tile(o::fixture{}, false);
}
