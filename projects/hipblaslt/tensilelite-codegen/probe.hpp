// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "entry.hpp"
#include "register-allocation.hpp"

namespace tensilelite::codegen {
enum class ComputeProbeMode { compute, batched };

enum class ProbeRegisterRole {
    size_m, size_n, batch_count,
    size_k, matrix_a, matrix_b,
    stride_a_m, stride_b_k, alpha,
    beta, matrix_d, matrix_c,
    stride_d_n, stride_c_n, scale_alpha,
    bias, bias_type, bias_stride,
    activation_alpha, activation_beta, activation_type,
    stride_a_batch, stride_b_batch, stride_d_batch,
    stride_c_batch, gemm_info, kernel_info,
    kernel_info1, workgroup_count, batch_offset_d,
    batch_offset_c, batch_offset_a, batch_offset_b,
    kernarg, workgroup_x, workgroup_y,
    batch, routing_linear, routing_tiles_m,
    routing_tiles_n, routing_remainder, routing_quotient_x,
    routing_quotient_y, routing_batch_scratch, reduction_index,
    one, exec_outer, exec_inner,
    scalar_scratch, lane_serial, row,
    compute_column, lane_k, coordinate_temp,
    element_k, address, address_scratch,
    halves, packed_a, packed_b,
    output_column, column_base, output_index,
    value, temporary, old_c,
    bias_value, scale_value, accumulators,
    decoded_argument_form, split_count_scratch,
    count
};

struct ProbeRegisterPin {
    ProbeRegisterRole role;
    unsigned first;
};

struct ProbeArgumentSlot {
    ProbeRegisterRole role;
    Slot slot;
};

struct ComputeProbe {
    std::string_view symbol;
    Sequence body;
    ResourceUsage usage;
};

std::span<const ProbeRegisterPin> reference_probe_register_pins(ComputeProbeMode mode);
AccumulatorRange reference_probe_accumulators(ComputeProbeMode mode);

ComputeProbe build_compute_probe(
    ComputeProbeMode mode, std::span<const ProbeArgumentSlot> argument_slots,
    std::span<const ProbeRegisterPin> fixed_registers, WavefrontSize wave_size,
    std::optional<BatchedProbeRegisters> batched_pins = std::nullopt);
}
