// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-output-setup.hpp"

namespace tensilelite::app {

inline codegen::output_staging emit_k1_staging(const codegen::output_setup& setup, bool optimized) {
    using namespace codegen;
    const auto& config=grouped_gfx950;
    const output_staging_inputs inputs{k1_setup_detail::serial, k1_setup_detail::wg_m, k1_setup_detail::wg_n,
        {"sgprWorkGroup2", make_scalar_register_operand(register_index{4})}, k1_store_remap.m, {"Srd127_96", 0x20000},
        optimized ? output_staging_labels{"label_Load_Biasf32_0", "label_Load_Biasf16_0", "label_Load_Bias_End"}
                  : output_staging_labels{"label_Load_Biasf32_0_1", "label_Load_Biasf16_0_1", "label_Load_Bias_End_1"},
        config.tile, {0, static_cast<unsigned>(config.workgroup.threads())*4, config.epilogue_lds_base}, false};
    return emit_output_staging(setup, inputs, {make_vector_register_operand(register_index{14}), make_vector_register_operand(register_index{15}), make_vector_register_operand(register_index{16}), make_vector_register_operand(register_index{17}), make_vector_register_operand(register_index{9}), make_scalar_register_operand(register_index{8})},
        optimized ? output_staging_entry::optimized : output_staging_entry::after_workspace_join);
}

} // namespace tensilelite::app
