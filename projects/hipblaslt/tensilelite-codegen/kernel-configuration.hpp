// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "resources.hpp"

#include <bit>
#include <cstdint>

namespace tensilelite::codegen {

struct mfma_shape {
    unsigned m=16, n=16, k=16, blocks=1;
    constexpr bool operator==(const mfma_shape&) const=default;
};

enum class mfma_operand_suffix { separated_f16, joined_f16 };

enum class matrix_layout_order { ba, ab };
enum class launch_abi { ordinary_offsets, grouped_external };

struct workgroup_shape {
    unsigned x, y, z;
    constexpr std::uint64_t threads() const { return std::uint64_t(x)*y*z; }
};

struct kernel_configuration {
    std::array<unsigned, 2> tile, wave_group, global_read_width;
    workgroup_shape workgroup;
    mfma_shape mfma;
    unsigned wavefront, depth_u, store_width, lds_bytes, epilogue_lds_base;
    resource_usage registers;
    matrix_layout_order operand_order;
    launch_abi arguments;
    bool scalar_global_read_offsets, beta_only_bias;
};

inline constexpr std::string_view mfma_opcode(mfma_shape shape,
    mfma_operand_suffix suffix=mfma_operand_suffix::separated_f16) {
    if (shape!=mfma_shape{}) throw std::invalid_argument("unsupported MFMA shape");
    return suffix==mfma_operand_suffix::joined_f16 ? "v_mfma_f32_16x16x16f16" : "v_mfma_f32_16x16x16_f16";
}

inline constexpr std::string_view validate_configuration(const kernel_configuration& config) {
    const auto [x, y, z]=config.workgroup;
    if (config.wavefront!=64) return "wavefront";
    if (!x || !y || !z || x>256 || y>256 || z>256 || config.workgroup.threads()>256 ||
        config.workgroup.threads()%config.wavefront)
        return "workgroup";
    if (config.mfma!=mfma_shape{}) return "MFMA shape";
    for (unsigned axis=0;axis<2;++axis)
        if (!std::has_single_bit(config.tile[axis]) || !config.wave_group[axis] ||
            config.wave_group[axis]!=config.tile[axis]/(axis ? config.mfma.n : config.mfma.m))
            return "macro tile or matrix wave group";
    if (std::uint64_t(config.wave_group[0])*config.wave_group[1]*config.wavefront!=config.workgroup.threads())
        return "matrix wave group";
    if (!config.depth_u || config.depth_u%config.mfma.k) return "DepthU";
    if (config.arguments!=launch_abi::ordinary_offsets && config.arguments!=launch_abi::grouped_external)
        return "argument layout";
    return {};
}

} // namespace tensilelite::codegen
