// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-descriptor.hpp"
#include "k1-front-bindings.hpp"
#include "kernel-front-composition.hpp"

namespace tensilelite::app {

inline k0_reference_layout_data k1_reference_layout() {
    return reference_layout(k1_reference_symbol, grouped_gfx950, k1_vector_pins);
}

inline k0_front emit_k1_front(std::ostream& out, const k0_reference_layout_data& layout,
    std::vector<k0_region>* regions=nullptr) {
    using namespace codegen;
    constexpr auto& config=grouped_gfx950;
    const auto entry=emit_kernel_entry(k1_entry_inputs, k1_entry_registers);
    const auto indices=bind_k1_front_indices(entry.bindings);
    return emit_reference_front(out, layout, regions, config, k1_reference_descriptor,
        grouped_gfx950_launch, entry, indices.inputs, indices.registers, argument_form::inline_arguments);
}

} // namespace tensilelite::app
