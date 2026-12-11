// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-test-model.hpp"

namespace o=tensilelite::test::ordinary_output;
namespace app=tensilelite::app;

int main() {
    const o::Fixture fixture;
    const auto inputs=app::k0_output_variant_inputs(fixture.route,fixture.traversal,fixture.setup);
    const auto output=app::emit_k0_ordinary_output(fixture.route,fixture.traversal,fixture.setup);
    auto combined=output.beta_zero;
    combined.sections.insert(combined.sections.end(),output.beta_active.sections.begin(),output.beta_active.sections.end());
    const auto end=app::k0_beta_active_labels.output_end;
    for (const bool edge:{false,true}) {
        for (unsigned i=0;i<o::activation_codes.size();++i) {
            const auto result=o::run_lane(combined,inputs,{0x3f000000,o::activation_codes[i],edge,2,-7,6},end);
            assert(result.exit==end && result.read_c.size()==(edge ? 2u : 4u));
            for (unsigned j=0;j<result.read_c.size();++j)
                assert(result.read_c[j]==0x100000+256*j+(edge ? 128 : 0));
            o::check_stores(result,edge,o::activation_values[i]);
        }
    }
    const auto negative_zero=o::run_lane(combined,inputs,{0x80000000,0,false,1,0},end);
    const auto positive_zero=o::run_lane(combined,inputs,{0,0,false,1,0},end);
    assert(negative_zero.read_c.size()==4 && positive_zero.read_c.empty());
    o::check_stores(negative_zero,false,1.5f);
    o::check_stores(positive_zero,false,1.5f);
    o::check_narrow_tile(fixture,true);
}
