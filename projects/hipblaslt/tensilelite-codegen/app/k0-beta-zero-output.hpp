// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../output-edge.hpp"
#include "k0-output-variant.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr std::string_view beta_active_label="label_GW_B1_GSU1";
inline constexpr std::string_view ordinary_output_end="label_GW_End_2";

struct OrdinaryOutputTileLabels {
    std::string_view output,factor,full_tile,edge_m,edge_n;
};

inline void emit_ordinary_output_tile_dispatch(ReferenceProgram& out,const MappedTile& tile,
    const RoutedFields& fields,Reg scratch,const OrdinaryOutputTileLabels& labels,std::string before="\n",
    std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    const std::array axes{
        WorkspaceStoreAxis{{fields.m,"sgprSizeI"},{tile_counts[0],"sgprNumWorkGroups0"},
            {tile.x,"sgprWorkGroup0"},macro_tile[0]},
        WorkspaceStoreAxis{{fields.n,"sgprSizeJ"},{tile_counts[1],"sgprNumWorkGroups1"},
            {tile.y,"sgprWorkGroup1"},macro_tile[1]}};
    out.label(std::string(labels.output),{.before=std::move(before)});
    out.label(std::string(labels.factor));
    emit_workspace_store_edge_check(out,axes[0],scratch,0,labels.edge_m);
    emit_workspace_store_edge_check(out,axes[1],scratch,1,labels.edge_n);
    out.label(std::string(labels.full_tile));
}

inline OutputEdgeInputs output_edge_inputs(const OutputVariantInputs& output,const RoutedFields& fields) {
    return {output,{fields.alpha,"sgprAlpha"},{fields.stride_c0,"sgprStrideC1J"},
        {{{fields.m,"sgprSizeI"},{fields.n,"sgprSizeJ"}}},{0xfffff000,ReferenceConstant{"BufferOOB"}}};
}

inline ReferenceProgram emit_beta_zero_output(const OutputSetup& setup,const MappedTile& tile,
                                                 const RoutedFields& fields,
                                                 std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    constexpr OrdinaryOutputTileLabels labels{"label_GW_B0_GSU1","label_GW_B0_FD0_GSU1",
        "label_GW_B0_FD0_VW1_GSU1_NonEdge","label_GW_B0_FD0_VW1_GSU1_Else","label_GW_B0_FD0_VW1_GSU1_Then"};
    const auto inputs=output_variant_inputs(setup,tile,fields,macro_tile);
    const BatchReadBinding beta{fields.beta,"sgprBeta"},alpha{fields.alpha,"sgprAlpha"};
    const auto edge=output_edge_inputs(inputs,fields);
    const OutputEdgeRegisters edge_registers{setup.store.coordinates,setup.store.row_offsets,
        {s(58,2),s(62,2)},v(6),v(7,2),v(9),v(10),v(4),{v(11),v(13)},{v(12),v(14)}};
    const OutputEdgeLabels edge_labels{"label_GW_B0_FD0_VW1_GSU1_NonEdgeEnd",labels.edge_m,labels.edge_n,
        "_3",ordinary_output_end};

    ReferenceProgram out;
    emit_batch_read_instruction(out,"s_cmpk_eq_u32",{beta.full(),0},"// Beta == 0");
    emit_batch_read_instruction(out,"s_cbranch_scc0",{beta_active_label},"// Branch if Beta is not zero");
    emit_ordinary_output_tile_dispatch(out,tile,fields,s(28,2),labels,"\n",macro_tile);
    emit_interior_output_variants(out,inputs,setup.accumulators,interior_output_registers(setup.store),
        "_4",ordinary_output_end,BatchReadBinding{s(alpha.reg.first,2),alpha.alias});
    emit_beta_zero_edge(out,edge,setup.accumulators,edge_registers,edge_labels);
    return out;
}

}
