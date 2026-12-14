// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-fixture.hpp"

#include <iostream>

namespace o=tensilelite::test::ordinary_output;
namespace app=tensilelite::app;

int main(int argc, char** argv) {
    const auto request=argc==3 ? std::string_view(argv[1]) : std::string_view{};
    if (argc!=2 && request!="--emit-beta-zero-output-probe") return 2;
    try {
        const o::fixture fixture;
        const auto zero=o::c::emit_beta_zero_output(
            app::k0_output_variant_inputs(fixture.route, fixture.traversal, fixture.setup),
            app::k0_beta_zero_registers, app::k0_beta_zero_labels, app::k0_beta_active_entry);
        const auto assembly=o::c::render_reference_assembly(zero);
        if (argc==2) {
            o::save_owned(argv[1], assembly);
            return 0;
        }
        // TL-07c owns both labels. Supply local targets for the isolated object.
        const auto body=fixture.compose(fixture.setup.ordinary, fixture.setup.ordinary_staging)+assembly
            +std::string(app::k0_beta_active_entry)+":\ns_endpgm\n"
            +std::string(app::k0_beta_zero_labels.output_end)+":\n";
        o::save(argv[2], fixture.probe("beta_zero_output_probe", body));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
