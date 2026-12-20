// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "gemm-launch-fields.hpp"

namespace tensilelite::app {

inline constexpr std::array<codegen::Argument,4> pointer_array_launch_fields{{
    {"batchOffsetD", codegen::Value::U64},
    {"batchOffsetC", codegen::Value::U64},
    {"batchOffsetA", codegen::Value::U64},
    {"batchOffsetB", codegen::Value::U64},
}};

inline constexpr auto k0_launch_fields=[] {
    std::array<codegen::Argument,gemm_launch_fields.size()+pointer_array_launch_fields.size()> fields{};
    auto next=std::copy(gemm_launch_fields.begin(),gemm_launch_fields.end(),fields.begin());
    std::copy(pointer_array_launch_fields.begin(),pointer_array_launch_fields.end(),next);
    return fields;
}();

inline constexpr codegen::Layout<k0_launch_fields.size()> k0_launch_argument_layout =
    codegen::make_packed_launch_argument_layout(k0_launch_fields);

constexpr auto k0_argument_layout(codegen::Value ab, codegen::Value cd) {
    auto fields = k0_launch_fields;
    const auto set_type = [&](matrix_launch_field field, codegen::Value type) {
        fields[static_cast<std::size_t>(field)].type = type;
    };
    set_type(matrix_launch_field::a, ab);
    set_type(matrix_launch_field::b, ab);
    set_type(matrix_launch_field::d, cd);
    set_type(matrix_launch_field::c, cd);
    return codegen::make_packed_launch_argument_layout(fields);
}

constexpr void set_fp8_matrix_types(std::span<codegen::Argument> fields, matrix_launch_field side) {
    fields[static_cast<std::size_t>(side)].type = codegen::Value::FP8FnuzPointer;
    fields[static_cast<std::size_t>(matrix_launch_field::c)].type = codegen::Value::F16Pointer;
    fields[static_cast<std::size_t>(matrix_launch_field::d)].type = codegen::Value::F16Pointer;
}

constexpr auto alpha_beta_launch_layout(codegen::Value a, codegen::Value b, codegen::Value cd) {
    std::array<codegen::Argument, gemm_base_launch_fields.size() + pointer_array_launch_fields.size()> fields{};
    const auto next = std::copy(gemm_base_launch_fields.begin(), gemm_base_launch_fields.end(), fields.begin());
    std::copy(pointer_array_launch_fields.begin(), pointer_array_launch_fields.end(), next);
    fields[static_cast<std::size_t>(matrix_launch_field::a)].type = a;
    fields[static_cast<std::size_t>(matrix_launch_field::b)].type = b;
    fields[static_cast<std::size_t>(matrix_launch_field::c)].type = cd;
    fields[static_cast<std::size_t>(matrix_launch_field::d)].type = cd;
    return codegen::make_packed_launch_argument_layout(fields);
}

constexpr auto unscaled_fp8_launch_layout(matrix_launch_field side) {
    const auto a = side == matrix_launch_field::a ? codegen::Value::FP8FnuzPointer : codegen::Value::F16Pointer;
    const auto b = side == matrix_launch_field::b ? codegen::Value::FP8FnuzPointer : codegen::Value::F16Pointer;
    return alpha_beta_launch_layout(a, b, codegen::Value::F16Pointer);
}

inline constexpr std::array<codegen::Argument, 2> scalar_ab_launch_fields{{
    {"AddressScaleA", codegen::Value::F32Pointer},
    {"AddressScaleB", codegen::Value::F32Pointer},
}};

constexpr auto scaled_fp8_launch_layout(matrix_launch_field side) {
    std::array<codegen::Argument, k0_launch_fields.size() + scalar_ab_launch_fields.size()> fields{};
    const auto scale = std::copy(gemm_base_launch_fields.begin(), gemm_base_launch_fields.end(), fields.begin());
    const auto epilogue = std::copy(scalar_ab_launch_fields.begin(), scalar_ab_launch_fields.end(), scale);
    const auto batch = std::copy(gemm_optional_output_launch_fields.begin(), gemm_optional_output_launch_fields.end(), epilogue);
    std::copy(pointer_array_launch_fields.begin(), pointer_array_launch_fields.end(), batch);
    set_fp8_matrix_types(fields, side);
    return codegen::make_packed_launch_argument_layout(fields);
}

inline constexpr auto k0_fp8_a_layout = unscaled_fp8_launch_layout(matrix_launch_field::a);
inline constexpr auto k0_fp8_b_layout = unscaled_fp8_launch_layout(matrix_launch_field::b);
inline constexpr auto k0_scaled_fp8_a_layout = scaled_fp8_launch_layout(matrix_launch_field::a);
inline constexpr auto k0_scaled_fp8_b_layout = scaled_fp8_launch_layout(matrix_launch_field::b);
static_assert(k0_scaled_fp8_a_layout.segment_bytes == 192 && k0_scaled_fp8_b_layout.segment_bytes == 192);
static_assert(k0_scaled_fp8_a_layout.slots.size() == 35);
static_assert(k0_scaled_fp8_a_layout.find("AddressScaleA").offset == 104);
static_assert(k0_scaled_fp8_a_layout.find("AddressScaleB").offset == 112);
static_assert(k0_scaled_fp8_a_layout.find("batchOffsetD").offset == 156);
static_assert(k0_fp8_a_layout.segment_bytes == 136 && k0_fp8_b_layout.segment_bytes == 136);
static_assert(k0_fp8_a_layout.slots.size() == 26 && k0_fp8_a_layout.find("batchOffsetD").offset == 104);

static_assert(k0_launch_fields[static_cast<std::size_t>(matrix_launch_field::a)].name == "A");
static_assert(k0_launch_fields[static_cast<std::size_t>(matrix_launch_field::b)].name == "B");
static_assert(k0_launch_fields[static_cast<std::size_t>(matrix_launch_field::d)].name == "D");
static_assert(k0_launch_fields[static_cast<std::size_t>(matrix_launch_field::c)].name == "C");

static_assert(k0_launch_argument_layout.find("A").offset==32);
static_assert(k0_launch_argument_layout.find("batchOffsetD").offset==140);
static_assert(k0_launch_argument_layout.find("batchOffsetC").offset==148);
static_assert(k0_launch_argument_layout.find("batchOffsetA").offset==156);
static_assert(k0_launch_argument_layout.find("batchOffsetB").offset==164);
static_assert(k0_launch_argument_layout.payload_bytes==172 && k0_launch_argument_layout.segment_bytes==176);

enum class stream_k_word : std::size_t { iterations, multiplier, shift, iterations_per_wg, grid, tiles };
inline constexpr std::array<codegen::Argument,6> stream_k_words{{
    {"ItersPerTile", codegen::Value::U32},
    {"MagicNumberItersPerTile", codegen::Value::U32},
    {"MagicShiftItersPerTile", codegen::Value::U32},
    {"SKItersPerWG", codegen::Value::U32},
    {"skGrid", codegen::Value::U32},
    {"skTiles", codegen::Value::U32},
}};
inline constexpr std::size_t stream_k_word_index = 15;
inline constexpr std::size_t stream_k_flags_index = stream_k_word_index - 1;
constexpr auto stream_k_argument_layout(codegen::Value ab, codegen::Value cd) {
    std::array<codegen::Argument,k0_launch_fields.size()+8> fields{};
    auto matrix_fields = k0_launch_fields;
    matrix_fields[static_cast<std::size_t>(matrix_launch_field::a)].type = ab;
    matrix_fields[static_cast<std::size_t>(matrix_launch_field::b)].type = ab;
    matrix_fields[static_cast<std::size_t>(matrix_launch_field::d)].type = cd;
    matrix_fields[static_cast<std::size_t>(matrix_launch_field::c)].type = cd;
    auto next = std::copy_n(matrix_fields.begin(), 14, fields.begin());
    // The writer uses the D encoding in the flag pointer metadata. Queue entries are still u32.
    *next++ = {"AddressFlags", cd};
    next = std::copy(stream_k_words.begin(), stream_k_words.end(), next);
    next = std::copy_n(matrix_fields.begin() + 14, 2, next);
    *next++ = {"AddressWS", codegen::Value::F32Pointer};
    std::copy(matrix_fields.begin() + 16, matrix_fields.end(), next);
    return codegen::make_packed_launch_argument_layout(fields);
}
inline constexpr auto stream_k_launch_argument_layout =
    stream_k_argument_layout(codegen::Value::F16Pointer, codegen::Value::F32Pointer);
inline constexpr auto stream_k_bf16_launch_argument_layout =
    stream_k_argument_layout(codegen::Value::BF16Pointer, codegen::Value::F32Pointer);
inline constexpr auto stream_k_hhs_launch_argument_layout =
    stream_k_argument_layout(codegen::Value::F16Pointer, codegen::Value::F16Pointer);
inline constexpr auto stream_k_bbs_launch_argument_layout =
    stream_k_argument_layout(codegen::Value::BF16Pointer, codegen::Value::BF16Pointer);
inline constexpr std::size_t stream_k_workspace_index = stream_k_word_index + stream_k_words.size() + 2;
static_assert(stream_k_launch_argument_layout.slots[stream_k_word_index].offset == 72);
static_assert(stream_k_launch_argument_layout.slots[stream_k_workspace_index].offset == 104);
static_assert(stream_k_launch_argument_layout.segment_bytes == 216);
static_assert(stream_k_bf16_launch_argument_layout.segment_bytes == stream_k_launch_argument_layout.segment_bytes);
static_assert(stream_k_hhs_launch_argument_layout.segment_bytes == stream_k_launch_argument_layout.segment_bytes);
static_assert(stream_k_bbs_launch_argument_layout.segment_bytes == stream_k_launch_argument_layout.segment_bytes);
static_assert(stream_k_hhs_launch_argument_layout.slots[stream_k_flags_index].offset == 64);
static_assert(stream_k_hhs_launch_argument_layout.slots[stream_k_workspace_index + 1].offset == 112);
static_assert(stream_k_hhs_launch_argument_layout.slots[stream_k_workspace_index + 2].offset == 120);

constexpr codegen::Slot stream_k_slot(stream_k_word word) {
    return stream_k_launch_argument_layout.slots[stream_k_word_index + static_cast<std::size_t>(word)];
}

}
