// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "kernel-configurations.hpp"
#include "../reduction-writer.hpp"

namespace tensilelite::app {

struct K0ReductionGeometry {
    std::array<unsigned,2> loads,scalar_steps,write_pitch;
    codegen::ReductionReadLayout local_reads;
    unsigned buffer_select_bit,workgroup_threads,lds_bytes;

    constexpr codegen::Reg scalar_scratch() const {
        // The read offsets follow the two increment SGPRs. Four aligned
        // scratch SGPRs follow the last offset and are reused across phases.
        return codegen::s((66+loads[0]+loads[1]-2+1)&~1u,4);
    }

    constexpr codegen::Reg staging(unsigned tensor) const {
        // The twelve MFMA operand VGPRs occupy v6 through v17.
        return codegen::v(18+(tensor==0 ? 0 : loads[0]),loads[tensor]);
    }

    constexpr codegen::Reg serial() const {
        return codegen::v(18+loads[0]+loads[1]);
    }
};

inline K0ReductionGeometry resolve_k0_reduction_geometry(const codegen::KernelConfiguration& config) {
    if (config.tile[0]!=32 || (config.tile[1]!=16 && config.tile[1]!=32)
        || config.depth_u!=32 || config.mfma.k!=16 || config.wavefront!=64
        || config.workgroup.threads()!=8*config.tile[1]
        || config.wave_group!=std::array{2u,config.tile[1]/16}
        || config.global_read_width!=std::array{1u,1u})
        throw std::invalid_argument("unsupported ordinary reduction geometry");
    const auto threads=static_cast<unsigned>(config.workgroup.threads());
    const auto loads_a=config.tile[0]*config.depth_u/threads;
    const auto loads_b=config.tile[1]*config.depth_u/threads;
    const auto step_a=config.depth_u/loads_a;
    const auto step_b=config.depth_u/loads_b;
    const auto padded=[](unsigned bytes,unsigned interval,unsigned padding) {
        return bytes+bytes/interval*padding;
    };
    const auto b_step_elements=config.tile[1]*config.mfma.k;
    const auto buffer_bytes=padded(2*config.tile[0]*config.depth_u,128,8)
        +padded(2*config.tile[1]*config.depth_u,256,32);
    return {{loads_a,loads_b},{step_a,step_b},
        {padded(2*config.depth_u*step_a,128,8),padded(2*config.tile[1]*step_b,256,32)},
        {{config.mfma.k,b_step_elements},{2*config.mfma.k,padded(2*b_step_elements,256,32)},
         2*config.tile[1],config.tile},
        std::bit_ceil(buffer_bytes),threads,std::bit_ceil(buffer_bytes)+buffer_bytes};
}

inline codegen::ReductionIndexInputs configure_k0_indices(const codegen::KernelEntryBindings& entry,
    const codegen::KernelConfiguration& config) {
    auto in=configure_indices(k0_reduction_index_inputs(entry),config);
    auto& b=in.layouts[1];
    b.k_stride=4*config.tile[1];
    b.write_columns=config.tile[1];
    b.write_stride=config.tile[1];
    return in;
}

} // namespace tensilelite::app
