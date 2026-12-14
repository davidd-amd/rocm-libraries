// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "ordinary-output-fixture.hpp"

#include <iostream>

namespace o=tensilelite::test::ordinary_output;
namespace app=tensilelite::app;

int main(int argc, char** argv) {
    const auto request=argc==3 ? std::string_view(argv[1]) : std::string_view{};
    if (argc!=2 && request!="--emit-beta-active-output-probe") return 2;
    try {
        const o::fixture fixture;
        const auto output=app::emit_k0_ordinary_output(fixture.route, fixture.traversal, fixture.setup);
        const auto active=o::c::render_reference_assembly(output.beta_active);
        if (argc==2) {
            o::save_owned(argv[1], active);
            return 0;
        }
        const auto body=fixture.compose(output.setup, output.staging)
            +o::c::render_reference_assembly(output.beta_zero)+active;
        o::save(argv[2], fixture.probe("beta_active_output_probe", body));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
