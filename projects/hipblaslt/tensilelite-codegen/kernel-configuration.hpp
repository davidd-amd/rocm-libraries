// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "resources.hpp"

#include <bit>
#include <cstdint>

namespace tensilelite::codegen {

struct MfmaShape {
    unsigned m=16,n=16,k=16,blocks=1;
    constexpr bool operator==(const MfmaShape&) const=default;
};

enum class MatrixOrder { ba,ab };
enum class LaunchAbi { ordinary_offsets,grouped_external };

struct WorkgroupShape {
    unsigned x,y,z;
    constexpr std::uint64_t threads() const { return std::uint64_t(x)*y*z; }
};

struct KernelConfiguration {
    std::array<unsigned,2> tile,wave_group,global_read_width;
    WorkgroupShape workgroup;
    MfmaShape mfma;
    unsigned wavefront,depth_u,store_width,lds_bytes,epilogue_lds_base;
    ResourceUsage registers;
    MatrixOrder operand_order;
    LaunchAbi arguments;
    bool scalar_global_read_offsets,beta_only_bias;
};

inline constexpr std::string_view mfma_opcode(MfmaShape shape) {
    if (shape!=MfmaShape{}) throw std::invalid_argument("unsupported MFMA shape");
    return "v_mfma_f32_16x16x16_f16";
}

inline constexpr std::string_view validate_configuration(const KernelConfiguration& config) {
    const auto [x,y,z]=config.workgroup;
    if (config.wavefront!=64) return "wavefront";
    if (!x || !y || !z || x>256 || y>256 || z>256 || config.workgroup.threads()>256 ||
        config.workgroup.threads()%config.wavefront)
        return "workgroup";
    if (config.mfma!=MfmaShape{}) return "MFMA shape";
    for (unsigned axis=0;axis<2;++axis)
        if (!std::has_single_bit(config.tile[axis]) || !config.wave_group[axis] ||
            config.wave_group[axis]!=config.tile[axis]/(axis ? config.mfma.n : config.mfma.m))
            return "macro tile or matrix wave group";
    if (std::uint64_t(config.wave_group[0])*config.wave_group[1]*config.wavefront!=config.workgroup.threads())
        return "matrix wave group";
    if (!config.depth_u || config.depth_u%config.mfma.k) return "DepthU";
    if (config.arguments!=LaunchAbi::ordinary_offsets && config.arguments!=LaunchAbi::grouped_external)
        return "argument layout";
    return {};
}

} // namespace tensilelite::codegen
