// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../generation.hpp"
#include "k0-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr kernel::configuration k0_configuration{
    {32,32},32,{32,8,1},{16,16,16},256,k0_launch_argument_layout};
inline constexpr kernel::request k0_request{kernel::target::gfx950,0,k0_configuration};

inline constexpr kernel::configuration k0_32x64_configuration{
    {32,64},32,{32,16,1},{16,16,16},512,k0_launch_argument_layout,
    kernel::global_read_prefetch::two_blocks_ahead};
inline constexpr kernel::request k0_32x64_request{kernel::target::gfx950,1,k0_32x64_configuration};

inline constexpr auto k0_32x64_256_configuration = [] {
    auto config = k0_32x64_configuration;
    config.workgroup[1] = 8;
    config.max_workgroup_size = 256;
    config.wave_fragments = {1, 2};
    return config;
}();
inline constexpr kernel::request k0_32x64_256_request{kernel::target::gfx950,2,k0_32x64_256_configuration};

inline constexpr auto k0_32x64_256_mfma32_configuration = [] {
    auto config = k0_32x64_256_configuration;
    config.mfma[2] = 32;
    return config;
}();
inline constexpr kernel::request k0_32x64_256_mfma32_request{
    kernel::target::gfx950,3,k0_32x64_256_mfma32_configuration};

inline constexpr auto k0_64x32_256_mfma32_configuration = [] {
    auto config = k0_32x64_256_mfma32_configuration;
    config.macro_tile = {64, 32};
    config.wave_fragments = {2, 1};
    return config;
}();
inline constexpr kernel::request k0_64x32_256_mfma32_request{
    kernel::target::gfx950,4,k0_64x32_256_mfma32_configuration};

inline constexpr auto k0_64x64_256_mfma32_configuration = [] {
    auto config = k0_32x64_256_mfma32_configuration;
    config.macro_tile = {64, 64};
    config.wave_fragments = {2, 2};
    return config;
}();
inline constexpr kernel::request k0_64x64_256_mfma32_request{
    kernel::target::gfx950,5,k0_64x64_256_mfma32_configuration};

constexpr bool valid_k0_wide_mfma_lds_b_padding(unsigned bytes) {
    return bytes <= 96 && bytes % 8 == 0;
}

static_assert(k0_32x64_configuration.workgroup[0] * k0_32x64_configuration.workgroup[1]
              * k0_32x64_configuration.workgroup[2] == k0_32x64_configuration.max_workgroup_size);
static_assert(k0_32x64_256_configuration.workgroup[0] * k0_32x64_256_configuration.workgroup[1]
              * k0_32x64_256_configuration.workgroup[2] == k0_32x64_256_configuration.max_workgroup_size);

constexpr std::string_view invalid_k0_configuration_field(const kernel::configuration& config) {
    return kernel::invalid_configuration_field(config,k0_configuration);
}

static_assert(invalid_k0_configuration_field(k0_configuration).empty());
static_assert(k0_configuration.workgroup[0] * k0_configuration.workgroup[1]
              * k0_configuration.workgroup[2] == k0_configuration.max_workgroup_size);
static_assert((codegen::validate_argument_layout(k0_configuration.launch_layout),true));

}
