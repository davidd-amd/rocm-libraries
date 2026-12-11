// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reduction-tail.hpp"
#include "k0-reference-assembly.hpp"

namespace tensilelite::codegen::k0 {

inline TailReductionNames reduction_tail_names() {
    return {{"vgprG2LA_BASE","vgprG2LA","vgprGlobalReadOffsetA","sgprSrdA","sgprScalarGlobalReadOffsetA",
             "vgprLocalWriteAddrA","vgprLocalReadAddrA","vgprValuA_X0_I0_BASE","vgprValuA_X0_I0","vgprValuA_X1_I0"},
            {"vgprG2LB_BASE","vgprG2LB","vgprGlobalReadOffsetB","sgprSrdB","sgprScalarGlobalReadOffsetB",
             "vgprLocalWriteAddrB","vgprLocalReadAddrB","vgprValuB_X0_I0_BASE","vgprValuB_X0_I0","vgprValuB_X1_I0"},
            "vgprValuB_X0_I0_D0_PACK","vgprValuB_X0_I0_D1","vgprValuB_X1_I0_D1",
            "sgprLoopCounterL","sgprOrigLoopCounter","sgprSizeL","vgprSerial",
            "label_TailLoopBeginL","label_TailLoopEndL","label_SkipTailLoopL","label_TailLoop_SkipZeroOutMask_6"};
}

inline constexpr TailReductionRegisters reduction_tail_registers(AccumulatorRange accumulators) {
    return {{v(18,4),v(0),s(48,4),s(66,3),v(2),v(4),v(6,4),544,0,32,0},
            {v(22,4),v(1),s(52,4),s(69,3),v(3),v(5),v(10,4),576,64,1024,128},
            v(14,4),s(12),s(13),s(27),s(8),v(26),v(18),v(19),v(20,2),s(72,2),s(74),accumulators};
}

}
