// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../epilogue.hpp"
#include "../reduction-tail.hpp"
#include "../target-architecture.hpp"

namespace tensilelite::app {

enum class grouped_search_method { scalar, wave_parallel };

struct k0_execution_policy {
    grouped_search_method grouped_search = grouped_search_method::wave_parallel;
    codegen::mfma_operand_suffix fp16_mfma_spelling = codegen::mfma_operand_suffix::separated_f16;
    codegen::tail_load_notes load_notes = codegen::tail_load_notes::omit;
    codegen::activation_transcendental_wait transcendental_wait = codegen::activation_transcendental_wait::required;
};

inline constexpr k0_execution_policy resolve_k0_execution_policy(codegen::amdgpu_target target) {
    const auto processor = target.processor();
    if (processor == "gfx90a")
        return {.grouped_search = grouped_search_method::scalar,
                .fp16_mfma_spelling = codegen::mfma_operand_suffix::joined_f16,
                .load_notes = codegen::tail_load_notes::include_components,
                .transcendental_wait = codegen::activation_transcendental_wait::not_required};
    if (processor == "gfx942" || processor == "gfx950")
        return {};
    throw std::invalid_argument("ordinary K0 execution policy is unsupported on this target");
}

} // namespace tensilelite::app
