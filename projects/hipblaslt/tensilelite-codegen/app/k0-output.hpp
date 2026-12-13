// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-beta-zero-output.hpp"

namespace tensilelite::codegen::k0 {

struct OrdinaryOutput {
    ReferenceProgram beta_zero,beta_active;
};

struct OutputPrograms {
    OutputSetup setup;
    OrdinaryOutput ordinary;
};

inline ReferenceProgram emit_beta_active_output(const OutputSetup& setup,const MappedTile& tile,
                                                const RoutedFields& fields,
                                                std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    constexpr OrdinaryOutputTileLabels labels{beta_active_label,"label_GW_B1_FD0_GSU1",
        "label_GW_B1_FD0_VW1_GSU1_NonEdge","label_GW_B1_FD0_VW1_GSU1_Else","label_GW_B1_FD0_VW1_GSU1_Then"};
    const auto inputs=output_variant_inputs(setup,tile,fields,macro_tile);
    const auto edge=output_edge_inputs(inputs,fields);
    const BatchReadBinding descriptor_c{setup.descriptor_c,"sgprSrdC"},beta{fields.beta,"sgprBeta"};
    const BatchReadBinding alpha_pair{s(fields.alpha.first,2),"sgprAlpha"};
    const InteriorOutputBeta interior_beta{{beta,descriptor_c,edge.stride_c},setup.store.row_offsets[0],
        v(8),{v(12),v(15)}};
    auto interior=interior_output_registers(setup.store);
    interior.bias=v(13);
    interior.scale=v(14);
    const OutputEdgeRegisters edge_registers{setup.store.coordinates,setup.store.row_offsets,
        {s(58,2),s(62,2)},v(6),v(7,2),v(10),v(11),v(4),{v(12),v(15)},{v(13),v(16)}};
    const OutputEdgeLabels edge_labels{"label_GW_B1_FD0_VW1_GSU1_NonEdgeEnd",labels.edge_m,labels.edge_n,
        "_Beta",ordinary_output_end};

    ReferenceProgram out;
    emit_ordinary_output_tile_dispatch(out,tile,fields,s(28,2),labels,{},macro_tile);
    emit_interior_output_variants(out,inputs,setup.accumulators,interior,"_Beta_1",ordinary_output_end,
                                  alpha_pair,interior_beta);
    emit_beta_active_edge(out,edge,setup.accumulators,edge_registers,edge_labels,
                          OutputEdgeBetaInputs{descriptor_c,beta,{v(9),v(14)}});
    out.label(std::string(ordinary_output_end));
    return out;
}

inline OrdinaryOutput emit_output(const OutputSetup& setup,const MappedTile& tile,const RoutedFields& fields,
                                  std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    return {emit_beta_zero_output(setup,tile,fields,macro_tile),emit_beta_active_output(setup,tile,fields,macro_tile)};
}

inline OutputPrograms emit_output(AccumulatorRange accumulators,const OutputBatchAddresses& descriptors,
    const MappedTile& tile,const RoutedFields& fields,const KernelEntryBindings& entry,
    const kernel::configuration& config=app::k0_configuration,Reg serial=entry_registers.serial) {
    auto setup=emit_output_setup(accumulators,descriptors,tile,fields,entry,OutputSetupRoute::Ordinary,config,serial);
    auto ordinary=emit_output(setup,tile,fields,config.macro_tile);
    return {std::move(setup),std::move(ordinary)};
}

}
