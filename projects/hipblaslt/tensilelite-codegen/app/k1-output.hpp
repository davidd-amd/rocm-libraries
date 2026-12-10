// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../k1-output.hpp"
#include "kernel-configurations.hpp"

namespace tensilelite::app {

inline constexpr auto k1_store_remap=[] {
    using namespace codegen;
    return StoreRemap{v(7),v(8),v(4),v(5),v(6),8,20,
        {"sgprStrideD1J",s(42)},{"sgprSrdD",s(16,4)},{"sgprSizeI",s(24)},{"sgprSizeJ",s(25)},
        v(10,4),v(21),v(14),v(15),v(9),s(58,2),s(60,2)};
}();

inline constexpr auto k1_output_registers=[] {
    using namespace codegen;
    return K1OutputRegisters{
        {v(28,4),v(32,4),v(36,4),v(0),v(0),v(9),v(20),s(12)},
        {v(20,4),v(28,4),v(32,4),v(0),v(0),v(9),v(19),s(58)},
        {v(28,4),v(36,4),v(40,4),v(32,4),v(19),v(9),v(20),s(12)},
        {v(20,4),v(32,4),v(36,4),v(28,4),v(9),v(9),v(19),s(58)},
        {{{v(9),v(22),v(23),v(0),v(24),v(25)},{v(19),v(26),v(28),v(0),v(29),v(30)},
          {v(20),v(31),v(32),v(0),v(33),v(34)},{v(21),v(35),v(36),v(0),v(37),v(38)}}},
        {{{v(9),v(23),v(24),v(22),v(25),v(26)},{v(19),v(29),v(30),v(28),v(31),v(32)},
          {v(20),v(34),v(35),v(33),v(36),v(37)},{v(21),v(39),v(40),v(38),v(41),v(42)}}},
        v(14),v(18),s(28,2),s(62,2)};
}();

inline constexpr codegen::K1ActivationArm k1_opt_activation{
    {"label_Activation_None","label_Activation_Gelu","label_Activation_Relu",
     "label_Activation_Sigmoid","label_Activation_Silu","label_Activation_Clamp"},"label_Activation_End"};
inline constexpr codegen::K1ActivationArm k1_normal_zero_activation{
    {"label_Activation_None_6","label_Activation_Gelu_6","label_Activation_Relu_6",
     "label_Activation_Sigmoid_6","label_Activation_Silu_6","label_Activation_Clamp_6"},"label_Activation_End_6"};
inline constexpr codegen::K1ActivationArm k1_aligned_zero_activation{
    {"label_Activation_None_5","label_Activation_Gelu_5","label_Activation_Relu_5",
     "label_Activation_Sigmoid_5","label_Activation_Silu_5","label_Activation_Clamp_5"},"label_Activation_End_5"};
inline constexpr codegen::K1ActivationArm k1_unaligned_zero_activation{
    {"label_Activation_None_4","label_Activation_Gelu_4","label_Activation_Relu_4",
     "label_Activation_Sigmoid_4","label_Activation_Silu_4","label_Activation_Clamp_4"},"label_Activation_End_4"};
inline constexpr codegen::K1ActivationArm k1_normal_beta_activation{
    {"label_Activation_None_Beta_2","label_Activation_Gelu_Beta_2","label_Activation_Relu_Beta_2",
     "label_Activation_Sigmoid_Beta_2","label_Activation_Silu_Beta_2","label_Activation_Clamp_Beta_2"},"label_Activation_End_Beta_2"};
inline constexpr codegen::K1ActivationArm k1_aligned_beta_activation{
    {"label_Activation_None_Beta_1","label_Activation_Gelu_Beta_1","label_Activation_Relu_Beta_1",
     "label_Activation_Sigmoid_Beta_1","label_Activation_Silu_Beta_1","label_Activation_Clamp_Beta_1"},"label_Activation_End_Beta_1"};
inline constexpr codegen::K1ActivationArm k1_unaligned_beta_activation{
    {"label_Activation_None_Beta","label_Activation_Gelu_Beta","label_Activation_Relu_Beta",
     "label_Activation_Sigmoid_Beta","label_Activation_Silu_Beta","label_Activation_Clamp_Beta"},"label_Activation_End_Beta"};

inline constexpr codegen::K1OptimizedOutputLabels k1_optimized_output_labels{
    {"label_GW_B0_OptNLL_MB","label_GW_B0_FD0_OptNLL_MB","label_GW_B0_FD0_VW4_OptNLL_MB_Then"},
    k1_opt_activation,"label_GW_End"};

inline constexpr codegen::K1OutputLabels k1_zero_output_labels{
    "label_GW_B0_GSU1","label_GW_B0_FD0_GSU1","label_GW_B0_FD0_VW4_GSU1_Then","label_GW_B0_FD0_VW4_GSU1_Else",
    "label_GW_B0_FD0_VW4_GSU1_NonEdge","label_GW_B0_FD0_VW4_GSU1_NonEdgeEnd",
    "label_GW_B0_FD0_VW1_GSU1_Else","label_GW_B0_FD0_VW1_GSU1_Then",
    {k1_normal_zero_activation,k1_aligned_zero_activation,k1_unaligned_zero_activation}};

inline constexpr codegen::K1OutputLabels k1_active_output_labels{
    "label_GW_B1_GSU1","label_GW_B1_FD0_GSU1","label_GW_B1_FD0_VW4_GSU1_Then","label_GW_B1_FD0_VW4_GSU1_Else",
    "label_GW_B1_FD0_VW4_GSU1_NonEdge","label_GW_B1_FD0_VW4_GSU1_NonEdgeEnd",
    "label_GW_B1_FD0_VW1_GSU1_Else","label_GW_B1_FD0_VW1_GSU1_Then",
    {k1_normal_beta_activation,k1_aligned_beta_activation,k1_unaligned_beta_activation}};

inline codegen::K1OutputInputs k1_output_inputs(codegen::OutputLanes lanes,codegen::OutputLdsOffsets lds,
    codegen::AccumulatorRange accumulators) {
    using namespace codegen;
    return {lanes,
        {"sgprWorkGroup0",s(2)},{"sgprWorkGroup1",s(3)},{"sgprNumWorkGroups0",s(14)},{"sgprNumWorkGroups1",s(15)},
        {"sgprSrdC",s(20,4)},{"sgprAlpha",s(36,2)},{"sgprBeta",s(37)},{"sgprActivationType",s(56)},
        {"sgpractivationAlpha",s(54)},{"sgpractivationBeta",s(55)},{"vgprValuC",v(0,44)},
        accumulators,lds,grouped_gfx950.tile,k1_store_remap,{"BufferOOB",0xfffff000}};
}

inline codegen::K1StoreRegions emit_k1_stores(codegen::OutputLanes lanes,codegen::OutputLdsOffsets lds,
    codegen::AccumulatorRange accumulators) {
    return codegen::emit_k1_output(k1_output_inputs(lanes,lds,accumulators),k1_output_registers,k1_optimized_output_labels,k1_zero_output_labels,k1_active_output_labels,"label_GW_End_2");
}

} // namespace tensilelite::app
