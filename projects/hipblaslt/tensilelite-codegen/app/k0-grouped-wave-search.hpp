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

inline codegen::Reg allocate_k0_wave_search_scratch(codegen::Reg serial=k0_entry_registers.serial.range) {
    using namespace codegen;
    constexpr auto bank=RegisterBank::vgpr;
    serial.validate();
    if (serial.bank!=Bank::Vector || serial.width!=1)
        throw std::invalid_argument("grouped search serial register");
    const auto first=(serial.first+4)&~3u;
    // The five search temporaries stay at v48:v52 in this writer schedule.
    constexpr unsigned temp_first=48;
    if (first>=temp_first || (temp_first-first)/GroupedWaveSearch::dimension_words>GroupedWaveSearch::chunks)
        throw std::invalid_argument("unsupported grouped search register window");
    const std::array roles{RegisterRole{"grouped_wave_search",bank,
        temp_first+GroupedWaveSearch::temporary_words-first,GroupedWaveSearch::dimension_words,{0,1},first}};
    const std::array reserved{ReservedRange{bank,0,serial.first+1,{0,1}}};
    return allocate_registers(roles,{0,128,0},{reserved,{},{}}).reg("grouped_wave_search");
}

inline codegen::GroupedSelection emit_k0_product_grouped_selection(const codegen::KernelEntryBindings& entry,
    codegen::GroupedStrides strides,const codegen::GroupedSelectionRegisters& scalar,codegen::Reg scratch,
    std::array<unsigned,2> macro_tile={32,32},unsigned active_chunks=codegen::GroupedWaveSearch::chunks) {
    return codegen::emit_grouped_wave_selection(entry,strides,scalar,k0_grouped_labels,
        {scratch,macro_tile,active_chunks},k0_wave_grouped_labels);
}

} // namespace tensilelite::app
