// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#ifdef TL_ENABLE_LLVM_ORDINARY
#include "llvm-ordinary.hpp"
#include <llvm/Config/llvm-config.h>
#else
#include "generation-implementation.hpp"
#include <sstream>
#endif
#include "app/control-configuration.hpp"
#include "app/k0-configuration.hpp"
#include "app/k1-configuration.hpp"

namespace tensilelite::kernel {
namespace {

result<const configuration*> resolve_configuration(const request& selection) {
    if (selection.processor != target::gfx950) {
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
        const bool supported =
            (selection.processor == target::gfx90a || selection.processor == target::gfx942 ||
              selection.processor == target::gfx1100 || selection.processor == target::gfx1250 ||
              selection.processor == target::gfx1200 || selection.processor == target::gfx1201) &&
            (selection.id == configuration_id::k0 || selection.id == configuration_id::k1);
        if (!supported)
            return diagnostic{error_code::unsupported_target,
                "gfx90a supports LLVM K0 and K1, as do gfx942, gfx1100, gfx1200, gfx1201 and gfx1250."};
#else
        return diagnostic{error_code::unsupported_target,"This generator requires gfx950"};
#endif
    }
    const configuration* wide_tile = nullptr;
    bool wmma_variant = false;
    bool wmma_static = false;
    bool gfx90a_mfma_32x32x8 = false;
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
    const bool cdna = selection.processor == target::gfx90a || selection.processor == target::gfx942 ||
        selection.processor == target::gfx950;
    const auto* gfx942_typed = selection.processor == target::gfx942 && selection.id == configuration_id::k1
        ? app::k1_gfx942_typed_config(selection.solution_index) : nullptr;
    const auto* gfx942_bbs = selection.processor == target::gfx942 && selection.id == configuration_id::k1
        ? app::k1_gfx942_bbs_config(selection.solution_index) : nullptr;
    const auto* gfx90a_fixed_grouped = selection.processor == target::gfx90a && selection.id == configuration_id::k1
        ? app::k1_gfx90a_grouped_request(selection.solution_index) : nullptr;
    if (selection.id == configuration_id::k1 && cdna) {
        if (selection.solution_index == app::k1_32x32_mfma16_request.solution_index)
            wide_tile = &*app::k1_32x32_mfma16_request.options;
        else if (selection.solution_index == app::k1_16x32_mfma16_request.solution_index)
            wide_tile = &*app::k1_16x32_mfma16_request.options;
        else if (selection.solution_index == app::k1_32x16_mfma16_request.solution_index)
            wide_tile = &*app::k1_32x16_mfma16_request.options;
        else if (gfx90a_fixed_grouped)
            wide_tile = &*gfx90a_fixed_grouped->request.options;
        else if (selection.processor == target::gfx90a && selection.solution_index == app::k1_gfx90a_hhs_request.solution_index)
            wide_tile = &app::k1_gfx90a_hhs_configuration;
        else if (selection.processor == target::gfx90a && selection.solution_index == app::k1_gfx90a_hss_compact_request.solution_index)
            wide_tile = &app::k1_gfx90a_hss_compact_configuration;
        else if (selection.processor == target::gfx90a && selection.solution_index == app::k1_gfx90a_hhs_compact_request.solution_index)
            wide_tile = &app::k1_gfx90a_hhs_compact_configuration;
        else if (gfx942_bbs)
            wide_tile = gfx942_bbs;
        else if (selection.processor == target::gfx942 &&
                 selection.solution_index == app::k1_gfx942_register128_rotate_request.request.solution_index)
            wide_tile = &app::k1_gfx942_register128_rotate_configuration;
        else if (gfx942_typed)
            wide_tile = gfx942_typed;
        else if (selection.processor == target::gfx942) {
            const auto profile = std::ranges::find_if(app::k1_gfx942_compact_requests, [&](const auto& entry) {
                return entry.request.solution_index == selection.solution_index;
            });
            if (profile != app::k1_gfx942_compact_requests.end())
                wide_tile = &*profile->request.options;
            else
                for (const auto& entry : app::k1_gfx942_full_rectangular_requests)
                    if (entry.request.solution_index == selection.solution_index)
                        wide_tile = &*entry.request.options;
        }
    }
    if (selection.id == configuration_id::k0 && selection.processor == target::gfx90a) {
        wide_tile = app::gfx90a_mfma_32x32x8_config(selection.solution_index);
        gfx90a_mfma_32x32x8 = wide_tile != nullptr;
    }
    const bool catalog_fp8 = selection.id == configuration_id::k0 && selection.processor == target::gfx942
        && selection.solution_index >= app::k0_fp8_base
        && selection.solution_index - app::k0_fp8_base < app::k0_fp8_configurations.size();
    if (catalog_fp8)
        wide_tile = &app::k0_fp8_configurations[selection.solution_index - app::k0_fp8_base];
    if (selection.id == configuration_id::k0 && selection.processor == target::gfx942) {
        if (selection.solution_index == app::k0_preshuffled_request.solution_index)
            wide_tile = &app::k0_preshuffled_configuration;
        else if (app::is_k0_gfx942_mfma16_solution(selection.solution_index))
            wide_tile = &app::k0_gfx942_mfma16_configurations[
                selection.solution_index - app::k0_gfx942_mfma16_solution_base];
    }
    const auto* stream_k_n32 = selection.id == configuration_id::k0 && selection.processor == target::gfx950
        ? app::find_stream_k_n32_request(selection.solution_index) : nullptr;
    const auto* stream_k_n64 = selection.id == configuration_id::k0 && selection.processor == target::gfx950
        ? app::find_stream_k_n64_request(selection.solution_index) : nullptr;
    const auto* stream_k_bbs = selection.id == configuration_id::k0 && selection.processor == target::gfx950
        ? app::find_stream_k_bbs_request(selection.solution_index) : nullptr;
    if (selection.id == configuration_id::k0 && selection.processor == target::gfx950) {
        if (stream_k_n32)
            wide_tile = &*stream_k_n32->request.options;
        else if (stream_k_n64)
            wide_tile = &*stream_k_n64->request.options;
        else if (stream_k_bbs)
            wide_tile = &*stream_k_bbs->request.options;
        else if (selection.solution_index == app::k0_32x64_request.solution_index)
            wide_tile = &app::k0_32x64_configuration;
        else if (selection.solution_index == app::k0_32x64_256_request.solution_index)
            wide_tile = &app::k0_32x64_256_configuration;
        else if (selection.solution_index == app::k0_32x64_256_mfma32_request.solution_index)
            wide_tile = &app::k0_32x64_256_mfma32_configuration;
        else if (selection.solution_index == app::k0_64x32_256_mfma32_request.solution_index)
            wide_tile = &app::k0_64x32_256_mfma32_configuration;
        else if (selection.solution_index == app::k0_64x64_256_mfma32_request.solution_index)
            wide_tile = &app::k0_64x64_256_mfma32_configuration;
        else if (selection.solution_index == app::k0_128x64_512_mfma32_request.solution_index)
            wide_tile = &app::k0_128x64_512_mfma32_configuration;
        else if (selection.solution_index == app::k0_64x128_512_mfma32_request.solution_index)
            wide_tile = &app::k0_64x128_512_mfma32_configuration;
        else if (selection.solution_index == app::k0_128x128_512_mfma32_request.solution_index)
            wide_tile = &app::k0_128x128_512_mfma32_configuration;
        else if (selection.solution_index == app::k0_256x128_512_mfma32_request.solution_index)
            wide_tile = &app::k0_256x128_512_mfma32_configuration;
        else if (selection.solution_index == app::k0_256x256_1024_mfma32_request.solution_index)
            wide_tile = &app::k0_256x256_1024_mfma32_configuration;
        else if (selection.solution_index == app::k0_stream_k_whole_tiles_request.solution_index)
            wide_tile = &app::k0_stream_k_whole_tiles_configuration;
        else if (selection.solution_index == app::k0_stream_k_persistent_request.solution_index)
            wide_tile = &app::k0_stream_k_persistent_configuration;
        else if (selection.solution_index == app::k0_stream_k_tree_pair_request.solution_index)
            wide_tile = &app::k0_stream_k_tree_pair_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_pair_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_pair_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_split2_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_split2_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_mixed_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_mixed_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_split3_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_split3_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_split3_depth64_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_split3_depth64_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_split2_depth128_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_split2_depth128_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_split3_depth128_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_split3_depth128_configuration;
        else if (selection.solution_index == app::k0_stream_k_dynamic_split4_depth128_request.solution_index)
            wide_tile = &app::k0_stream_k_dynamic_split4_depth128_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_b_k_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_b_k_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_a_free_b_k_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_a_free_b_k_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_wide128_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_wide128_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_wide128_panel64_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_wide128_panel64_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_wide128_panel64_fragment_phi_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_wide128_panel64_fragment_phi_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_wide128_panel64_fragment_phi_transpose_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_wide128_panel64_fragment_phi_transpose_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_bounded_global_b_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_bounded_global_b_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_pad_lds_a32_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_pad_lds_a32_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_pad_lds_a32_pgr1_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_pad_lds_a32_pgr1_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_pad_lds_a32_pgr2_rotate_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_pad_lds_a32_pgr2_rotate_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_bounded_global_a_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_bounded_global_a_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_lds_a_offsets_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_lds_a_offsets_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_prefetch2_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_prefetch2_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_wide128_prefetch2_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_wide128_prefetch2_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_32x32_hhs_request.solution_index)
            wide_tile = &*app::k0_stream_k_split4_32x32_hhs_request.options;
        else if (selection.solution_index == app::k0_stream_k_split4_32x64_hhs_request.solution_index)
            wide_tile = &*app::k0_stream_k_split4_32x64_hhs_request.options;
        else if (selection.solution_index == app::k0_stream_k_split4_96x32_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_96x32_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_32x32_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_32x32_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_128x32_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_128x32_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_64x32_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_64x32_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_bf16_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_bf16_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_64x32_bf16_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_64x32_bf16_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_128x32_bf16_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_128x32_bf16_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_128x32_bf16_quad_workspace_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_128x32_bf16_quad_workspace_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_hhs_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_hhs_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_64x32_hhs_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_64x32_hhs_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_128x32_hhs_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_128x32_hhs_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_128x32_hhs_vector_workspace_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_128x32_hhs_vector_workspace_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_128x32_hhs_quad_workspace_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_128x32_hhs_quad_workspace_configuration;
        else if (selection.solution_index == app::k0_stream_k_split4_128x32_hhs_wide128_quad_workspace_request.solution_index)
            wide_tile = &app::k0_stream_k_split4_128x32_hhs_wide128_quad_workspace_configuration;
        else if (selection.solution_index >= app::k0_origami_solution_base &&
                 selection.solution_index - app::k0_origami_solution_base < app::k0_origami_mfma32_configurations.size())
            wide_tile = &app::k0_origami_mfma32_configurations[
                selection.solution_index - app::k0_origami_solution_base];
    }
    if (selection.id == configuration_id::k0 && selection.processor == target::gfx1250) {
#ifndef TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA
        if (selection.solution_index == app::k0_gfx1250_ordinary_256x128_dma_request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "gfx1250 ordinary 256x128 Tensor DMA requires TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA"};
#endif
        if (selection.solution_index == app::k0_16x16_depth64_wmma32_request.solution_index)
            wide_tile = &app::k0_16x16_depth64_wmma32_configuration;
        else if (selection.solution_index == app::k0_16x16_kk_device_alpha_request.solution_index)
            wide_tile = &app::k0_16x16_kk_device_alpha_configuration;
        else if (selection.solution_index == app::k0_gfx1250_ordinary_256x128_request.solution_index
                 || selection.solution_index == app::k0_gfx1250_ordinary_256x128_dma_request.solution_index)
            wide_tile = &app::k0_gfx1250_ordinary_256x128_configuration;
        else if (selection.solution_index == app::k0_gfx1250_ordinary_256x128_mn_request.solution_index)
            wide_tile = &app::k0_gfx1250_ordinary_256x128_mn_configuration;
        else if (selection.solution_index == app::k0_gfx1250_ordinary_256x128_mk_request.solution_index)
            wide_tile = &app::k0_gfx1250_ordinary_256x128_mk_configuration;
        else if (selection.solution_index == app::k0_gfx1250_ordinary_256x128_kk_request.solution_index)
            wide_tile = &app::k0_gfx1250_ordinary_256x128_kk_configuration;
        else if (selection.solution_index == app::k0_64x32_wmma32_request.solution_index)
            wide_tile = &app::k0_64x32_wmma32_configuration;
        else if (selection.solution_index == app::k0_32x64_wmma32_request.solution_index)
            wide_tile = &app::k0_32x64_wmma32_configuration;
        else if (selection.solution_index == app::k0_64x64_wmma32_request.solution_index)
            wide_tile = &app::k0_64x64_wmma32_configuration;
        else {
            const auto profile = std::ranges::find_if(app::k0_gfx1250_static_requests, [&](const auto& entry) {
                return entry.request.solution_index == selection.solution_index;
            });
            if (profile != app::k0_gfx1250_static_requests.end()) {
                wide_tile = &*profile->request.options;
                wmma_static = true;
            }
        }
        wmma_variant = wide_tile != nullptr;
    }
    if (selection.id == configuration_id::k1 && selection.processor == target::gfx1250) {
#if !defined(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA) || !defined(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA) \
    || !defined(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL)
        if (selection.solution_index == app::k1_gfx1250_gridbased_mk_row0_hhs.request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "256x128 M/K HHS requires M-contiguous Tensor DMA, paired 256x128 Tensor DMA and spatial clipping"};
        if (selection.solution_index == app::k1_gfx1250_gridbased_mn_row0_hhs.request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "256x128 M/N HHS requires M-contiguous Tensor DMA, paired 256x128 Tensor DMA and spatial clipping"};
#endif
#if !defined(TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA) || !defined(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA) \
    || !defined(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL)
        if (selection.solution_index == app::k1_gfx1250_gridbased_kn_row0_hhs.request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "256x128 K/N HHS requires HHS Tensor DMA, paired 256x128 Tensor DMA and spatial clipping"};
        if (selection.solution_index == app::k1_gfx1250_gridbased_kk_row0_hhs.request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "256x128 K/K HHS requires HHS Tensor DMA, paired 256x128 Tensor DMA and spatial clipping"};
#endif
#if !defined(TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA) || !defined(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA) \
    || !defined(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL) || !defined(TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT)
        if (selection.solution_index == app::k1_gfx1250_gridbased_kk_row0_hss.request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "256x128 K/K HSS requires its device-alpha option, paired Tensor DMA, spatial clipping and vector C/D"};
#endif
#if !defined(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA) || !defined(TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL) \
    || !defined(TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT)
        if (selection.solution_index == app::k1_gfx1250_gridbased_mk_row0_hss.request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "256x128 M/K HSS requires the paired Tensor DMA, spatial clipping and vector C/D options"};
        if (selection.solution_index == app::k1_gfx1250_gridbased_mn_row0_hss.request.solution_index)
            return diagnostic{error_code::invalid_configuration,
                "256x128 M/N HSS requires the paired Tensor DMA, spatial clipping and vector C/D options"};
#endif
        if (selection.solution_index == app::k1_32x16_wmma32_request.solution_index)
            wide_tile = &app::k1_32x16_wmma32_configuration;
        else if (selection.solution_index == app::k1_16x32_wmma32_request.solution_index)
            wide_tile = &app::k1_16x32_wmma32_configuration;
        else if (selection.solution_index == app::k1_32x32_wmma32_request.solution_index)
            wide_tile = &app::k1_32x32_wmma32_configuration;
        else {
            for (const auto& profile : app::k1_gfx1250_grid_requests) {
                if (selection.solution_index == profile.request.solution_index) {
                    wide_tile = &*profile.request.options;
                    if (selection.options && (selection.options->operands != wide_tile->operands ||
                        selection.options->cd != wide_tile->cd || selection.options->ab != wide_tile->ab ||
                        selection.options->epilogue != wide_tile->epilogue || selection.options->enable_bf16_bias ||
                        selection.options->prefetch_global_read != wide_tile->prefetch_global_read))
                        return diagnostic{error_code::invalid_configuration,
                            "gfx1250 GridBased K1 requires the named operand layout, precision and prefetch 2"};
                    break;
                }
            }
        }
        wmma_variant = wide_tile != nullptr;
    }
#endif
    if(selection.solution_index!=0 && !wide_tile)
        return diagnostic{error_code::unsupported_solution,"Unsupported kernel configuration or solution index"};

    const configuration* expected;
    std::string_view name;
    switch(selection.id) {
    case configuration_id::k0:
        expected=wide_tile ? wide_tile : &app::k0_configuration;
        name="K0";
        break;
    case configuration_id::k1:
        expected=wide_tile ? wide_tile : &app::k1_configuration;
        name="K1";
        break;
    case configuration_id::k0_16x16:
        expected=&app::k0_16x16_configuration;
        name="K0 16x16";
        break;
    default:
        return diagnostic{error_code::unsupported_solution,"Unsupported kernel configuration or solution index"};
    }
    const auto& config=selection.options?*selection.options:*expected;
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
    if (selection.id == configuration_id::k1 && expected->epilogue == epilogue_fields::alpha_beta) {
        const bool supported_operands = config.operands == expected->operands ||
            (selection.processor == target::gfx90a && config.operands.a == contiguous_axis::free);
        if (config.ab != ab_format::f16 || config.cd != expected->cd || !supported_operands ||
            config.enable_bf16_bias ||
            config.prefetch_global_read.value_or(app::k1_prefetch) != app::k1_prefetch)
            return diagnostic{error_code::invalid_configuration,
                              "Compact K1 requires FP16 A/B, the named C/D format, supported operands and prefetch 2"};
    }
    if (gfx90a_fixed_grouped &&
        (config.ab != expected->ab || config.cd != expected->cd || config.operands != expected->operands ||
         config.enable_bf16_bias || config.prefetch_global_read.value_or(app::k1_prefetch) != app::k1_prefetch ||
         config.operand_copy != expected->operand_copy || config.tail_staging != lds_tail_staging::scalar ||
         config.transpose_lds_b || config.lds_b_xor_shift || config.lds_b_padding_bytes))
        return diagnostic{error_code::invalid_configuration,
                          "gfx90a K1 requires the selected C/D type, operand layout, prefetch 2 and LDS staging"};
    if (expected == &app::k1_gfx90a_hhs_configuration &&
        (config.ab != ab_format::f16 || config.cd != cd_format::f16 ||
         (config.operands.a != contiguous_axis::free && config.operands != expected->operands) ||
         config.enable_bf16_bias ||
         config.prefetch_global_read.value_or(app::k1_prefetch) != app::k1_prefetch))
        return diagnostic{error_code::invalid_configuration,
                          "gfx90a K1 HHS requires FP16 A/B/C/D, prefetch 2 and either K/K or A-free operands"};
    const bool fixed_depth = expected->depth_u != app::k1_configuration.depth_u ||
        expected->wave_fragments.size() > 1 || expected->operands.mixed_fp8();
    const bool gfx942_mfma32_64x64 = gfx942_typed && expected->mfma == std::array{32u, 32u, 8u}
        && expected->macro_tile == std::array{64u, 64u};
    if (gfx942_mfma32_64x64 && config.depth_u != 32 && config.depth_u != 64)
        return diagnostic{error_code::invalid_configuration,
                          "gfx942 K1 64x64 MFMA32x32x8 requires DepthU 32 or 64"};
    if (gfx942_typed && fixed_depth && config.depth_u != expected->depth_u)
        return diagnostic{error_code::invalid_configuration,
                          "Fixed gfx942 K1 profile requires DepthU " + std::to_string(expected->depth_u)};
    const bool typed_depth = config.depth_u == 32 || config.depth_u == 64 || config.depth_u == 128;
    if (gfx942_typed &&
        (!typed_depth ||
         config.ab != expected->ab || config.cd != expected->cd || config.operands != expected->operands ||
         config.enable_bf16_bias || config.prefetch_global_read != expected->prefetch_global_read ||
         config.operand_copy != expected->operand_copy || config.tail_staging != lds_tail_staging::scalar ||
         config.transpose_lds_b || config.lds_b_xor_shift || config.lds_b_padding_bytes))
        return diagnostic{error_code::invalid_configuration,
                          expected->operands.a == contiguous_axis::free
                              ? "gfx942 K1 with A contiguous along M requires the selected B layout, C/D type and a verified reduction depth, with FP16 A/B, prefetch 2 and scalar staging"
                              : "gfx942 K/K requires the selected C/D type, DepthU 32, 64 or 128, FP16 A/B, prefetch 2 and scalar staging"};
    if (gfx942_bbs &&
        (config.ab != expected->ab || config.cd != expected->cd || config.operands != expected->operands ||
         !config.enable_bf16_bias || config.prefetch_global_read != expected->prefetch_global_read ||
         config.operand_copy != expected->operand_copy || config.tail_staging != lds_tail_staging::scalar ||
         config.transpose_lds_b || config.lds_b_xor_shift || config.lds_b_padding_bytes))
        return diagnostic{error_code::invalid_configuration,
                          expected->operands.b == contiguous_axis::reduction
                              ? "gfx942 K1 BBS requires BF16 A/B/C/D, K/K operands, prefetch 2 and the named staging mode"
                              : "gfx942 K1 BBS requires BF16 A/B/C/D, K/N operands, prefetch 2 and scalar staging"};
    if (selection.processor == target::gfx942 && selection.id == configuration_id::k0 &&
        app::is_gfx942_hhs_depth128_solution(selection.solution_index) &&
        (config.ab != ab_format::f16 || config.cd != cd_format::f16 ||
         config.operands != expected->operands || config.enable_bf16_bias ||
         config.prefetch_global_read != global_read_prefetch::two_blocks_ahead))
        return diagnostic{error_code::invalid_configuration,
                          "gfx942 HHS DepthU128 requires FP16 A/B/C/D, A-K/B-K operands and prefetch 2"};
    if (selection.processor == target::gfx942 && selection.id == configuration_id::k0
        && app::is_k0_gfx942_mfma16_solution(selection.solution_index)
        && (config.operand_copy != lds_operand_copy::ordinary
            || config.tail_staging != lds_tail_staging::scalar || config.transpose_lds_b))
        return diagnostic{error_code::invalid_configuration,
                          "gfx942 deep MFMA16 tiles require ordinary scalar LDS staging"};
#endif
    auto supported_geometry = *expected;
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
    if (gfx942_typed)
        supported_geometry.depth_u = config.depth_u;
    const bool gfx942_compact = selection.processor == target::gfx942 && expected->epilogue == epilogue_fields::alpha_beta;
    const bool gfx90a_depth64 = selection.processor == target::gfx90a && app::supports_k1_gfx90a_depth64(selection.solution_index);
    const bool gfx942_rectangular = selection.processor == target::gfx942 && selection.id == configuration_id::k1 &&
        app::is_k1_gfx942_rectangular_tile(expected->macro_tile);
    if (gfx942_rectangular && ((config.depth_u != 32 && config.depth_u != 64 && config.depth_u != 128) ||
        config.operand_copy != lds_operand_copy::ordinary || config.tail_staging != lds_tail_staging::scalar ||
        config.transpose_lds_b || config.lds_b_xor_shift || config.lds_b_padding_bytes))
        return diagnostic{error_code::invalid_configuration,
            "gfx942 K1 64x16 and 16x64 require DepthU 32, 64, or 128 and scalar LDS staging"};
    const bool compact_deep = gfx942_compact && (config.depth_u == 64 || config.depth_u == 128);
    if (selection.id == configuration_id::k1 && ((gfx90a_depth64 && config.depth_u == 64) || compact_deep)) {
        const bool supported_layout = config.operands.a == contiguous_axis::free ||
            (config.operands.a == contiguous_axis::reduction && config.operands.b == contiguous_axis::reduction);
        if (config.ab != ab_format::f16 || config.cd != expected->cd || config.enable_bf16_bias ||
            !supported_layout || config.prefetch_global_read.value_or(app::k1_prefetch) != app::k1_prefetch ||
            config.operand_copy != lds_operand_copy::ordinary ||
            config.tail_staging != lds_tail_staging::scalar ||
            (config.depth_u == 128 && (config.transpose_lds_b || config.lds_b_xor_shift || config.lds_b_padding_bytes)))
            return diagnostic{error_code::invalid_configuration,
                gfx942_compact ? "gfx942 compact K1 deep prefetch requires A-free/B-K operands and scalar staging"
                               : "gfx90a K1 DepthU64 requires K/K or A-free HSS or HHS operands and prefetch 2"};
        supported_geometry.depth_u = config.depth_u;
    }
    if (app::is_k1_gfx942_full_typed(selection)) {
        if (config.ab != ab_format::f16 || (config.cd != cd_format::f32 && config.cd != cd_format::f16) ||
            config.operands != expected->operands || config.enable_bf16_bias ||
            config.prefetch_global_read.value_or(app::k1_prefetch) != app::k1_prefetch ||
            config.operand_copy != lds_operand_copy::ordinary ||
            config.tail_staging != lds_tail_staging::scalar || config.transpose_lds_b ||
            config.lds_b_xor_shift || config.lds_b_padding_bytes)
            return diagnostic{error_code::invalid_configuration,
                "gfx942 full K1 deep prefetch requires FP16 A/B, FP32 or FP16 C/D, K/N operands, prefetch 2 and scalar staging"};
        supported_geometry.depth_u = config.depth_u;
        supported_geometry.launch_layout = app::k1_full_launch_layout(config.cd);
    }
    if ((selection.processor == target::gfx950 ||
         (selection.processor == target::gfx90a && selection.solution_index == 0
          && config.narrow_split_workspace)) && selection.id == configuration_id::k0
        && app::supports_k0_depth64(selection.solution_index) && config.depth_u == 64
        && config.operand_copy == lds_operand_copy::ordinary
        && config.tail_staging == lds_tail_staging::scalar && !config.transpose_lds_b)
        supported_geometry.depth_u = 64;
#endif
    const auto split = config.narrow_split_workspace;
    const bool two_workspace_planes = split && split->planes == split_workspace_planes::two &&
        split->order == split_workgroup_order::interleaved;
    const bool four_workspace_planes = split && split->planes == split_workspace_planes::four;
    const auto split_tile_rows = four_workspace_planes ? 128u : 96u;
    const bool gfx942_split_geometry = selection.processor == target::gfx942 &&
        app::is_k0_gfx942_mfma16_solution(selection.solution_index) &&
        config.macro_tile == std::array{split_tile_rows, 128u};
    const bool gfx942_hhs_split = gfx942_split_geometry && config.ab == ab_format::f16 &&
        (two_workspace_planes || (four_workspace_planes && split->order == split_workgroup_order::round_robin));
    const bool gfx942_bbs_split = gfx942_split_geometry && config.ab == ab_format::bf16 &&
        config.epilogue == epilogue_fields::alpha_beta && four_workspace_planes &&
        split->order == split_workgroup_order::interleaved;
    if (split) {
        const bool compact = (gfx942_hhs_split || gfx942_bbs_split) && config.epilogue == epilogue_fields::alpha_beta;
        if (compact)
            supported_geometry.epilogue = epilogue_fields::alpha_beta;
        supported_geometry.launch_layout = compact
            ? app::k0_compact_split_layout(config.ab) : app::k0_narrow_split_layout(config.ab);
    }
    if (gfx90a_mfma_32x32x8 &&
        (config.cd != expected->cd || config.operands != expected->operands ||
         config.prefetch_global_read != expected->prefetch_global_read ||
         config.operand_copy != lds_operand_copy::ordinary || config.enable_bf16_bias))
        return diagnostic{error_code::invalid_configuration,
            "gfx90a MFMA 32x32x8 requires the named HSS or HHS packet, A-free/B-K operands and prefetch 2"};

    const auto invalid=invalid_configuration_field(config,supported_geometry);
    if(!invalid.empty())
        return diagnostic{error_code::invalid_configuration,
            "Unsupported "+std::string(name)+" "+std::string(invalid)};

#if !defined(TL_ENABLE_LLVM_ORDINARY) || LLVM_VERSION_MAJOR < 22
    if (selection.processor == target::gfx1250)
        return diagnostic{error_code::unsupported_target,"gfx1250 requires the ROCm LLVM 22 SDK"};
#endif
    if (selection.processor == target::gfx1100 || selection.processor == target::gfx1200 ||
        selection.processor == target::gfx1201) {
        const auto* processor = selection.processor == target::gfx1100 ? "gfx1100" :
            selection.processor == target::gfx1200 ? "gfx1200" : "gfx1201";
#ifdef TL_ENABLE_LLVM_LTO
        return diagnostic{error_code::unsupported_target, std::string(processor) + " requires device LTO off"};
#endif
        if (config.prefetch_global_read && *config.prefetch_global_read != global_read_prefetch::none)
            return diagnostic{error_code::invalid_configuration, std::string(processor) + " requires PrefetchGlobalRead 0"};
    }
    const bool wide_mfma = wide_tile && config.mfma[2] == 32;
    if (wmma_static &&
        (config.prefetch_global_read != expected->prefetch_global_read || config.enable_bf16_bias ||
         config.ab != expected->ab || config.cd != expected->cd || config.operands != expected->operands ||
         config.narrow_split_workspace || config.epilogue != expected->epilogue))
        return diagnostic{error_code::invalid_configuration,
                          expected->operands.a == contiguous_axis::reduction
                              ? "gfx1250 StaticGrid requires HHS, K-contiguous A/B operands, and prefetch 2"
                              : "gfx1250 StaticGrid requires HHS, A-free/B-K operands, and prefetch 2"};
    if (!wmma_static && config.schedule != tile_schedule::ordinary &&
        (config.prefetch_global_read != expected->prefetch_global_read ||
         config.enable_bf16_bias != expected->enable_bf16_bias ||
         config.cd != expected->cd || config.ab != expected->ab ||
         config.operands != expected->operands || config.narrow_split_workspace ||
         config.epilogue != epilogue_fields::scale_bias_activation))
        return diagnostic{error_code::invalid_configuration, "Unsupported gfx950 Stream-K configuration"};
    const bool stream_k_wide128 = expected->stream_k_parts == stream_k_part_count::four
        && expected->operand_copy == lds_operand_copy::register_128;
    if (stream_k_wide128 && config.operand_copy != lds_operand_copy::register_128)
        return diagnostic{error_code::invalid_configuration,
            "The Stream-K wide128 profile requires 128-bit register loads"};
    if (!config.wave_fragments.fits(4)
        && ((!stream_k_wide128 && config.operand_copy != lds_operand_copy::ordinary)
            || config.tail_staging != lds_tail_staging::scalar
            || config.transpose_lds_b != expected->transpose_lds_b
            || config.lds_b_xor_shift || config.lds_b_padding_bytes))
        return diagnostic{error_code::invalid_configuration,
            "Origami tiles with more than four fragments on one axis require ordinary scalar LDS staging"};
    const bool device_alpha_variant = expected == &app::k0_16x16_kk_device_alpha_configuration;
    if (device_alpha_variant && config.operands != expected->operands)
        return diagnostic{error_code::invalid_configuration, "gfx1250 device alpha requires K/K operands"};
    if ((expected == &app::k0_16x16_depth64_wmma32_configuration || device_alpha_variant) &&
        (config.prefetch_global_read != global_read_prefetch::two_blocks_ahead ||
         config.ab != ab_format::f16 || config.cd != cd_format::f32 || config.enable_bf16_bias))
        return diagnostic{error_code::invalid_configuration,
            "gfx1250 16x16 DepthU64 requires prefetch 2, FP16 A/B, FP32 C/D and FP16 or FP32 bias"};
    const bool gfx1250_ordinary_kk = expected == &app::k0_gfx1250_ordinary_256x128_kk_configuration;
    const bool gfx1250_ordinary_256x128 = gfx1250_ordinary_kk
        || expected == &app::k0_gfx1250_ordinary_256x128_configuration
        || expected == &app::k0_gfx1250_ordinary_256x128_mn_configuration
        || expected == &app::k0_gfx1250_ordinary_256x128_mk_configuration;
    if (gfx1250_ordinary_256x128 &&
        (config.ab != ab_format::f16 || config.cd != cd_format::f32 || config.operands != expected->operands
         || config.enable_bf16_bias || config.epilogue != expected->epilogue
         || config.prefetch_global_read != global_read_prefetch::two_blocks_ahead)) {
        const auto* layout = gfx1250_ordinary_kk ? "K/K" :
            expected->operands.a == contiguous_axis::reduction ? "K/N" :
            expected->operands.b == contiguous_axis::reduction ? "M/K" : "M/N";
        const auto* alpha = gfx1250_ordinary_kk ? "host or device alpha" : "host alpha";
        return diagnostic{error_code::invalid_configuration,
            "gfx1250 ordinary 256x128 DepthU64 requires " + std::string(layout) +
            " HSS, " + alpha + " and prefetch 2"};
    }
    if (wmma_variant && config.prefetch_global_read == global_read_prefetch::none)
        return diagnostic{error_code::invalid_configuration, "gfx1250 wave fragments require prefetch 1 or 2"};
    if (selection.id == configuration_id::k0 && wide_tile && !wmma_variant && !wide_mfma &&
        config.prefetch_global_read != global_read_prefetch::two_blocks_ahead)
        return diagnostic{error_code::invalid_configuration,"K0 32x64 MFMA16 requires PrefetchGlobalRead 2"};

    const bool preshuffled = config.operands.preshuffled();
    const bool selected_preshuffled = wide_tile == &app::k0_preshuffled_configuration;
    if (preshuffled != selected_preshuffled ||
        (preshuffled &&
         (config.operands != app::k0_preshuffled_configuration.operands ||
          config.prefetch_global_read != global_read_prefetch::two_blocks_ahead ||
          config.ab != ab_format::f16 || config.cd != cd_format::f32)))
        return diagnostic{error_code::invalid_configuration,
            "Preshuffled operands require gfx942 K0 32x16, FP16 A, PGR2, and strided B"};
    const bool selected_fp8 = expected->operands.mixed_fp8();
    if (selected_fp8 != config.operands.mixed_fp8() || config.epilogue != supported_geometry.epilogue ||
        (selected_fp8 && (config.operands != expected->operands || config.cd != cd_format::f16 ||
                          config.ab != ab_format::f16 || config.enable_bf16_bias || config.narrow_split_workspace)))
        return diagnostic{error_code::invalid_configuration,
            "Mixed FP8 requires a named gfx942 FP16/FNUZ configuration and its launch schema"};
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
    const auto k1_prefetch = config.prefetch_global_read.value_or(app::k1_prefetch);
    const bool k1_fp16_staging = selection.id == configuration_id::k1 &&
        config.depth_u == 32 && config.ab == ab_format::f16 && config.cd == cd_format::f32 &&
        config.epilogue == epilogue_fields::scale_bias_activation &&
        config.tail_staging == lds_tail_staging::scalar && !config.enable_bf16_bias;
    const bool gfx942_k1_prefetch = k1_fp16_staging && selection.processor == target::gfx942 &&
        selection.solution_index == app::k1_request.solution_index && config.operands == operand_layout{} &&
        (config.operand_copy == lds_operand_copy::ordinary || config.operand_copy == lds_operand_copy::register_128 ||
         config.operand_copy == lds_operand_copy::register_128_a ||
         config.operand_copy == lds_operand_copy::register_128_b) &&
        k1_prefetch <= global_read_prefetch::two_blocks_ahead;
    const bool gfx942_k1_rotate = expected == &app::k1_gfx942_register128_rotate_configuration;
    if (gfx942_k1_rotate && (!k1_fp16_staging || config.operands != expected->operands ||
        config.operand_copy != expected->operand_copy || k1_prefetch != app::k1_prefetch))
        return diagnostic{error_code::invalid_configuration,
            "gfx942 K1 register rotation requires HSS K/N operands, both-wide staging and prefetch 2"};
    const bool gfx942_k1_register128 = (gfx942_k1_prefetch || gfx942_k1_rotate)
        && register_128_copy(config.operand_copy);
    const bool gfx90a_k1_register128 = k1_fp16_staging && register_128_copy(config.operand_copy) &&
        config.operand_copy != lds_operand_copy::register_128_a && selection.processor == target::gfx90a &&
        selection.solution_index == app::k1_32x32_mfma16_request.solution_index &&
        config.operands == operand_layout{contiguous_axis::reduction, contiguous_axis::reduction} &&
        k1_prefetch <= global_read_prefetch::two_blocks_ahead;
    const bool gfx942_paired = gfx942_typed &&
        (selection.solution_index == app::k1_gfx942_row281_paired_request.request.solution_index ||
         selection.solution_index == app::k1_gfx942_row281_bounded_request.request.solution_index ||
         selection.solution_index == app::k1_gfx942_row281_unroll_request.request.solution_index ||
         selection.solution_index == app::k1_gfx942_row245_paired_request.request.solution_index ||
         selection.solution_index == app::k1_gfx942_row245_bounded_request.request.solution_index ||
         selection.solution_index == app::k1_gfx942_row399_paired_request.request.solution_index ||
         selection.solution_index == app::k1_gfx942_row399_hss_paired_request.request.solution_index);
    const bool gfx942_bbs_paired = gfx942_bbs &&
        selection.solution_index == app::k1_gfx942_row93_bbs_paired_request.request.solution_index;
    const bool k1_store64 = (gfx90a_fixed_grouped || gfx942_paired || gfx942_bbs_paired)
        && lds_store_64(expected->operand_copy);
#else
    const bool gfx942_k1_register128 = false;
    const bool gfx90a_k1_register128 = false;
    const bool k1_store64 = false;
#endif
    if (config.operand_copy == lds_operand_copy::register_128_a && !gfx942_k1_register128)
        return diagnostic{error_code::invalid_configuration,
            "register128-a requires gfx942 K1 16x16 HSS with K/N operands and DepthU32"};
    if (explicit_register_128_b_copy(config.operand_copy) && !gfx90a_k1_register128 && !gfx942_k1_register128)
        return diagnostic{error_code::invalid_configuration,
            "Explicit wide B requires the gfx90a 32x32 K/K profile or the gfx942 16x16 K/N B-only profile"};
    if (config.operands != operand_layout{} && !gfx90a_k1_register128) {
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
        const bool supported_target = selection.processor == target::gfx90a || selection.processor == target::gfx942 ||
            selection.processor == target::gfx950 || selection.processor == target::gfx1100 ||
            selection.processor == target::gfx1250 || selection.processor == target::gfx1200 ||
            selection.processor == target::gfx1201;
        const auto known = [](contiguous_axis axis) {
            return axis == contiguous_axis::reduction || axis == contiguous_axis::free;
        };
        const bool supported_copy = config.operand_copy == lds_operand_copy::ordinary
            || (k1_store64 && config.operand_copy == expected->operand_copy);
        const bool supported = supported_target && known(config.operands.a) && known(config.operands.b) &&
            supported_copy && config.tail_staging == lds_tail_staging::scalar;
#else
        const bool supported = false;
#endif
        if (!supported)
            return diagnostic{error_code::invalid_configuration,
                "Alternate operand layouts require scalar LLVM operand loads and ordinary copies"};
    }

    if (config.lds_b_xor_shift && (!wide_mfma || *config.lds_b_xor_shift > 4))
        return diagnostic{error_code::invalid_configuration,
            "LDS B permutation requires gfx950 MFMA32 and a row shift from 0 through 4"};

    if (config.lds_b_padding_bytes &&
        (!wide_mfma ||
         !app::valid_k0_wide_mfma_lds_b_padding(*config.lds_b_padding_bytes)))
        return diagnostic{error_code::invalid_configuration,
            "LDS B padding is configurable for gfx950 K0 MFMA32 in multiples of 8 through 96 bytes"};

    const bool separate_gfx90a_tail = selection.processor == target::gfx90a
        && selection.id == configuration_id::k0 && config.tail_staging == lds_tail_staging::separate
        && config.prefetch_global_read.value_or(global_read_prefetch::next_block) == global_read_prefetch::next_block
        && config.operand_copy == lds_operand_copy::ordinary;
    if (config.tail_staging != lds_tail_staging::scalar && !separate_gfx90a_tail &&
        (!wide_mfma ||
         (config.tail_staging != lds_tail_staging::guarded && config.tail_staging != lds_tail_staging::separate)))
        return diagnostic{error_code::invalid_configuration,
            "Experimental LDS K tails require gfx950 K0 MFMA32 or a separate gfx90a K0 tail at prefetch 1"};

    if (config.transpose_lds_b && !wide_mfma)
        return diagnostic{error_code::invalid_configuration, "Transposing LDS reads require gfx950 K0 MFMA32"};

    if (config.operand_copy == lds_operand_copy::interleaved_128 &&
        config.prefetch_global_read == global_read_prefetch::none)
        return diagnostic{error_code::invalid_configuration,
            "Interleaved LDS transfers require prefetch 1 or 2"};

    const auto [tile_m, tile_n] = config.macro_tile;
    const bool gfx942_k1_four_columns = selection.processor == target::gfx942 &&
        selection.id == configuration_id::k1 && (tile_m == 16 || tile_m == 48) && tile_n == 256 &&
        config.depth_u == 32 && config.wave_fragments == fragment_grid{tile_m / 16, 4};
    if (!gfx90a_mfma_32x32x8 && !gfx942_k1_four_columns &&
        (tile_m == 256 || tile_n == 256) && config.wave_fragments.fits(4) &&
        config.operand_copy != lds_operand_copy::direct_128)
        return diagnostic{error_code::invalid_configuration,
            "gfx950 256-wide tiles require direct128 compact LDS staging"};

    if (lds_store_64(config.operand_copy) && (!k1_store64 || config.operand_copy != expected->operand_copy))
        return diagnostic{error_code::invalid_configuration, "64-bit LDS stores require a verified named grouped kernel"};
    if (config.operand_copy != lds_operand_copy::ordinary && !lds_store_64(config.operand_copy)) {
        const auto width = lds_copy_bytes(config.operand_copy);
        const bool older_cdna = selection.processor == target::gfx90a || selection.processor == target::gfx942;
        const bool complete_vectors = width != 0 &&
            (config.depth_u * std::min(tile_m, tile_n)) % (config.max_workgroup_size * (width / 2)) == 0;
        const bool supported = width == 4 ? older_cdna && selection.id == configuration_id::k0
            : width == 16 && (wide_mfma || gfx942_k1_register128 || gfx90a_k1_register128);
        // Each widened gfx90a K1 operand assigns 128 complete groups to part of the workgroup.
        if (!supported || (!complete_vectors && !gfx90a_k1_register128) || config.lds_b_padding_bytes ||
            config.tail_staging == lds_tail_staging::guarded)
            return diagnostic{error_code::invalid_configuration,
                "LDS transfer width requires a supported K0 target, complete vectors and compact LDS"};
    }

    if (config.prefetch_global_read) {
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
        const bool supported = (selection.id == configuration_id::k0 ||
            (selection.id == configuration_id::k1 &&
             (selection.processor == target::gfx1100 || selection.processor == target::gfx1250 ||
              selection.processor == target::gfx1200 || selection.processor == target::gfx1201 || wide_tile ||
              gfx942_k1_prefetch))) &&
            *config.prefetch_global_read <= global_read_prefetch::two_blocks_ahead;
#else
        const bool supported = false;
#endif
        if (!supported)
            return diagnostic{error_code::invalid_configuration,
                              "Unsupported " + std::string(name) + " PrefetchGlobalRead"};
    }
    if (selection.scheduler != llvm_scheduler::default_strategy) {
#ifdef TL_ENABLE_LLVM_ORDINARY
        const bool supported = selection.processor == target::gfx90a && selection.id == configuration_id::k0;
#else
        const bool supported = false;
#endif
        if (!supported)
            return diagnostic{error_code::invalid_configuration, "Experimental LLVM schedulers require gfx90a K0"};
    }

    const bool gfx90a_split = selection.processor == target::gfx90a && selection.solution_index == 0 &&
        two_workspace_planes;
    const operand_layout split_operands{
        gfx942_bbs_split ? contiguous_axis::free : contiguous_axis::reduction, contiguous_axis::reduction};
    if (split &&
        ((!gfx90a_split && !gfx942_hhs_split && !gfx942_bbs_split) || selection.id != configuration_id::k0
         || (config.ab == ab_format::f16 ? config.cd != cd_format::f16 : config.cd != cd_format::bf16)
         || config.depth_u != 64 || config.operands != split_operands
         || config.prefetch_global_read != global_read_prefetch::two_blocks_ahead))
        return diagnostic{error_code::invalid_configuration,
            "Narrow split workspace requires gfx90a base K0 (two planes), gfx942 HHS "
            "(96x128 two planes or 128x128 four planes), or gfx942 compact BBS "
            "(128x128 four planes), with DepthU64 and prefetch 2"};
    if (config.ab == ab_format::bf16) {
#ifdef TL_ENABLE_LLVM_ORDINARY
        const bool mfma16 = config.mfma[2] == 16
            && (selection.processor == target::gfx90a || selection.processor == target::gfx942
                || selection.processor == target::gfx950);
        const bool mfma32 = config.mfma[2] == 32 && selection.processor == target::gfx950
            && selection.id == configuration_id::k0
            && (selection.solution_index == app::k0_32x64_256_mfma32_request.solution_index
                || selection.solution_index == app::k0_stream_k_split4_bf16_request.solution_index
                || selection.solution_index == app::k0_stream_k_split4_64x32_bf16_request.solution_index
                || selection.solution_index == app::k0_stream_k_split4_128x32_bf16_request.solution_index
                || selection.solution_index == app::k0_stream_k_split4_128x32_bf16_quad_workspace_request.solution_index
                || stream_k_bbs || stream_k_n32 || stream_k_n64)
            && config.operand_copy == lds_operand_copy::ordinary
            && config.tail_staging == lds_tail_staging::scalar && !config.transpose_lds_b;
        const bool gfx942_grouped_mfma32 = selection.processor == target::gfx942 &&
            selection.id == configuration_id::k1 && selection.solution_index ==
                app::k1_gfx942_row919_bbs_mfma32_request.request.solution_index;
        const bool supported = mfma16 || mfma32 || gfx942_grouped_mfma32;
#else
        const bool supported = false;
#endif
        if (!supported)
            return diagnostic{error_code::invalid_configuration,
                "BF16 A and B require LLVM MFMA16 on CDNA or a verified MFMA32 configuration"};
    }
#ifndef TL_ENABLE_LLVM_ORDINARY
    if (config.enable_bf16_bias)
        return diagnostic{error_code::invalid_configuration,
            "BF16 bias requires the whole-function LLVM generator"};
    if (config.cd == cd_format::f16)
        return diagnostic{error_code::invalid_configuration,
            "FP16 C and D require the whole-function LLVM generator"};
    if (config.cd == cd_format::bf16)
        return diagnostic{error_code::invalid_configuration,
            "BF16 C and D require the whole-function LLVM generator"};
#endif
    return &config;
}

#ifdef TL_ENABLE_LLVM_ORDINARY
codegen::layout_view gfx942_mfma16_layout(ab_format ab, cd_format cd) {
    using codegen::Value;
    static constexpr std::array f16_ab{
        app::k0_launch_argument_layout, app::k0_hhs_argument_layout,
        app::k0_argument_layout(Value::F16Pointer, Value::BF16Pointer),
    };
    static constexpr std::array bf16_ab{
        app::k0_argument_layout(Value::BF16Pointer, Value::F32Pointer),
        app::k0_argument_layout(Value::BF16Pointer, Value::F16Pointer),
        app::k0_bbs_argument_layout,
    };
    const auto& layouts = ab == ab_format::bf16 ? bf16_ab : f16_ab;
    switch(cd) {
    case cd_format::f16: return layouts[1];
    case cd_format::bf16: return layouts[2];
    case cd_format::f32: return layouts[0];
    }
    throw std::invalid_argument("Unsupported gfx942 C/D format");
}
#endif

}

std::optional<diagnostic> validate_request(const request& selection) {
    const auto resolved = resolve_configuration(selection);
    if (const auto* failure = std::get_if<diagnostic>(&resolved))
        return *failure;
    return std::nullopt;
}

result<generated> generate(const request& selection) {
    const auto resolved = resolve_configuration(selection);
    const auto* chosen = std::get_if<const configuration*>(&resolved);
    if (!chosen)
        return std::get<diagnostic>(resolved);
    try {
#ifdef TL_ENABLE_LLVM_ORDINARY
        auto config = **chosen;
        if (selection.processor == target::gfx942 && selection.id == configuration_id::k0
            && app::is_k0_gfx942_mfma16_solution(selection.solution_index)
            && config.epilogue == epilogue_fields::scale_bias_activation)
            config.launch_layout = gfx942_mfma16_layout(config.ab, config.cd);
        using codegen::llvm_ordinary::grouped_tensor_dma;
        auto tensor_dma = grouped_tensor_dma::off;
#ifdef TL_LLVM_GFX1250_K0_256X128_TENSOR_DMA
        if (selection.processor == target::gfx1250 && selection.id == configuration_id::k0
            && selection.solution_index == app::k0_gfx1250_ordinary_256x128_dma_request.solution_index)
            tensor_dma = grouped_tensor_dma::ab_depth_loop;
#endif
#if defined(TL_LLVM_GFX1250_K1_TENSOR_DMA_MODE) || defined(TL_LLVM_GFX1250_K1_KK_TENSOR_DMA_MODE) \
    || defined(TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA) || defined(TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA) \
    || defined(TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA)
        if (selection.processor == target::gfx1250 && selection.id == configuration_id::k1) {
#ifdef TL_LLVM_GFX1250_K1_TENSOR_DMA_MODE
            if (selection.solution_index == app::k1_gfx1250_gridbased_kn_hss_solution)
                tensor_dma = grouped_tensor_dma::TL_LLVM_GFX1250_K1_TENSOR_DMA_MODE;
#endif
#ifdef TL_LLVM_GFX1250_K1_KK_TENSOR_DMA_MODE
            if (selection.solution_index == app::k1_gfx1250_gridbased_kk_hss_solution)
                tensor_dma = grouped_tensor_dma::TL_LLVM_GFX1250_K1_KK_TENSOR_DMA_MODE;
#endif
#ifdef TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA
            if (selection.solution_index == app::k1_gfx1250_gridbased_kn_hhs_solution) {
#if defined(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL)
                tensor_dma = grouped_tensor_dma::ab_depth_loop_clipped_spatial;
#elif defined(TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K)
                tensor_dma = grouped_tensor_dma::ab_depth_loop_clipped_k;
#else
                tensor_dma = grouped_tensor_dma::ab_depth_loop;
#endif
            } else if (selection.solution_index == app::k1_gfx1250_gridbased_kk_hhs_solution) {
#ifdef TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL
                tensor_dma = grouped_tensor_dma::ab_depth_loop_clipped_spatial;
#else
                tensor_dma = grouped_tensor_dma::ab_depth_loop;
#endif
            }
#endif
#ifdef TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA
            const bool m_contiguous_hhs = selection.solution_index == app::k1_gfx1250_gridbased_mk_hhs_solution
                || selection.solution_index == app::k1_gfx1250_gridbased_mn_hhs_solution;
            if (m_contiguous_hhs || selection.solution_index == app::k1_gfx1250_gridbased_mk_hss_solution
                || selection.solution_index == app::k1_gfx1250_gridbased_mn_hss_solution) {
#ifdef TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL
                tensor_dma = m_contiguous_hhs ? grouped_tensor_dma::ab_depth_loop_clipped_spatial
                                              : grouped_tensor_dma::ab_depth_loop;
#else
                tensor_dma = grouped_tensor_dma::ab_depth_loop;
#endif
            }
#endif
#ifdef TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL
            const auto index = selection.solution_index;
            const bool small_hss = index == app::k1_gfx1250_gridbased_kn_hss_solution
                || index == app::k1_gfx1250_gridbased_kk_hss_solution
                || index == app::k1_gfx1250_gridbased_mk_hss_solution
                || index == app::k1_gfx1250_gridbased_mn_hss_solution;
            if (small_hss && tensor_dma == grouped_tensor_dma::ab_depth_loop)
                tensor_dma = grouped_tensor_dma::ab_depth_loop_clipped_spatial;
#endif
#ifdef TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA
            if (selection.solution_index == app::k1_gfx1250_gridbased_kn_row0_hss.request.solution_index ||
                selection.solution_index == app::k1_gfx1250_gridbased_mn_row0_hss.request.solution_index ||
                selection.solution_index == app::k1_gfx1250_gridbased_mk_row0_hss.request.solution_index ||
                selection.solution_index == app::k1_gfx1250_gridbased_kk_row0_hss.request.solution_index ||
                selection.solution_index == app::k1_gfx1250_gridbased_kn_row0_hhs.request.solution_index ||
                selection.solution_index == app::k1_gfx1250_gridbased_mk_row0_hhs.request.solution_index ||
                selection.solution_index == app::k1_gfx1250_gridbased_mn_row0_hhs.request.solution_index ||
                selection.solution_index == app::k1_gfx1250_gridbased_kk_row0_hhs.request.solution_index) {
#ifdef TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL
                tensor_dma = grouped_tensor_dma::ab_depth_loop_clipped_spatial;
#else
                tensor_dma = grouped_tensor_dma::ab_depth_loop;
#endif
            }
#endif
        }
#endif
        return codegen::llvm_ordinary::generate(selection.processor, selection.id, config, nullptr,
            selection.scheduler, codegen::llvm_ordinary::default_pipeline(), tensor_dma);
#else
        const auto& config = **chosen;
        std::ostringstream out;
        out.exceptions(std::ios::badbit|std::ios::failbit);
        std::string symbol;
        decltype(&codegen::lower_llvm_split_count) lower_split_count=nullptr;
#ifdef TL_ENABLE_LLVM_CODEGEN
        if(selection.id==configuration_id::k0) lower_split_count=codegen::lower_llvm_split_count;
#endif
        const bool grouped=selection.id==configuration_id::k1;
        const auto descriptor=grouped?codegen::write_k1_kernel(out,config)
                                     :codegen::write_ordinary_kernel(out,config,symbol,lower_split_count);
        const auto layout=config.launch_layout;
        return generated{{std::string(descriptor.symbol),
            {{layout.slots.begin(),layout.slots.end()},layout.payload_bytes,layout.segment_bytes,layout.segment_alignment},
            descriptor.registers,descriptor.group_segment_bytes,descriptor.private_segment_bytes,descriptor.max_workgroup_size},
            {"kernel.s",std::move(out).str()}};
#endif
    } catch(const std::exception& error) {
        return diagnostic{error_code::generation_failed,error.what()};
    }
}

}
