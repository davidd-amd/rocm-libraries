// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/control-configuration.hpp"
#include "app/k0-configuration.hpp"
#include "app/k1-configuration.hpp"

#include <cassert>

int main() {
    namespace kernel=tensilelite::kernel;
    namespace app=tensilelite::app;
    const auto k0=std::get<kernel::generated>(kernel::generate(app::k0_request));
    const auto k1=std::get<kernel::generated>(kernel::generate(app::k1_request));
    assert(k0.info.symbol!=k1.info.symbol && k0.source.text!=k1.source.text);
    assert(k0.info.max_workgroup_size==256 && k1.info.max_workgroup_size==64);
    assert(k1.info.arguments.slots.size()==29 && k1.info.arguments.segment_bytes==144);
    assert(k1.info.arguments.slots.back().offset==136);
    assert(k1.info.registers.scalar==70 && k1.info.registers.vector==44 && k1.info.group_segment_bytes==6528);
    assert(k1.source.text.find("v_mfma_f32_16x16x16_f16")!=std::string::npos);

    const auto control=std::get<kernel::generated>(kernel::generate(app::k0_16x16_request));
    assert(control.info.symbol!=k0.info.symbol && control.info.symbol!=k1.info.symbol);
    assert(control.info.max_workgroup_size==64 && control.info.group_segment_bytes==6400);
    assert(control.info.registers.scalar==84 && control.info.registers.vector==35);
    assert(control.info.registers.accumulator_offset==40 && control.info.registers.accumulator_count==4);
    assert(control.info.arguments.slots.size()==33 && control.info.arguments.segment_bytes==176);

    for(unsigned run=1;run<3;++run) {
        assert(std::get<kernel::generated>(kernel::generate(kernel::k0_request)).source.text==k0.source.text);
        assert(std::get<kernel::generated>(kernel::generate(kernel::k1_request)).source.text==k1.source.text);
        assert(std::get<kernel::generated>(kernel::generate(kernel::k0_16x16_request)).source.text==control.source.text);
    }

    auto invalid=app::k1_request;
    invalid.options->mfma[2]=8;
    auto error=std::get<kernel::diagnostic>(kernel::generate(invalid));
    assert(error.code==kernel::error_code::invalid_configuration && error.message=="Unsupported K1 mfma");
    invalid=app::k1_request;
    invalid.options->launch_layout=app::k0_configuration.launch_layout;
    error=std::get<kernel::diagnostic>(kernel::generate(invalid));
    assert(error.code==kernel::error_code::invalid_configuration && error.message=="Unsupported K1 launch_layout");

    invalid=app::k0_16x16_request;
    invalid.options->workgroup=app::k0_configuration.workgroup;
    error=std::get<kernel::diagnostic>(kernel::generate(invalid));
    assert(error.code==kernel::error_code::invalid_configuration && error.message=="Unsupported K0 16x16 workgroup");
}
