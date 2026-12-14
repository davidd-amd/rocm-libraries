// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "probe.hpp"

#include "batch.hpp"
#include "compute.hpp"
#include "output.hpp"
#include "routing.hpp"

namespace tensilelite::codegen {
namespace {
using probe_role_id = probe_register_role;

void require_effects(const region_effects& effects, accumulator_range accumulators,
                     unsigned accumulator_writes, std::initializer_list<register_operand> expected_writes) {
    const auto equal=[](register_operand left, register_operand right) {
        return left.bank==right.bank && left.first==right.first && left.width==right.width;
    };
    if (effects.accumulator_first!=accumulators.first || effects.accumulator_count!=accumulator_writes ||
        !std::equal(expected_writes.begin(), expected_writes.end(), effects.register_writes.begin(),
                    effects.register_writes.end(), equal))
        throw std::invalid_argument("probe region effects disagree with allocated register roles");
}
}

compute_probe build_compute_probe(compute_probe_mode mode, std::span<const probe_argument_slot> argument_slots,
    std::span<const probe_register_pin> fixed_registers, wavefront_size wave_size,
    std::optional<batched_probe_registers> batched_pins) {
    if (wave_size!=wavefront_size::wave64)
        throw std::invalid_argument("complete compute probe requires wave64");
    const bool batched=mode==compute_probe_mode::batched;
    const auto allocation=plan_probe_registers(mode, fixed_registers, batched_pins);
    const auto reg=[&](probe_role_id role) { return allocation.reg(static_cast<std::size_t>(role)); };
    const auto accumulators=allocation.accumulator(static_cast<std::size_t>(probe_role_id::accumulators));
    const auto argument_loads=bind_probe_arguments(argument_slots, allocation);
    const mfma_tile tile{
        reg(probe_role_id::reduction_index), reg(probe_role_id::size_m), reg(probe_role_id::size_n), reg(probe_role_id::size_k),
        reg(probe_role_id::matrix_a), reg(probe_role_id::matrix_b), reg(probe_role_id::stride_a_m), reg(probe_role_id::stride_b_k), reg(probe_role_id::one)};
    const compute_registers compute{
        reg(probe_role_id::lane_serial), reg(probe_role_id::row), reg(probe_role_id::compute_column), reg(probe_role_id::lane_k),
        reg(probe_role_id::coordinate_temp), reg(probe_role_id::element_k), reg(probe_role_id::address), reg(probe_role_id::address_scratch),
        reg(probe_role_id::halves), reg(probe_role_id::packed_a), reg(probe_role_id::packed_b), reg(probe_role_id::exec_outer), reg(probe_role_id::exec_inner),
        reg(probe_role_id::scalar_scratch), accumulators.first};
    const output_inputs inputs{
        reg(probe_role_id::lane_serial), reg(probe_role_id::row), reg(probe_role_id::workgroup_y), reg(probe_role_id::size_m), reg(probe_role_id::size_n),
        reg(probe_role_id::matrix_c), reg(probe_role_id::matrix_d), reg(probe_role_id::stride_c_n), reg(probe_role_id::stride_d_n), reg(probe_role_id::alpha),
        reg(probe_role_id::beta), reg(probe_role_id::scale_alpha), reg(probe_role_id::bias), reg(probe_role_id::bias_type), reg(probe_role_id::bias_stride),
        reg(probe_role_id::batch), reg(probe_role_id::activation_type), reg(probe_role_id::activation_alpha), reg(probe_role_id::activation_beta),
        reg(probe_role_id::one)};
    const output_registers output{
        reg(probe_role_id::output_column), reg(probe_role_id::column_base), reg(probe_role_id::output_index), reg(probe_role_id::address),
        reg(probe_role_id::address_scratch), reg(probe_role_id::value), reg(probe_role_id::temporary), reg(probe_role_id::old_c), reg(probe_role_id::bias_value),
        reg(probe_role_id::scale_value), reg(probe_role_id::exec_outer), reg(probe_role_id::exec_inner), reg(probe_role_id::scalar_scratch),
        accumulators.first};
    require_effects(compute_effects(compute, tile), accumulators, accumulators.width,
        {reg(probe_role_id::row), reg(probe_role_id::compute_column), reg(probe_role_id::lane_k), reg(probe_role_id::coordinate_temp),
         reg(probe_role_id::element_k), reg(probe_role_id::address), reg(probe_role_id::address_scratch), reg(probe_role_id::halves),
         reg(probe_role_id::packed_a), reg(probe_role_id::packed_b), reg(probe_role_id::exec_outer), reg(probe_role_id::exec_inner),
         reg(probe_role_id::scalar_scratch), reg(probe_role_id::reduction_index)});
    require_effects(output_effects(output), accumulators, 0,
        {reg(probe_role_id::output_column), reg(probe_role_id::column_base), reg(probe_role_id::output_index), reg(probe_role_id::address),
         reg(probe_role_id::address_scratch), reg(probe_role_id::value), reg(probe_role_id::temporary), reg(probe_role_id::old_c),
         reg(probe_role_id::bias_value), reg(probe_role_id::scale_value), reg(probe_role_id::exec_outer), reg(probe_role_id::exec_inner),
         reg(probe_role_id::scalar_scratch)});
    instruction_sequence body;
    body.append(inline_arguments(argument_loads, reg(probe_role_id::kernarg), reg(probe_role_id::one)));
    register_operand decoded_argument_form{};
    if (batched) {
        const batched_probe_registers registers{reg(probe_role_id::decoded_argument_form), reg(probe_role_id::split_count_scratch)};
        const auto guard=emit_batched_argument_guard(reg(probe_role_id::gemm_info), reg(probe_role_id::kernel_info), registers,
                                                     "batch_route_valid", "probe_end");
        body.append(guard.instructions);
        decoded_argument_form=guard.decoded_argument_form;
    }
    body.emit("s_cmp_eq_u32", {reg(probe_role_id::size_m), std::int64_t(0)});
    body.emit("s_cbranch_scc1", {std::string("probe_end")});
    body.emit("s_cmp_eq_u32", {reg(probe_role_id::size_n), std::int64_t(0)});
    body.emit("s_cbranch_scc1", {std::string("probe_end")});
    body.append(decode_flat_workgroups(
        {reg(probe_role_id::workgroup_x), reg(probe_role_id::size_m), reg(probe_role_id::size_n), reg(probe_role_id::workgroup_x),
         reg(probe_role_id::workgroup_y), reg(probe_role_id::batch), reg(probe_role_id::routing_tiles_m), reg(probe_role_id::routing_tiles_n),
         reg(probe_role_id::routing_linear), reg(probe_role_id::routing_remainder), reg(probe_role_id::routing_quotient_x),
         reg(probe_role_id::routing_quotient_y), reg(probe_role_id::routing_batch_scratch).part(0)}, "normal"));
    body.emit("s_cmp_ge_u32", {reg(probe_role_id::batch), reg(probe_role_id::batch_count)});
    body.emit("s_cbranch_scc1", {std::string("probe_end")});
    body.append(emit_alpha_zero_guard(reg(probe_role_id::alpha), reg(probe_role_id::size_k), "alpha_nonzero", wave_size));
    const std::array bases{
        batch_tensor{reg(probe_role_id::matrix_a), reg(probe_role_id::stride_a_batch), 2},
        batch_tensor{reg(probe_role_id::matrix_b), reg(probe_role_id::stride_b_batch), 2},
        batch_tensor{reg(probe_role_id::matrix_d), reg(probe_role_id::stride_d_batch), 4},
        batch_tensor{reg(probe_role_id::matrix_c), reg(probe_role_id::stride_c_batch), 4}};
    const auto batch_scratch=reg(probe_role_id::routing_batch_scratch);
    const auto batch=reg(probe_role_id::batch);
    if (batched) {
        body.emit("s_cmp_eq_u32", {decoded_argument_form, std::int64_t(3)});
        body.emit("s_cbranch_scc0", {std::string("batch_strided")});
        body.emit("s_cmp_eq_u32", {reg(probe_role_id::size_k), std::int64_t(0)});
        body.emit("s_cbranch_scc1", {std::string("batch_inputs_done")});
        body.append(pointer_array_base(reg(probe_role_id::matrix_a), reg(probe_role_id::batch_offset_a), batch, batch_scratch));
        body.append(pointer_array_base(reg(probe_role_id::matrix_b), reg(probe_role_id::batch_offset_b), batch, batch_scratch));
        body.label("batch_inputs_done");
        body.append(pointer_array_base(reg(probe_role_id::matrix_c), reg(probe_role_id::batch_offset_c), batch, batch_scratch));
        body.append(pointer_array_base(reg(probe_role_id::matrix_d), reg(probe_role_id::batch_offset_d), batch, batch_scratch));
        body.emit("s_branch", {std::string("batch_bases_done")});
        body.label("batch_strided");
    }
    body.append(strided_batch_bases(bases, batch, batch_scratch));
    if (batched) body.label("batch_bases_done");
    body.append(tile_coordinates(compute, reg(probe_role_id::workgroup_x), reg(probe_role_id::workgroup_y)));
    body.append(reduction(tile, compute, "compute_probe"));
    body.append(output_tile(inputs, output, "output_probe"));
    body.label("probe_end");
    body.emit("s_endpgm");
    const auto usage=resources(body, accumulators.first, accumulators.width);
    return {batched?"native_mfma_batched_probe_not_k0":"native_mfma_normal_probe_not_k0", std::move(body), usage};
}
}
