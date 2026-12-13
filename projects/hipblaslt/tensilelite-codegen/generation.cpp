// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation-implementation.hpp"
#include "app/control-configuration.hpp"
#include "app/k0-configuration.hpp"
#include "app/k1-configuration.hpp"

#include <sstream>

namespace tensilelite::kernel {

result<generated> generate(const request& selection) {
    if(selection.processor!=target::gfx950)
        return diagnostic{error_code::unsupported_target,"Kernel requests require gfx950"};
    if(selection.solution_index!=0)
        return diagnostic{error_code::unsupported_solution,"Unsupported kernel configuration or solution index"};

    const configuration* expected;
    decltype(&codegen::write_k0_kernel) write_kernel;
    std::string_view name;
    switch(selection.id) {
    case configuration_id::k0:
        expected=&app::k0_configuration;
        write_kernel=codegen::write_k0_kernel;
        name="K0";
        break;
    case configuration_id::k1:
        expected=&app::k1_configuration;
        write_kernel=codegen::write_k1_kernel;
        name="K1";
        break;
    case configuration_id::k0_16x16:
        expected=&app::k0_16x16_configuration;
        write_kernel=codegen::write_control_kernel;
        name="K0 16x16";
        break;
    default:
        return diagnostic{error_code::unsupported_solution,"Unsupported kernel configuration or solution index"};
    }
    const auto& config=selection.options?*selection.options:*expected;
    const auto invalid=invalid_configuration_field(config,*expected);
    if(!invalid.empty())
        return diagnostic{error_code::invalid_configuration,
            "Unsupported "+std::string(name)+" "+std::string(invalid)};

    try {
        std::ostringstream out;
        out.exceptions(std::ios::badbit|std::ios::failbit);
        const auto descriptor=write_kernel(out,config);
        const auto layout=config.launch_layout;
        return generated{{std::string(descriptor.symbol),
            {{layout.slots.begin(),layout.slots.end()},layout.payload_bytes,layout.segment_bytes,layout.segment_alignment},
            descriptor.registers,descriptor.group_segment_bytes,descriptor.private_segment_bytes,descriptor.max_workgroup_size},
            {"kernel.s",std::move(out).str()}};
    } catch(const std::exception& error) {
        return diagnostic{error_code::generation_failed,error.what()};
    }
}

}
