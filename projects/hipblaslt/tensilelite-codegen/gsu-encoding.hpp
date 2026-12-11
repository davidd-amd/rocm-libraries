// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "host-argument-policy.hpp"

namespace tensilelite::codegen {

struct GsuEncoding {
    unsigned count_mask, round_robin_workgroups, coalesced_k;
};

constexpr GsuEncoding gsu_encoding(SplitEncoding version) {
    return {split_count_mask(version),0x4000,0x8000};
}

inline constexpr GsuEncoding k0_gsu_encoding=gsu_encoding(SplitEncoding::Version3);

}
