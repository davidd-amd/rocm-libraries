// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-ordinary-output.hpp"

namespace tensilelite::app {

inline codegen::ordinary_output emit_k0_ordinary_output(const codegen::routed_arguments& route,
    const k0_split_traversal& traversal, const k0_output_setup& output,
    codegen::reference_memory_cache d_store_cache=codegen::reference_memory_cache::none,
    codegen::activation_transcendental_wait transcendental_wait=codegen::activation_transcendental_wait::required) {
    using namespace codegen;
    validate_ordinary_output_labels({k0_beta_zero_labels, k0_beta_active_labels});
    auto inputs=k0_output_variant_inputs(route, traversal, output);
    inputs.d_store_cache=d_store_cache;
    inputs.transcendental_wait=transcendental_wait;
    return {output.ordinary, output.ordinary_staging,
        emit_beta_zero_output(inputs, k0_beta_zero_registers, k0_beta_zero_labels, k0_beta_active_entry),
        emit_beta_active_output(inputs, k0_beta_active_registers, k0_beta_active_reads, k0_beta_active_labels)};
}

} // namespace tensilelite::app
