// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-output-setup.hpp"
#include "../ordinary-output.hpp"

namespace tensilelite::app {

inline codegen::OutputVariantInputs k0_output_variant_inputs(const codegen::RoutedArguments& route,
    const K0SplitTraversal& traversal,const K0OutputSetup& output) {
    using namespace codegen;
    const auto& setup=output.ordinary;
    const auto& lds=output.ordinary_staging.lds;
    const auto& f=route.fields;
    const auto& e=setup.epilogue;
    const auto& mapped=traversal.partition.mapped;
    const auto tiles=k0_reduction_index_registers().tile_count;
    const Reg alpha_pair{f.alpha.bank,f.alpha.first,2};
    return {setup.lanes,setup.accumulators,setup.store_descriptors,
        {"sgprSizeI",f.m},{"sgprSizeJ",f.n},tiles[0],tiles[1],mapped.x,mapped.y,
        {"sgprStrideC1J",f.stride_c.part(0)},{"sgprStrideD1J",f.stride_d.part(0)},
        {"sgprAlpha",alpha_pair},{"sgprBeta",f.beta},e.activation_type,e.activation_alpha,e.activation_beta,
        {"BufferOOB",0xfffff000},lds.bias,lds.scale};
}

inline constexpr codegen::OutputRouteLabels k0_beta_zero_labels{
    "label_GW_B0_GSU1","label_GW_B0_FD0_GSU1","label_GW_B0_FD0_VW1_GSU1_NonEdge",
    "label_GW_B0_FD0_VW1_GSU1_NonEdgeEnd","label_GW_B0_FD0_VW1_GSU1_Else","label_GW_B0_FD0_VW1_GSU1_Then",
    "label_GW_End_2",
    {{"label_Activation_None_4","label_Activation_Gelu_4","label_Activation_Relu_4","label_Activation_Sigmoid_4",
      "label_Activation_Silu_4","label_Activation_Clamp_4"},"label_Activation_End_4"},
    {{"label_Activation_None_3","label_Activation_Gelu_3","label_Activation_Relu_3","label_Activation_Sigmoid_3",
      "label_Activation_Silu_3","label_Activation_Clamp_3"},"label_Activation_End_3"}};
inline constexpr std::string_view k0_beta_active_entry="label_GW_B1_GSU1";

inline constexpr auto k0_beta_zero_registers=[] {
    using namespace codegen;
    return OutputVariantRegisters{{"vgprValuC",v(0,26)},s(28,2),s(58,2),s(62,2),s(12),v(6),v(4),
        {v(10,2),v(12),v(13),{v(9),v(9)},{v(7),v(7)}},
        {v(7,2),v(9),v(10),{v(12),v(14)},{v(11),v(13)}}};
}();

inline codegen::KernelAssembly emit_k0_beta_zero_output(const codegen::RoutedArguments& route,
    const K0SplitTraversal& traversal,const K0OutputSetup& output) {
    return codegen::emit_beta_zero_output(k0_output_variant_inputs(route,traversal,output),
        k0_beta_zero_registers,k0_beta_zero_labels,k0_beta_active_entry);
}

inline constexpr codegen::OutputRouteLabels k0_beta_active_labels{
    k0_beta_active_entry,"label_GW_B1_FD0_GSU1","label_GW_B1_FD0_VW1_GSU1_NonEdge",
    "label_GW_B1_FD0_VW1_GSU1_NonEdgeEnd","label_GW_B1_FD0_VW1_GSU1_Else","label_GW_B1_FD0_VW1_GSU1_Then",
    k0_beta_zero_labels.output_end,
    {{"label_Activation_None_Beta_1","label_Activation_Gelu_Beta_1","label_Activation_Relu_Beta_1",
      "label_Activation_Sigmoid_Beta_1","label_Activation_Silu_Beta_1","label_Activation_Clamp_Beta_1"},
      "label_Activation_End_Beta_1"},
    {{"label_Activation_None_Beta","label_Activation_Gelu_Beta","label_Activation_Relu_Beta",
      "label_Activation_Sigmoid_Beta","label_Activation_Silu_Beta","label_Activation_Clamp_Beta"},
      "label_Activation_End_Beta"}};

inline constexpr auto k0_beta_active_registers=[] {
    using namespace codegen;
    auto registers=k0_beta_zero_registers;
    registers.normal={v(10,2),v(13),v(14),{v(9),v(9)},{v(7),v(7)}};
    registers.edge={v(7,2),v(10),v(11),{v(13),v(16)},{v(12),v(15)}};
    return registers;
}();

inline constexpr auto k0_beta_active_reads=[] {
    using namespace codegen;
    return OutputBetaReads{v(8),{v(12),v(15)},{v(9),v(14)}};
}();

inline codegen::OrdinaryOutput emit_k0_ordinary_output(const codegen::RoutedArguments& route,
    const K0SplitTraversal& traversal,const K0OutputSetup& output) {
    return codegen::emit_output(output.ordinary,output.ordinary_staging,
        k0_output_variant_inputs(route,traversal,output),
        {k0_beta_zero_registers,k0_beta_active_registers,k0_beta_active_reads},
        {k0_beta_zero_labels,k0_beta_active_labels});
}

} // namespace tensilelite::app
