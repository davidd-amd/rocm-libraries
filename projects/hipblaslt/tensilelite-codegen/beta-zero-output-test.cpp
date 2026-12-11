// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-test-model.hpp"

namespace o=tensilelite::test::ordinary_output;
namespace app=tensilelite::app;

int main() {
    const o::Fixture fixture;
    const auto inputs=app::k0_output_variant_inputs(fixture.route,fixture.traversal,fixture.setup);
    const auto zero=app::emit_k0_beta_zero_output(fixture.route,fixture.traversal,fixture.setup);
    const auto end=app::k0_beta_zero_labels.output_end;
    const auto active=app::k0_beta_active_entry;
    for (const bool edge:{false,true}) {
        for (unsigned i=0;i<o::activation_codes.size();++i) {
            const auto result=o::run_lane(zero,inputs,{0,o::activation_codes[i],edge},end,active);
            assert(result.exit==end && result.read_c.empty());
            o::check_stores(result,edge,o::activation_values[i]);
        }
    }
    for (const auto beta:{0x80000000u,0x3f000000u}) {
        const auto result=o::run_lane(zero,inputs,{beta},end,active);
        assert(result.exit==active && result.read_c.empty() && result.stores.empty());
    }
    const auto absent=o::run_lane(zero,inputs,{0,0,false,1,0},end,active);
    o::check_stores(absent,false,1.5f);
    o::check_narrow_tile(fixture,false);
}
