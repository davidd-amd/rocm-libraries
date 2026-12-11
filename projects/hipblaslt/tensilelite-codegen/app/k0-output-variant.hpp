// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../output-variant.hpp"
#include "k0-output-setup.hpp"

namespace tensilelite::codegen::k0 {

inline OutputVariantInputs output_variant_inputs(const OutputSetup& setup,const MappedTile& tile,
                                                  const RoutedFields& fields,std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    const auto& epilogue=setup.epilogue;
    return {{setup.descriptor_d,"sgprSrdD"},
        {fields.stride_d0,"sgprStrideD1J"},{tile.x,"sgprWorkGroup0"},{v(0,12),"vgprValuC"},
        {epilogue.activation_type,epilogue.activation_alpha,epilogue.activation_beta},macro_tile[0],
        setup.bias_lds_offset,setup.scale_lds_offset};
}

inline OutputVariantRegisters interior_output_registers(const StoreCoordinates& store) {
    return {store.coordinates[0],store.row_offsets[1],s(12),
        v(7),v(9),v(10,2),v(12),v(13),v(4)};
}

inline ReferenceProgram emit_optimized_output(const OutputSetup& setup,const MappedTile& tile,
                                               const RoutedFields& fields,std::array<unsigned,2> macro_tile=store_coordinate_tile) {
    const auto& epilogue=setup.epilogue;
    const OptimizedOutputLabels labels{"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB",
        "label_GW_B0_FD0_VW1_OptNLL_MB_Then","label_GW_End",
        {epilogue.address_scale.alias,epilogue.srd_scale.alias}};
    return codegen::emit_optimized_output(output_variant_inputs(setup,tile,fields,macro_tile),setup.accumulators,
        interior_output_registers(setup.store),labels);
}

}
