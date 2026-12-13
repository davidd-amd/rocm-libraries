// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-staging.hpp"
#include "output-variants.hpp"

namespace tensilelite::codegen {

struct ordinary_output_registers {
    output_variant_registers beta_zero,beta_active;
    output_beta_reads reads;
};

struct ordinary_output_labels {
    output_route_labels beta_zero,beta_active;
};

struct ordinary_output {
    // Compose workspace stores between setup and staging.
    output_setup setup;
    output_staging staging;
    kernel_assembly beta_zero,beta_active;
};

inline ordinary_output emit_output(const output_setup& setup,const output_staging& staging,
    output_variant_inputs inputs,const ordinary_output_registers& registers,const ordinary_output_labels& labels) {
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
