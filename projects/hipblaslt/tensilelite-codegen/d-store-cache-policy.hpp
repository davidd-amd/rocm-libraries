// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "target-architecture.hpp"

#include <stdexcept>

namespace tensilelite::codegen {

enum class d_store_cache_policy { temporal, non_temporal };
enum class reference_memory_cache { none, cdna_nt };

inline constexpr reference_memory_cache resolve_d_store_cache_policy(
    amdgpu_target target, d_store_cache_policy policy) {
    if (policy == d_store_cache_policy::temporal)
        return reference_memory_cache::none;
    if (policy != d_store_cache_policy::non_temporal)
        throw std::invalid_argument("invalid D store cache policy");

    // These are the CDNA targets for which this writer emits the bare MUBUF bit.
    if (target.processor() != "gfx942" && target.processor() != "gfx950")
        throw std::invalid_argument("non-temporal D stores require gfx942 or gfx950");
    return reference_memory_cache::cdna_nt;
}

} // namespace tensilelite::codegen
