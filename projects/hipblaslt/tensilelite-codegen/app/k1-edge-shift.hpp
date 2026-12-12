// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../output-edge-shift.hpp"
#include "k1-preamble.hpp"
#include "k1-reduction.hpp"

namespace tensilelite::codegen::k1 {

inline ReferenceProgram emit_edge_accumulator_shift(AccumulatorRange accumulators) {
    constexpr unsigned halfwords_per_dword=2;
    constexpr auto b_read_width=vector_tensors[1].words_per_access*halfwords_per_dword;
    const SingleWaveEdgeShiftInputs inputs{
        {s(3),"sgprWorkGroup1"},{s(25),ReferenceRegister{"sgprSizesFree",1}},{entry_aliases.serial,"vgprSerial"},
        app::k1_configuration.macro_tile[1],b_read_width,accumulators};
    constexpr SingleWaveEdgeShiftRegisters scratch{v(3),v(4),v(5),v(6),v(7),v(0),s(12,2)};
    return emit_single_wave_edge_shift(inputs,scratch);
}

}
