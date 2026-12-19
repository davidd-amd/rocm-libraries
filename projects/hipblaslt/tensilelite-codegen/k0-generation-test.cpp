// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-configuration.hpp"

#include <cassert>

int main() {
    namespace kernel=tensilelite::kernel;
    namespace app=tensilelite::app;
    constexpr auto wrong_mfma=[] {
        auto config=app::k0_configuration;
        config.mfma[2]=0;
        return config;
    }();
    static_assert(app::invalid_k0_configuration_field(wrong_mfma)=="mfma");
    static_assert(kernel::invalid_configuration_field(
        app::k0_stream_k_dynamic_split3_depth128_configuration,
        app::k0_stream_k_dynamic_split4_depth128_configuration) == "stream_k_parts");
    const auto result=kernel::generate(kernel::k0_request);
    const auto configured=kernel::generate(app::k0_request);
    const auto& generated=std::get<kernel::generated>(result);
    assert(std::get<kernel::generated>(configured).source.text==generated.source.text);
    assert(generated.source.name=="kernel.s");
    assert(generated.source.text.find(".globl "+generated.info.symbol+"\n")!=std::string::npos);
    const auto& layout=generated.info.arguments;
    assert(layout.slots.size()==33 && layout.segment_bytes==176 && layout.segment_alignment==8);
    assert(layout.slots[8].argument.name=="A" && layout.slots[8].offset==32);
    assert(layout.slots[16].argument.name=="D" && layout.slots[16].offset==72);
    assert(generated.info.registers.scalar==76 && generated.info.registers.vector==27);
    assert(generated.info.registers.accumulator_count==4 && generated.info.group_segment_bytes==12672);

    auto invalid=app::k0_request;
    const auto rejects=[&](std::string_view field) {
        const auto error=std::get<kernel::diagnostic>(kernel::generate(invalid));
        assert(error.code==kernel::error_code::invalid_configuration);
        assert(error.message=="Unsupported K0 "+std::string(field));
        invalid=app::k0_request;
    };
    invalid.options->macro_tile[0]=16;
    rejects("macro_tile");
    invalid.options->depth_u=0;
    rejects("depth_u");
    invalid.options->workgroup[2]=0;
    rejects("workgroup");
    invalid.options->mfma=wrong_mfma.mfma;
    rejects("mfma");
    invalid.options->max_workgroup_size=512;
    rejects("max_workgroup_size");
    invalid.options->launch_layout.slots=invalid.options->launch_layout.slots.first(29);
    rejects("launch_layout");

    invalid=kernel::k0_request;
    invalid.solution_index=1;
    assert(std::get<kernel::diagnostic>(kernel::generate(invalid)).code==kernel::error_code::unsupported_solution);
    invalid.processor=static_cast<kernel::target>(-1);
    assert(std::get<kernel::diagnostic>(kernel::generate(invalid)).code==kernel::error_code::unsupported_target);
}
