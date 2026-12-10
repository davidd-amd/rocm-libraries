// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../descriptor.hpp"
#include "../kernel-configuration.hpp"
#include "../reduction-indices.hpp"
#include "k0-external-arguments.hpp"

#include <span>

namespace tensilelite::app {

inline constexpr codegen::KernelConfiguration ordinary_gfx950{
    {32,32},{2,2},{1,1},{32,8,1},{},64,32,1,12672,0,{76,27,32,4},
    codegen::MatrixOrder::ba,codegen::LaunchAbi::ordinary_offsets,true,false};
static_assert(codegen::validate_configuration(ordinary_gfx950).empty());

inline constexpr const codegen::ExternalRecordLayout& external_layout(codegen::LaunchAbi abi) {
    if (abi==codegen::LaunchAbi::ordinary_offsets) return k0_external_record;
    throw std::invalid_argument("unsupported argument layout");
}

inline constexpr codegen::KernelDescriptor configure_descriptor(
    codegen::KernelDescriptor descriptor,const codegen::KernelConfiguration& config) {
    descriptor.registers=config.registers;
    descriptor.group_segment_bytes=config.lds_bytes;
    descriptor.wavefront=config.wavefront;
    descriptor.max_workgroup_size=static_cast<unsigned>(config.workgroup.threads());
    return descriptor;
}

inline codegen::ReductionIndexInputs configure_indices(codegen::ReductionIndexInputs inputs,
    const codegen::KernelConfiguration& config) {
    inputs.wave_size=config.wavefront;
    inputs.mfma_n=config.mfma.n;
    for (unsigned i=0;i<2;++i) inputs.macro_tile[i].value=config.tile[i];
    inputs.waves_per_axis=config.wave_group[0];
    inputs.waves_per_lsu=static_cast<unsigned>(config.workgroup.threads()/config.wavefront);
    return inputs;
}

} // namespace tensilelite::app
