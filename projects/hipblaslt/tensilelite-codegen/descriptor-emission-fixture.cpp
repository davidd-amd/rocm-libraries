// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "descriptor-probe.hpp"

#include <fstream>
#include <string>

int main(int argc, char** argv) {
    if(argc!=2)
        return 2;

    using namespace tensilelite;
    const auto output=std::string(argv[1]);
    const auto body=test::make_descriptor_probe_body();
    std::ofstream full(output+"/descriptor-ordinary.s");
    codegen::emit_kernel(full, body, app::k0_launch_argument_layout, test::ordinary_descriptor_probe);
    full.close();
    std::ofstream other(output+"/descriptor-alternate.s");
    codegen::emit_kernel(other, body, test::alternate_descriptor_layout, test::alternate_descriptor_probe);
    other.close();
    return full && other ? 0 : 1;
}
