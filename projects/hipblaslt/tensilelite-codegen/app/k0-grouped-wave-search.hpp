// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../grouped-wave-search.hpp"
#include "k0-grouped-arguments.hpp"

namespace tensilelite::app {

inline constexpr codegen::GroupedWaveLabels k0_wave_grouped_labels{
    "label_GG_WaveSearch_OneGemm","label_GG_WaveSearch_Loop","label_GG_WaveSearch_LoadsDone","label_GG_HasTile",
    {"label_GG_WaveSearch_Last0","label_GG_WaveSearch_Last1","label_GG_WaveSearch_Last2",
     "label_GG_WaveSearch_Last3","label_GG_WaveSearch_Last4"},
    {"label_GG_WaveSearch_Hit0","label_GG_WaveSearch_Hit1","label_GG_WaveSearch_Hit2",
     "label_GG_WaveSearch_Hit3","label_GG_WaveSearch_Hit4"},
    {"label_GG_WaveSearch_Select0","label_GG_WaveSearch_Select1","label_GG_WaveSearch_Select2",
     "label_GG_WaveSearch_Select3","label_GG_WaveSearch_Select4"},
};

inline codegen::Reg allocate_k0_wave_search_scratch() {
    using namespace codegen;
    constexpr auto bank=RegisterBank::vgpr;
    constexpr std::array roles{RegisterRole{"grouped_wave_search",bank,GroupedWaveSearch::scratch_words,4,{0,1},28}};
    constexpr std::array reserved{ReservedRange{bank,0,k0_entry_registers.serial.range.first+1,{0,1}}};
    return allocate_registers(roles,{0,128,0},{reserved,{},{}}).reg("grouped_wave_search");
}

inline codegen::GroupedSelection emit_k0_product_grouped_selection(const codegen::KernelEntryBindings& entry,
    codegen::GroupedStrides strides,const codegen::GroupedSelectionRegisters& scalar,codegen::Reg scratch,
    std::array<unsigned,2> macro_tile={32,32},unsigned active_chunks=codegen::GroupedWaveSearch::chunks) {
    return codegen::emit_grouped_wave_selection(entry,strides,scalar,k0_grouped_labels,
        {scratch,macro_tile,active_chunks},k0_wave_grouped_labels);
}

} // namespace tensilelite::app
