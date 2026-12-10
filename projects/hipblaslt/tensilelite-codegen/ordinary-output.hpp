// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-staging.hpp"
#include "output-variants.hpp"

namespace tensilelite::codegen {

struct OrdinaryOutputRegisters {
    OutputVariantRegisters beta_zero,beta_active;
    OutputBetaReads reads;
};

struct OrdinaryOutputLabels {
    OutputRouteLabels beta_zero,beta_active;
};

struct OrdinaryOutput {
    // Compose workspace stores between setup and staging.
    OutputSetup setup;
    OutputStaging staging;
    KernelAssembly beta_zero,beta_active;
};

inline OrdinaryOutput emit_output(const OutputSetup& setup,const OutputStaging& staging,
    OutputVariantInputs inputs,const OrdinaryOutputRegisters& registers,const OrdinaryOutputLabels& labels) {
    if (labels.beta_zero.output_end!=labels.beta_active.output_end)
        throw std::invalid_argument("ordinary output routes require one shared exit");
    inputs.lanes=setup.lanes;
    inputs.accumulators=setup.accumulators;
    inputs.descriptors=setup.store_descriptors;
    inputs.activation_type=setup.epilogue.activation_type;
    inputs.activation_alpha=setup.epilogue.activation_alpha;
    inputs.activation_beta=setup.epilogue.activation_beta;
    inputs.bias_lds=staging.lds.bias;
    inputs.scale_lds=staging.lds.scale;
    auto zero=emit_beta_zero_output(inputs,registers.beta_zero,labels.beta_zero,labels.beta_active.entry);
    auto active=emit_beta_active_output(inputs,registers.beta_active,registers.reads,labels.beta_active);
    return {setup,staging,std::move(zero),std::move(active)};
}

} // namespace tensilelite::codegen
