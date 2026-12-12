// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation-implementation.hpp"
#include "app/k0-configuration.hpp"
#include "app/k1-configuration.hpp"

#include <sstream>

namespace tensilelite::kernel {

result<generated> generate(const request& selection) {
    if(selection.processor!=target::gfx950)
        return diagnostic{error_code::unsupported_target,"K0 and K1 require gfx950"};
    if(selection.solution_index!=0 || (selection.id!=configuration_id::k0 && selection.id!=configuration_id::k1))
        return diagnostic{error_code::unsupported_solution,"Unsupported kernel configuration or solution index"};

    const bool k1=selection.id==configuration_id::k1;
    const auto& expected=k1?app::k1_configuration:app::k0_configuration;
    const auto& config=selection.options?*selection.options:expected;
    const auto invalid=invalid_configuration_field(config,expected);
    if(!invalid.empty())
        return diagnostic{error_code::invalid_configuration,
            std::string(k1?"Unsupported K1 ":"Unsupported K0 ")+std::string(invalid)};

    try {
        std::ostringstream out;
        out.exceptions(std::ios::badbit|std::ios::failbit);
        const auto write_kernel=k1?codegen::write_k1_kernel:codegen::write_k0_kernel;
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
