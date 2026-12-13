// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-test-model.hpp"

#include <catch2/catch_test_macros.hpp>

namespace o=tensilelite::test::ordinary_output;
namespace app=tensilelite::app;

TEST_CASE("Beta-zero output skips C reads and applies activation on full and edge tiles") {
    const o::Fixture fixture;
    const auto inputs=app::k0_output_variant_inputs(fixture.route,fixture.traversal,fixture.setup);
    const auto zero=app::emit_k0_beta_zero_output(fixture.route,fixture.traversal,fixture.setup);
    const auto end=app::k0_beta_zero_labels.output_end;
    const auto active=app::k0_beta_active_entry;
    for (const bool edge:{false,true}) {
        for (unsigned i=0;i<o::activation_codes.size();++i) {
            CAPTURE(edge,o::activation_codes[i]);
            const auto result=o::run_lane(zero,inputs,{0,o::activation_codes[i],edge},end,active);
            REQUIRE((result.exit==end && result.read_c.empty()));
            o::check_stores(result,edge,o::activation_values[i]);
        }
    }
    const auto absent=o::run_lane(zero,inputs,{0,0,false,1,0},end,active);
    o::check_stores(absent,false,1.5f);
}

TEST_CASE("Beta-zero output redirects other beta bit patterns before reading or storing") {
    const o::Fixture fixture;
    const auto inputs=app::k0_output_variant_inputs(fixture.route,fixture.traversal,fixture.setup);
    const auto zero=app::emit_k0_beta_zero_output(fixture.route,fixture.traversal,fixture.setup);
    const auto end=app::k0_beta_zero_labels.output_end;
    const auto active=app::k0_beta_active_entry;
    for (const auto beta:{0x80000000u,0x3f000000u}) {
        CAPTURE(beta);
        const auto result=o::run_lane(zero,inputs,{beta},end,active);
        REQUIRE((result.exit==active && result.read_c.empty() && result.stores.empty()));
    }
}

TEST_CASE("Beta-zero output clips 32x16 tiles") {
    o::check_narrow_tile(o::Fixture{},false);
}
