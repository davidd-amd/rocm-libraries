// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "probe-planning.hpp"

namespace tensilelite::codegen {
struct compute_probe {
    std::string_view symbol;
    instruction_sequence body;
    resource_usage usage;
};

compute_probe build_compute_probe(
    compute_probe_mode mode, std::span<const probe_argument_slot> argument_slots,
    std::span<const probe_register_pin> fixed_registers, wavefront_size wave_size,
    std::optional<batched_probe_registers> batched_pins = std::nullopt);
}
