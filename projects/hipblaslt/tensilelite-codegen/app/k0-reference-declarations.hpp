// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-entry.hpp"
#include "k0-reference-assembly.hpp"
#include "../reference-metadata.hpp"

namespace tensilelite::codegen::k0 {
inline ReferenceMetadata reference_declarations(std::string_view symbol) {
    const auto entry=entry_inputs();
    constexpr unsigned accumulator_base=32;
    return {{symbol,{reference_config.sgprs,reference_config.vgprs,accumulator_base,
                     reference_config.accumulators},{},entry.lds_bytes,0,256,
             KernelArgumentPreload{entry.preload_length,entry.preload_offset}},
            3,WavefrontSize::wave64};
}
}
