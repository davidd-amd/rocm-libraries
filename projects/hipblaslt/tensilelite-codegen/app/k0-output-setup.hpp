// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-external-arguments.hpp"
#include "k0-split-partition.hpp"
#include "../optimized-output.hpp"

namespace tensilelite::app {

struct k0_output_setup {
    codegen::output_setup ordinary, optimized;
    codegen::output_staging ordinary_staging, optimized_staging;
    codegen::kernel_assembly optimized_stores;
    std::array<unsigned, 2> tile;
};

struct k0_output_bindings {
    codegen::output_setup_inputs ordinary, optimized;
    codegen::output_setup_registers setup_registers;
    codegen::output_staging_inputs ordinary_staging, optimized_staging;
    codegen::output_staging_registers staging_registers;
    codegen::optimized_output_inputs stores;
    codegen::optimized_output_registers store_registers;
};

inline k0_output_bindings bind_k0_output_setup(const codegen::kernel_entry_bindings& entry,
    const codegen::routed_arguments& route, const k0_split_traversal& traversal,
    const codegen::batch_address_inputs& batch,
    const codegen::kernel_configuration& config=ordinary_gfx950) {
    using namespace codegen;
    const auto& p=traversal.partition;
    const auto& addresses=traversal.addresses;
    const register_name stride_c{batch.tensors[2].leading_stride, route.fields.stride_c.part(0)};
    const register_name stride_d{batch.tensors[3].leading_stride, route.fields.stride_d.part(0)};
    const auto& read=addresses.reads;
    constexpr auto loads=output_setup_loads(k0_launch_argument_layout, k0_external_record);
    const output_setup_inputs ordinary{{entry.serial, p.mapped.x, p.mapped.y, stride_c, stride_d, config.tile},
        entry.argument_base, entry.arg_type, entry.gsu, {addresses.stores[0].descriptor, addresses.stores[1].descriptor},
        loads,
        {"label_Summation_End_7", "label_LoadExternalEpilogueStruct_1", "label_LoadExternalEpilogueStructEnd_1", "label_GSU_4"},
        {entry.wgm.name, k0_loop_counter.name, k0_original_loop_counter.name, batch.tensors[0].address,
         batch.tensors[1].address, "sgprStridesA", "sgprStridesB", p.stagger.wrap_target.name,
         read[0].descriptor.name, read[1].descriptor.name, read[0].shadow_limit.name, read[1].shadow_limit.name,
         "sgprWrapUA", "sgprWrapUB", p.loop.increments[0].name, p.loop.increments[1].name,
         read[0].scalar_offsets.name, read[1].scalar_offsets.name}, p.coordinates.argument.encoding, batch.argument_type_bits};
    constexpr output_setup_registers registers{{{make_vector_register_operand(register_index{0}), make_vector_register_operand(register_index{1}), make_vector_register_operand(register_index{2}), make_vector_register_operand(register_index{3})}, make_vector_register_operand(register_index{4}), make_vector_register_operand(register_index{5}), make_scalar_register_operand(register_index{8})},
        {{"sgprAddressScaleAlphaVec", make_scalar_register_operand(register_index{48}, register_count{2})}, {"sgprAddressBias", make_scalar_register_operand(register_index{50}, register_count{2})}, {"sgprBiasType", make_scalar_register_operand(register_index{52})}, {"sgprBiasStride", make_scalar_register_operand(register_index{53})},
         {"sgpractivationAlpha", make_scalar_register_operand(register_index{54})}, {"sgpractivationBeta", make_scalar_register_operand(register_index{55})}, {"sgprActivationType", make_scalar_register_operand(register_index{56})},
         {"sgprSrdScaleAlphaVec", make_scalar_register_operand(register_index{28}, register_count{4})}, {"sgprSrdBias", make_scalar_register_operand(register_index{32}, register_count{4})}}};
    auto optimized=ordinary;
    optimized.labels={"label_Summation_End_OptNLL", "label_LoadExternalEpilogueStruct",
        "label_LoadExternalEpilogueStructEnd", "unused_split_join"};

    constexpr unsigned fp32_bytes=bytes(argument_type::f32);
    const output_staging_inputs ordinary_staging{entry.serial, p.mapped.x, p.mapped.y, p.mapped.batch,
        {batch.extent_aliases[0], route.fields.m}, batch.srd_control,
        {"label_Load_Biasf32_0_1", "label_Load_Biasf16_0_1", "label_Load_Bias_End_1"}, config.tile,
        {0, static_cast<unsigned>(config.workgroup.threads())*fp32_bytes, config.epilogue_lds_base},
        config.workgroup.threads()>config.wavefront};
    constexpr output_staging_registers staging{make_vector_register_operand(register_index{4}), make_vector_register_operand(register_index{5}), make_vector_register_operand(register_index{6}), make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{8}), make_scalar_register_operand(register_index{8})};
    auto optimized_staging=ordinary_staging;
    optimized_staging.labels={"label_Load_Biasf32_0", "label_Load_Biasf16_0", "label_Load_Bias_End"};
    const optimized_output_inputs opt{p.mapped.x, stride_d,
        {{"label_GW_B0_OptNLL_MB", "label_GW_B0_FD0_OptNLL_MB", "label_GW_B0_FD0_VW1_OptNLL_MB_Then"},
         "", "label_GW_End"}};
    constexpr optimized_output_registers store{{"vgprValuC", make_vector_register_operand(register_index{0}, register_count{26})}, make_vector_register_operand(register_index{10}, register_count{2}), make_vector_register_operand(register_index{7}), make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{12}), make_vector_register_operand(register_index{13}), make_vector_register_operand(register_index{4}), make_scalar_register_operand(register_index{12})};
    return {ordinary, optimized, registers, ordinary_staging, optimized_staging, staging, opt, store};
}

} // namespace tensilelite::app
