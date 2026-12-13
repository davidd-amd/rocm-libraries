// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-output-shift.hpp"
#include "k1-workspace-store.hpp"

namespace tensilelite::app {

struct k1_output_regions {
    codegen::kernel_assembly optimized,ordinary;
};

inline codegen::output_staging emit_k1_staging(const codegen::output_setup& setup,bool optimized) {
    using namespace codegen;
    const auto& config=grouped_gfx950;
    const output_staging_inputs inputs{k1_setup_detail::serial,k1_setup_detail::wg_m,k1_setup_detail::wg_n,
        {"sgprWorkGroup2",make_scalar_register_operand(register_index{4})},k1_store_remap.m,{"Srd127_96",0x20000},
        optimized ? output_staging_labels{"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"}
                  : output_staging_labels{"label_Load_Biasf32_0_1","label_Load_Biasf16_0_1","label_Load_Bias_End_1"},
        config.tile,{0,static_cast<unsigned>(config.workgroup.threads())*4,config.epilogue_lds_base},false};
    return emit_output_staging(setup,inputs,{make_vector_register_operand(register_index{14}),make_vector_register_operand(register_index{15}),make_vector_register_operand(register_index{16}),make_vector_register_operand(register_index{17}),make_vector_register_operand(register_index{9}),make_scalar_register_operand(register_index{8})},
        optimized ? output_staging_entry::optimized : output_staging_entry::after_workspace_join);
}

inline k1_output_regions emit_k1_output_regions(codegen::register_name srd_c,codegen::register_name srd_d,
    codegen::register_name gsu,codegen::accumulator_range accumulators) {
    using namespace codegen;
    if (srd_c.name!="sgprSrdC" || srd_c.range.bank!=operand_bank::scalar || srd_c.range.first!=20 || srd_c.range.width!=4
        || srd_d.name!="sgprSrdD" || gsu.name!="sgprGSU")
        throw std::invalid_argument("K1 output descriptor bindings");
    const output_setup setup{{},accumulators,k1_setup_detail::k1_lanes,{srd_c,srd_d},k1_setup_detail::k1_epilogue};
    auto optimized_staging=emit_k1_staging(setup,true);
    auto ordinary_staging=emit_k1_staging(setup,false);
    auto stores=emit_k1_stores(setup.lanes,ordinary_staging.lds,accumulators);
    const auto append=[](kernel_assembly& to,kernel_assembly from) {
        for (auto& section:from.sections) to.sections.push_back(std::move(section));
    };
    auto optimized=emit_k1_output_inputs(false);
    append(optimized,std::move(optimized_staging.instructions));
    append(optimized,std::move(stores.optimized));
    auto ordinary=emit_k1_output_inputs(true);
    append(ordinary,emit_k1_output_shift(accumulators));
    append(ordinary,emit_k1_output_coordinates_after_shift());
    append(ordinary,emit_k1_workspace_store(srd_d,gsu,accumulators));
    append(ordinary,std::move(ordinary_staging.instructions));
    append(ordinary,std::move(stores.beta_zero));
    append(ordinary,std::move(stores.beta_active));
    return {std::move(optimized),std::move(ordinary)};
}
} // namespace tensilelite::app
