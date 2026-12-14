// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-staging.hpp"
#include "output-variants.hpp"

namespace tensilelite::codegen {

struct ordinary_output_labels {
    output_route_labels beta_zero, beta_active;
};

struct ordinary_output {
    // Compose workspace stores between setup and staging.
    output_setup setup;
    output_staging staging;
    kernel_assembly beta_zero, beta_active;
};

inline void validate_ordinary_output_labels(const ordinary_output_labels& labels) {
    output_variant_detail::label_contract(labels.beta_zero, std::nullopt, &labels.beta_active);
}

inline output_variant_inputs bind_output_variants(const output_setup& setup, const output_staging& staging,
    output_variant_inputs inputs) {
    inputs.lanes=setup.lanes;
    inputs.accumulators=setup.accumulators;
    inputs.descriptors=setup.store_descriptors;
    inputs.activation_type=setup.epilogue.activation_type;
    inputs.activation_alpha=setup.epilogue.activation_alpha;
    inputs.activation_beta=setup.epilogue.activation_beta;
    inputs.bias_lds=staging.lds.bias;
    inputs.scale_lds=staging.lds.scale;
    return inputs;
}

} // namespace tensilelite::codegen
