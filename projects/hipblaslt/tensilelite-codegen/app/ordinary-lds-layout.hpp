// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"

#include <bit>
#include <stdexcept>

namespace tensilelite::codegen {

struct OrdinaryLdsLayout {
    unsigned tensor_stride_bytes, bank_bytes, allocated_bytes;
    std::array<unsigned,2> padding_intervals, padding_bytes;
    unsigned banks = 2;
    unsigned b_columns = 0;
    std::optional<unsigned> b_xor_shift = std::nullopt;
};

inline constexpr unsigned ordinary_element_bytes=2;
inline constexpr unsigned ordinary_lds_alignment=128;
inline constexpr std::array ordinary_lds_padding_bytes{8u,32u};
inline constexpr std::array ordinary_lds_padding_intervals{128u,256u};

constexpr OrdinaryLdsLayout make_ordinary_lds_layout(
    const kernel::configuration& config,
    std::array<unsigned,2> padding_intervals=ordinary_lds_padding_intervals,
    std::array<unsigned,2> padding_bytes=ordinary_lds_padding_bytes,
    unsigned banks=2) {
    if(banks<1 || banks>3)
        throw std::invalid_argument("LDS staging supports one to three banks");
    if(!padding_intervals[0] || !padding_intervals[1])
        throw std::invalid_argument("LDS padding intervals must be positive");
    if (config.lds_b_xor_shift &&
        (*config.lds_b_xor_shift > 4 || config.macro_tile[1] < 8 || !std::has_single_bit(config.macro_tile[1])))
        throw std::invalid_argument("LDS B permutation requires power-of-two rows of eight-element groups");
    const auto padded_bytes=[&](unsigned side) {
        const auto bytes=config.depth_u*config.macro_tile[side]*ordinary_element_bytes;
        return bytes+bytes/padding_intervals[side]*padding_bytes[side];
    };
    const auto align=[](unsigned bytes) {
        return (bytes+ordinary_lds_alignment-1)&~(ordinary_lds_alignment-1);
    };
    const auto b_base=align(padded_bytes(0));
    const auto second_bank=std::bit_ceil(b_base+align(padded_bytes(1)));
    return {b_base,second_bank,(banks-1)*second_bank+b_base+padded_bytes(1),
            padding_intervals,padding_bytes,banks,config.macro_tile[1],config.lds_b_xor_shift};
}

}
