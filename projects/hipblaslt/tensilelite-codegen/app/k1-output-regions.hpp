// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-output-shift.hpp"
#include "k1-workspace-store.hpp"

namespace tensilelite::app {

struct K1OutputRegions {
    codegen::KernelAssembly optimized,ordinary;
};

inline codegen::OutputStaging emit_k1_staging(const codegen::OutputSetup& setup,bool optimized) {
    using namespace codegen;
    const auto& config=grouped_gfx950;
    const OutputStagingInputs inputs{k1_setup_detail::serial,k1_setup_detail::wg_m,k1_setup_detail::wg_n,
        {"sgprWorkGroup2",s(4)},k1_store_remap.m,{"Srd127_96",0x20000},
        optimized ? OutputStagingLabels{"label_Load_Biasf32_0","label_Load_Biasf16_0","label_Load_Bias_End"}
                  : OutputStagingLabels{"label_Load_Biasf32_0_1","label_Load_Biasf16_0_1","label_Load_Bias_End_1"},
        config.tile,{0,static_cast<unsigned>(config.workgroup.threads())*4,config.epilogue_lds_base},false};
    return emit_output_staging(setup,inputs,{v(14),v(15),v(16),v(17),v(9),s(8)},
        optimized ? OutputStagingEntry::optimized : OutputStagingEntry::after_workspace_join);
}

inline K1OutputRegions emit_k1_output_regions(codegen::RegisterName srd_c,codegen::RegisterName srd_d,
    codegen::RegisterName gsu,codegen::AccumulatorRange accumulators) {
    using namespace codegen;
    if (srd_c.name!="sgprSrdC" || srd_c.range.bank!=Bank::Scalar || srd_c.range.first!=20 || srd_c.range.width!=4
        || srd_d.name!="sgprSrdD" || gsu.name!="sgprGSU")
        throw std::invalid_argument("K1 output descriptor bindings");
    const OutputSetup setup{{},accumulators,k1_setup_detail::k1_lanes,{srd_c,srd_d},k1_setup_detail::k1_epilogue};
    auto optimized_staging=emit_k1_staging(setup,true);
    auto ordinary_staging=emit_k1_staging(setup,false);
    auto stores=emit_k1_stores(setup.lanes,ordinary_staging.lds,accumulators);
    const auto append=[](KernelAssembly& to,KernelAssembly from) {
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
