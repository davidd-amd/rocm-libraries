// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-bindings.hpp"
#include "k1-output-shift.hpp"
#include "k1-output-staging.hpp"
#include "k1-workspace-store.hpp"

namespace tensilelite::app {

struct k1_output_regions {
    codegen::kernel_assembly optimized, ordinary;
};

inline codegen::k1_store_regions emit_k1_stores(codegen::output_lanes lanes, codegen::output_lds_offsets lds,
    codegen::accumulator_range accumulators) {
    return codegen::emit_k1_output(k1_output_inputs(lanes, lds, accumulators), k1_output_registers,
        k1_optimized_output_labels, k1_zero_output_labels, k1_active_output_labels, "label_GW_End_2");
}

inline k1_output_regions emit_k1_output_regions(codegen::register_name srd_c, codegen::register_name srd_d,
    codegen::register_name gsu, codegen::accumulator_range accumulators) {
    using namespace codegen;
    const auto setup=bind_k1_output(srd_c, srd_d, gsu, accumulators);
    auto optimized_staging=emit_k1_staging(setup, true);
    auto ordinary_staging=emit_k1_staging(setup, false);
    auto stores=emit_k1_stores(setup.lanes, ordinary_staging.lds, accumulators);
    const auto append=[](kernel_assembly& to, kernel_assembly from) {
        for (auto& section:from.sections) to.sections.push_back(std::move(section));
    };
    auto optimized=emit_k1_output_inputs(false);
    append(optimized, std::move(optimized_staging.instructions));
    append(optimized, std::move(stores.optimized));
    auto ordinary=emit_k1_output_inputs(true);
    append(ordinary, emit_k1_output_shift(accumulators));
    append(ordinary, emit_k1_output_coordinates_after_shift());
    append(ordinary, emit_k1_workspace_store(srd_d, gsu, accumulators));
    append(ordinary, std::move(ordinary_staging.instructions));
    append(ordinary, std::move(stores.beta_zero));
    append(ordinary, std::move(stores.beta_active));
    return {std::move(optimized), std::move(ordinary)};
}
} // namespace tensilelite::app
