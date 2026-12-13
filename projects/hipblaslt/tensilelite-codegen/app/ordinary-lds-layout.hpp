// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"

#include <bit>

namespace tensilelite::codegen {

struct OrdinaryLdsLayout {
    unsigned tensor_stride_bytes, bank_bytes, allocated_bytes;
};

inline constexpr unsigned ordinary_element_bytes=2;
inline constexpr unsigned ordinary_lds_alignment=128;
inline constexpr std::array ordinary_lds_padding_bytes{8u,32u};
inline constexpr std::array ordinary_lds_padding_intervals{128u,256u};

constexpr OrdinaryLdsLayout make_ordinary_lds_layout(const kernel::configuration& config) {
    const auto padded_bytes=[&](unsigned side) {
        const auto bytes=config.depth_u*config.macro_tile[side]*ordinary_element_bytes;
        return bytes+bytes/ordinary_lds_padding_intervals[side]*ordinary_lds_padding_bytes[side];
    };
    const auto align=[](unsigned bytes) {
        return (bytes+ordinary_lds_alignment-1)&~(ordinary_lds_alignment-1);
    };
    const auto b_base=align(padded_bytes(0));
    const auto second_bank=std::bit_ceil(b_base+align(padded_bytes(1)));
    return {b_base,second_bank,second_bank+b_base+padded_bytes(1)};
}

}
