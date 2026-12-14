// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../grouped-wave-search.hpp"
#include "k0-grouped-arguments.hpp"

namespace tensilelite::app {

inline constexpr codegen::grouped_wave_labels k0_wave_grouped_labels{
    "label_GG_WaveSearch_OneGemm", "label_GG_WaveSearch_Loop", "label_GG_WaveSearch_LoadsDone", "label_GG_HasTile",
    {"label_GG_WaveSearch_Last0", "label_GG_WaveSearch_Last1", "label_GG_WaveSearch_Last2",
     "label_GG_WaveSearch_Last3", "label_GG_WaveSearch_Last4", "label_GG_WaveSearch_Last5"},
    {"label_GG_WaveSearch_Hit0", "label_GG_WaveSearch_Hit1", "label_GG_WaveSearch_Hit2",
     "label_GG_WaveSearch_Hit3", "label_GG_WaveSearch_Hit4", "label_GG_WaveSearch_Hit5"},
    {"label_GG_WaveSearch_Select0", "label_GG_WaveSearch_Select1", "label_GG_WaveSearch_Select2",
     "label_GG_WaveSearch_Select3", "label_GG_WaveSearch_Select4", "label_GG_WaveSearch_Select5"},
};

inline codegen::register_operand allocate_k0_wave_search_scratch(codegen::register_operand serial, unsigned vgpr_budget) {
    using namespace codegen;
    using search = grouped_wave_search;
    constexpr auto bank=register_bank::vgpr;
    serial.validate();
    if (serial.bank!=operand_bank::vector || serial.width!=1)
        throw std::invalid_argument("grouped search serial register");
    const auto first = (serial.first / search::dimension_words + 1) * search::dimension_words;
    const auto limit = std::min(vgpr_budget, prototype_register_bound);
    if (first >= limit || limit - first < search::scratch_words(1))
        throw std::invalid_argument("unsupported grouped search register window");
    const unsigned chunks = std::min(search::max_chunks,
        (limit - first - search::temporary_words) / search::dimension_words);
    const std::array roles{register_role{"grouped_wave_search", bank,
        search::scratch_words(chunks), search::dimension_words, {0, 1}, first}};
    const std::array reserved{reserved_range{bank, 0, serial.first+1, {0, 1}}};
    return allocate_registers(roles, {0, limit, 0}, {reserved, {}, {}}).reg("grouped_wave_search");
}

inline codegen::grouped_selection emit_k0_product_grouped_selection(const codegen::kernel_entry_bindings& entry,
    codegen::grouped_strides strides, const codegen::grouped_selection_registers& scalar, codegen::register_operand scratch,
    std::array<unsigned, 2> macro_tile={32, 32}, unsigned active_chunks=codegen::grouped_wave_search::chunks) {
    return codegen::emit_grouped_wave_selection(entry, strides, scalar, k0_grouped_labels,
        {scratch, macro_tile, active_chunks}, k0_wave_grouped_labels);
}

} // namespace tensilelite::app
