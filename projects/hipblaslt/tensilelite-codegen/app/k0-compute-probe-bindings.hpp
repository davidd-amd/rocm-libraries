// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-launch-fields.hpp"
#include "../probe.hpp"

namespace tensilelite::app {

constexpr auto select_k0_compute_probe_argument_slots(
    const codegen::argument_layout<k0_launch_fields.size()>& layout) {
    return std::array{
        codegen::probe_argument_slot{codegen::probe_register_role::size_m, layout.find("SizesFree0")},
        codegen::probe_argument_slot{codegen::probe_register_role::size_n, layout.find("SizesFree1")},
        codegen::probe_argument_slot{codegen::probe_register_role::batch_count, layout.find("SizesFree2")},
        codegen::probe_argument_slot{codegen::probe_register_role::size_k, layout.find("SizesSum0")},
        codegen::probe_argument_slot{codegen::probe_register_role::matrix_a, layout.find("A")},
        codegen::probe_argument_slot{codegen::probe_register_role::matrix_b, layout.find("B")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_a_m, layout.find("strideA0")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_b_k, layout.find("strideB0")},
        codegen::probe_argument_slot{codegen::probe_register_role::alpha, layout.find("alpha")},
        codegen::probe_argument_slot{codegen::probe_register_role::beta, layout.find("beta")},
        codegen::probe_argument_slot{codegen::probe_register_role::matrix_d, layout.find("D")},
        codegen::probe_argument_slot{codegen::probe_register_role::matrix_c, layout.find("C")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_d_n, layout.find("strideD0")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_c_n, layout.find("strideC0")},
        codegen::probe_argument_slot{codegen::probe_register_role::scale_alpha, layout.find("AddressScaleAlphaVec")},
        codegen::probe_argument_slot{codegen::probe_register_role::bias, layout.find("bias")},
        codegen::probe_argument_slot{codegen::probe_register_role::bias_type, layout.find("biasType")},
        codegen::probe_argument_slot{codegen::probe_register_role::bias_stride, layout.find("StrideBias")},
        codegen::probe_argument_slot{codegen::probe_register_role::activation_alpha, layout.find("activationAlpha")},
        codegen::probe_argument_slot{codegen::probe_register_role::activation_beta, layout.find("activationBeta")},
        codegen::probe_argument_slot{codegen::probe_register_role::activation_type, layout.find("activationType")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_a_batch, layout.find("strideA1")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_b_batch, layout.find("strideB1")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_d_batch, layout.find("strideD1")},
        codegen::probe_argument_slot{codegen::probe_register_role::stride_c_batch, layout.find("strideC1")},
        codegen::probe_argument_slot{codegen::probe_register_role::gemm_info, layout.find("Gemm info")},
        codegen::probe_argument_slot{codegen::probe_register_role::kernel_info, layout.find("kernel info0")},
        codegen::probe_argument_slot{codegen::probe_register_role::kernel_info1, layout.find("kernel info1")},
        codegen::probe_argument_slot{codegen::probe_register_role::workgroup_count, layout.find("numWG")},
        codegen::probe_argument_slot{codegen::probe_register_role::batch_offset_d, layout.find("batchOffsetD")},
        codegen::probe_argument_slot{codegen::probe_register_role::batch_offset_c, layout.find("batchOffsetC")},
        codegen::probe_argument_slot{codegen::probe_register_role::batch_offset_a, layout.find("batchOffsetA")},
        codegen::probe_argument_slot{codegen::probe_register_role::batch_offset_b, layout.find("batchOffsetB")},
    };
}

inline constexpr auto k0_compute_probe_argument_slots =
    select_k0_compute_probe_argument_slots(k0_launch_argument_layout);

}
