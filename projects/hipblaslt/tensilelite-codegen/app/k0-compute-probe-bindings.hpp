// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-launch-fields.hpp"
#include "../probe.hpp"

namespace tensilelite::app {

constexpr auto select_k0_compute_probe_argument_slots(
    const codegen::Layout<k0_launch_fields.size()>& layout) {
    return std::array{
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::size_m, layout.find("SizesFree0")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::size_n, layout.find("SizesFree1")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::batch_count, layout.find("SizesFree2")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::size_k, layout.find("SizesSum0")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::matrix_a, layout.find("A")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::matrix_b, layout.find("B")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_a_m, layout.find("strideA0")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_b_k, layout.find("strideB0")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::alpha, layout.find("alpha")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::beta, layout.find("beta")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::matrix_d, layout.find("D")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::matrix_c, layout.find("C")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_d_n, layout.find("strideD0")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_c_n, layout.find("strideC0")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::scale_alpha, layout.find("AddressScaleAlphaVec")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::bias, layout.find("bias")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::bias_type, layout.find("biasType")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::bias_stride, layout.find("StrideBias")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::activation_alpha, layout.find("activationAlpha")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::activation_beta, layout.find("activationBeta")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::activation_type, layout.find("activationType")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_a_batch, layout.find("strideA1")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_b_batch, layout.find("strideB1")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_d_batch, layout.find("strideD1")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::stride_c_batch, layout.find("strideC1")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::gemm_info, layout.find("Gemm info")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::kernel_info, layout.find("kernel info0")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::kernel_info1, layout.find("kernel info1")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::workgroup_count, layout.find("numWG")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::batch_offset_d, layout.find("batchOffsetD")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::batch_offset_c, layout.find("batchOffsetC")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::batch_offset_a, layout.find("batchOffsetA")},
        codegen::ProbeArgumentSlot{codegen::ProbeRegisterRole::batch_offset_b, layout.find("batchOffsetB")},
    };
}

inline constexpr auto k0_compute_probe_argument_slots =
    select_k0_compute_probe_argument_slots(k0_launch_argument_layout);

}
