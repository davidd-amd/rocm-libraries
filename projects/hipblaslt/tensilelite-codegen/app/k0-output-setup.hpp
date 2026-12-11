// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../output-setup.hpp"
#include "k0-workspace.hpp"

namespace tensilelite::codegen::k0 {

inline constexpr OutputEpilogueRegisters output_epilogue_registers{
    {s(48,2),"sgprAddressScaleAlphaVec"},{s(50,2),"sgprAddressBias"},
    {s(52),"sgprBiasType"},{s(53),"sgprBiasStride"},{s(54),"sgpractivationAlpha"},
    {s(55),"sgpractivationBeta"},{s(56),"sgprActivationType"},
    {s(28,4),"sgprSrdScaleAlphaVec"},{s(32,4),"sgprSrdBias"}};

inline constexpr std::array<std::string_view,18> output_released_reduction{
    "sgprWGM","sgprLoopCounterL","sgprOrigLoopCounter","sgprAddressA","sgprAddressB",
    "sgprStridesA","sgprStridesB","sgprStaggerUIter","sgprSrdA","sgprSrdB","sgprShadowLimitA",
    "sgprShadowLimitB","sgprWrapUA","sgprWrapUB","sgprGlobalReadIncsA","sgprGlobalReadIncsB",
    "sgprScalarGlobalReadOffsetA","sgprScalarGlobalReadOffsetB"};

enum class OrdinaryEpilogueField : std::size_t {
    scale_alpha=22,bias,bias_type,bias_stride,activation_alpha,activation_beta,activation_type
};

inline constexpr auto ordinary_output_argument_fields=[] {
    using F=OrdinaryEpilogueField;
    constexpr std::array fields{
        std::pair{F::scale_alpha,"AddressScaleAlphaVec"},std::pair{F::bias,"bias"},
        std::pair{F::bias_type,"biasType"},std::pair{F::bias_stride,"StrideBias"},
        std::pair{F::activation_alpha,"activationAlpha"},std::pair{F::activation_beta,"activationBeta"},
        std::pair{F::activation_type,"activationType"}};
    EpilogueArgumentFields result{};
    for(std::size_t i=0;i<fields.size();++i) {
        const auto [identity,expected_name]=fields[i];
        const auto slot=app::k0_launch_argument_layout.slots[static_cast<std::size_t>(identity)];
        if(slot.argument.name!=expected_name)
            throw std::invalid_argument("ordinary epilogue field identity changed");
        result[i]=slot;
    }
    return result;
}();

inline constexpr auto external_output_argument_fields=[] {
    using F=ExternalField;
    return EpilogueArgumentFields{external_layout.field(F::scale_alpha_vector),external_layout.field(F::bias),
        external_layout.field(F::bias_type),external_layout.field(F::stride_bias),
        external_layout.field(F::activation_alpha),external_layout.field(F::activation_beta),
        external_layout.field(F::activation_type)};
}();

inline OutputSetup emit_output_setup(AccumulatorRange accumulators,const OutputBatchAddresses& descriptors,
    const MappedTile& tile,const RoutedFields& fields,const KernelEntryBindings& entry,OutputSetupRoute route) {
    constexpr unsigned header_bytes=app::k0_launch_argument_layout.slots[4].offset;
    constexpr unsigned workgroup_threads=256;
    constexpr unsigned bias_lds_offset=0,scale_lds_offset=workgroup_threads*sizeof(std::uint32_t);
    constexpr unsigned descriptor_flags=0x20000;
    const auto pending_argument_bytes=ordinary_output_argument_fields.back().offset+
        bytes(ordinary_output_argument_fields.back().argument.type)-ordinary_output_argument_fields.front().offset;
    const OutputSetupInputs in{
        {{entry.kernarg,"sgprKernArgAddress"},{entry.argument_type,"sgprArgType"},{entry.split_config,"sgprGSU"},
        ordinary_output_argument_fields,external_output_argument_fields,header_bytes,k0_gsu_encoding},
        store_coordinate_inputs(tile,fields),
        {{tile.batch,"sgprWorkGroup2"},{fields.m,"sgprSizeI"},descriptor_flags,pending_argument_bytes,
        "Srd127_96",bias_lds_offset,scale_lds_offset,workgroup_threads}};
    constexpr OutputSetupRegisters registers{output_epilogue_registers,store_coordinate_registers,
        store_coordinate_registers.tile_origin,v(6),v(7),v(8)};
    constexpr OutputSetupNames ordinary{"label_Summation_End_7","label_LoadExternalEpilogueStruct_1",
        "label_LoadExternalEpilogueStructEnd_1","label_GSU_4","label_Load_Biasf32_0_1","label_Load_Biasf16_0_1",
        "label_Load_Bias_End_1",output_released_reduction};
    constexpr OutputSetupNames optimized{"label_Summation_End_OptNLL","label_LoadExternalEpilogueStruct",
        "label_LoadExternalEpilogueStructEnd","","label_Load_Biasf32_0","label_Load_Biasf16_0",
        "label_Load_Bias_End",{}};
    return codegen::emit_output_setup(accumulators,descriptors,in,registers,
        route==OutputSetupRoute::OptimizedNoLoad?optimized:ordinary,route,emit_store_coordinates(tile,fields));
}
}
