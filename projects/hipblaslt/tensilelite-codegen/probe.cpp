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

struct reference_role {
    probe_role_id role;
    register_role request;
};

// The batched source numbers the instruction and label nodes. Outside the branch
// guard, coarse intervals retain a register through the end of its last region.
constexpr std::array<reference_role, static_cast<std::size_t>(probe_role_id::count)> reference_roles{{
    {probe_role_id::size_m, {"size_m", register_bank::sgpr, 1, 1, {0, 1030}, 20}},
    {probe_role_id::size_n, {"size_n", register_bank::sgpr, 1, 1, {1, 1030}, 21}},
    {probe_role_id::batch_count, {"batch_count", register_bank::sgpr, 1, 1, {2, 99}, 23}},
    {probe_role_id::size_k, {"size_k", register_bank::sgpr, 1, 1, {3, 398}, 22}},
    {probe_role_id::matrix_a, {"matrix_a", register_bank::sgpr, 2, 2, {4, 398}, 24}},
    {probe_role_id::matrix_b, {"matrix_b", register_bank::sgpr, 2, 2, {5, 398}, 26}},
    {probe_role_id::stride_a_m, {"stride_a_m", register_bank::sgpr, 1, 1, {6, 398}, 28}},
    {probe_role_id::stride_b_k, {"stride_b_k", register_bank::sgpr, 1, 1, {7, 398}, 29}},
    {probe_role_id::alpha, {"alpha", register_bank::sgpr, 1, 1, {8, 1030}, 30}},
    {probe_role_id::beta, {"beta", register_bank::sgpr, 1, 1, {9, 1030}, 31}},
    {probe_role_id::matrix_d, {"matrix_d", register_bank::sgpr, 2, 2, {10, 1030}, 32}},
    {probe_role_id::matrix_c, {"matrix_c", register_bank::sgpr, 2, 2, {11, 1030}, 34}},
    {probe_role_id::stride_d_n, {"stride_d_n", register_bank::sgpr, 1, 1, {12, 1030}, 36}},
    {probe_role_id::stride_c_n, {"stride_c_n", register_bank::sgpr, 1, 1, {13, 1030}, 37}},
    {probe_role_id::scale_alpha, {"scale_alpha", register_bank::sgpr, 2, 2, {14, 1030}, 38}},
    {probe_role_id::bias, {"bias", register_bank::sgpr, 2, 2, {15, 1030}, 40}},
    {probe_role_id::bias_type, {"bias_type", register_bank::sgpr, 1, 1, {16, 1030}, 42}},
    {probe_role_id::bias_stride, {"bias_stride", register_bank::sgpr, 1, 1, {17, 1030}, 43}},
    {probe_role_id::activation_alpha, {"activation_alpha", register_bank::sgpr, 1, 1, {18, 1030}, 44}},
    {probe_role_id::activation_beta, {"activation_beta", register_bank::sgpr, 1, 1, {19, 1030}, 45}},
    {probe_role_id::activation_type, {"activation_type", register_bank::sgpr, 1, 1, {20, 1030}, 46}},
    {probe_role_id::stride_a_batch, {"stride_a_batch", register_bank::sgpr, 1, 1, {21, 163}, 48}},
    {probe_role_id::stride_b_batch, {"stride_b_batch", register_bank::sgpr, 1, 1, {22, 163}, 49}},
    {probe_role_id::stride_d_batch, {"stride_d_batch", register_bank::sgpr, 1, 1, {23, 163}, 50}},
    {probe_role_id::stride_c_batch, {"stride_c_batch", register_bank::sgpr, 1, 1, {24, 163}, 51}},
    {probe_role_id::gemm_info, {"gemm_info", register_bank::sgpr, 1, 1, {25, 35}, 52}},
    {probe_role_id::kernel_info, {"kernel_info", register_bank::sgpr, 1, 1, {26, 41}, 53}},
    {probe_role_id::kernel_info1, {"kernel_info1", register_bank::sgpr, 1, 1, {27, 33}, 54}},
    {probe_role_id::workgroup_count, {"workgroup_count", register_bank::sgpr, 1, 1, {28, 33}, 55}},
    {probe_role_id::batch_offset_d, {"batch_offset_d", register_bank::sgpr, 2, 2, {29, 163}, 56}},
    {probe_role_id::batch_offset_c, {"batch_offset_c", register_bank::sgpr, 2, 2, {30, 163}, 58}},
    {probe_role_id::batch_offset_a, {"batch_offset_a", register_bank::sgpr, 2, 2, {31, 163}, 60}},
    {probe_role_id::batch_offset_b, {"batch_offset_b", register_bank::sgpr, 2, 2, {32, 163}, 62}},
    {probe_role_id::kernarg, {"kernarg", register_bank::sgpr, 2, 2, {0, 32}, 0}},
    {probe_role_id::workgroup_x, {"workgroup_x", register_bank::sgpr, 1, 1, {0, 171}, 2}},
    {probe_role_id::workgroup_y, {"workgroup_y", register_bank::sgpr, 1, 1, {0, 1030}, 3}},
    {probe_role_id::batch, {"batch", register_bank::sgpr, 1, 1, {0, 1030}, 4}},
    {probe_role_id::routing_linear, {"routing_linear", register_bank::sgpr, 1, 1, {48, 99}, 76}},
    {probe_role_id::routing_tiles_m, {"routing_tiles_m", register_bank::sgpr, 1, 1, {48, 99}, 77}},
    {probe_role_id::routing_tiles_n, {"routing_tiles_n", register_bank::sgpr, 1, 1, {48, 99}, 78}},
    {probe_role_id::routing_remainder, {"routing_remainder", register_bank::sgpr, 1, 1, {48, 99}, 79}},
    {probe_role_id::routing_quotient_x, {"routing_quotient_x", register_bank::sgpr, 1, 1, {48, 99}, 66}},
    {probe_role_id::routing_quotient_y, {"routing_quotient_y", register_bank::sgpr, 1, 1, {48, 99}, 67}},
    {probe_role_id::routing_batch_scratch, {"routing_batch_scratch", register_bank::sgpr, 2, 2, {48, 163}, 64}},
    {probe_role_id::reduction_index, {"reduction_index", register_bank::sgpr, 1, 1, {185, 398}, 68}},
    {probe_role_id::one, {"one", register_bank::sgpr, 1, 1, {34, 1030}, 69}},
    {probe_role_id::exec_outer, {"exec_outer", register_bank::sgpr, 2, 2, {181, 1030}, 70}},
    {probe_role_id::exec_inner, {"exec_inner", register_bank::sgpr, 2, 2, {181, 1030}, 72}},
    {probe_role_id::scalar_scratch, {"scalar_scratch", register_bank::sgpr, 1, 1, {165, 1030}, 74}},
    {probe_role_id::lane_serial, {"lane_serial", register_bank::vgpr, 1, 1, {0, 1030}, 0}},
    {probe_role_id::row, {"row", register_bank::vgpr, 1, 1, {165, 1030}, 1}},
    {probe_role_id::compute_column, {"compute_column", register_bank::vgpr, 1, 1, {165, 398}, 2}},
    {probe_role_id::lane_k, {"lane_k", register_bank::vgpr, 1, 1, {165, 398}, 3}},
    {probe_role_id::coordinate_temp, {"coordinate_temp", register_bank::vgpr, 1, 1, {165, 398}, 4}},
    {probe_role_id::element_k, {"element_k", register_bank::vgpr, 1, 1, {165, 398}, 7}},
    {probe_role_id::address, {"address", register_bank::vgpr, 2, 2, {181, 1030}, 8}},
    {probe_role_id::address_scratch, {"address_scratch", register_bank::vgpr, 2, 2, {181, 1030}, 10}},
    {probe_role_id::halves, {"halves", register_bank::vgpr, 4, 2, {181, 398}, 18}},
    {probe_role_id::packed_a, {"packed_a", register_bank::vgpr, 2, 2, {181, 398}, 14}},
    {probe_role_id::packed_b, {"packed_b", register_bank::vgpr, 2, 2, {181, 398}, 16}},
    {probe_role_id::output_column, {"output_column", register_bank::vgpr, 1, 1, {399, 1030}, 6}},
    {probe_role_id::column_base, {"column_base", register_bank::vgpr, 1, 1, {399, 1030}, 5}},
    {probe_role_id::output_index, {"output_index", register_bank::vgpr, 1, 1, {399, 1030}, 7}},
    {probe_role_id::value, {"value", register_bank::vgpr, 1, 1, {399, 1030}, 24}},
    {probe_role_id::temporary, {"temporary", register_bank::vgpr, 1, 1, {399, 1030}, 25}},
    {probe_role_id::old_c, {"old_c", register_bank::vgpr, 1, 1, {399, 1030}, 26}},
    {probe_role_id::bias_value, {"bias_value", register_bank::vgpr, 1, 1, {399, 1030}, 27}},
    {probe_role_id::scale_value, {"scale_value", register_bank::vgpr, 1, 1, {399, 1030}, 28}},
    {probe_role_id::accumulators, {"accumulators", register_bank::agpr, 4, 4, {181, 1030}, 0}},
    {probe_role_id::decoded_argument_form, {"decoded_argument_form", register_bank::sgpr, 1, 1, {35, 105}, 80}},
    {probe_role_id::split_count_scratch, {"split_count_scratch", register_bank::sgpr, 1, 1, {41, 42}, 81}},
}};

constexpr register_limits gfx950_limits{102, 128, 128};
constexpr auto argument_count=static_cast<std::size_t>(probe_role_id::kernarg);
constexpr auto ordinary_count=static_cast<std::size_t>(probe_role_id::decoded_argument_form);

constexpr auto reference_pins=[] {
    std::array<probe_register_pin,reference_roles.size()> pins{};
    for (std::size_t index=0; index<reference_roles.size(); ++index) {
        const auto& entry=reference_roles[index];
        validate_register_request(entry.request,gfx950_limits);
        if (static_cast<std::size_t>(entry.role)!=index || !entry.request.fixed_first)
            throw std::invalid_argument("invalid reference register role order");
        pins[index]={entry.role,*entry.request.fixed_first};
    }
    return pins;
}();

std::size_t probe_role_count(compute_probe_mode mode) {
    switch (mode) {
    case compute_probe_mode::compute: return ordinary_count;
    case compute_probe_mode::batched: return reference_roles.size();
    }
    throw std::invalid_argument("invalid compute probe mode");
}

register_allocation allocate_probe_registers(compute_probe_mode mode,
    std::span<const probe_register_pin> fixed_registers, std::optional<batched_probe_registers> batched_pins) {
    const auto count=probe_role_count(mode);
    std::vector<register_role> roles;
    roles.reserve(count);
    for (const auto& reference:std::span(reference_roles).first(count)) {
        auto role=reference.request;
        if (reference.role!=probe_role_id::kernarg && reference.role!=probe_role_id::workgroup_x &&
            reference.role!=probe_role_id::workgroup_y && reference.role!=probe_role_id::batch &&
            reference.role!=probe_role_id::lane_serial)
            role.fixed_first.reset();
        roles.push_back(role);
    }
    std::array<bool,reference_roles.size()> supplied{};
    for (const auto& pin:fixed_registers) {
        const auto index=static_cast<std::size_t>(pin.role);
        if (index>=count) throw std::invalid_argument("unknown probe register pin");
        auto& role=roles[index];
        if (supplied[index] || (role.fixed_first && *role.fixed_first!=pin.first))
            throw std::invalid_argument("duplicate or incompatible probe register pin: "+std::string(role.name));
        supplied[index]=true;
        role.fixed_first=pin.first;
    }
    if (mode==compute_probe_mode::batched && batched_pins) {
        for (const auto reg:{batched_pins->decoded_argument_form,batched_pins->split_count_scratch}) {
            validate_guard_scalar(reg);
            if (reg.first<80 || reg.first>=gfx950_limits.sgpr)
                throw std::invalid_argument("batched probe guard requires an unreserved gfx950 scalar register");
        }
        roles[static_cast<std::size_t>(probe_role_id::decoded_argument_form)].fixed_first=batched_pins->decoded_argument_form.first;
        roles[static_cast<std::size_t>(probe_role_id::split_count_scratch)].fixed_first=batched_pins->split_count_scratch.first;
    }
    return allocate_registers(roles,gfx950_limits);
}

void require_effects(const region_effects& effects, accumulator_range accumulators,
                     unsigned accumulator_writes, std::initializer_list<register_operand> expected_writes) {
    const auto equal=[](register_operand left, register_operand right) {
        return left.bank==right.bank && left.first==right.first && left.width==right.width;
    };
    if (effects.accumulator_first!=accumulators.first || effects.accumulator_count!=accumulator_writes ||
        !std::equal(expected_writes.begin(),expected_writes.end(),effects.register_writes.begin(),
                    effects.register_writes.end(),equal))
        throw std::invalid_argument("probe region effects disagree with allocated register roles");
}
}

std::span<const probe_register_pin> reference_probe_register_pins(compute_probe_mode mode) {
    return std::span(reference_pins).first(probe_role_count(mode));
}

compute_probe build_compute_probe(compute_probe_mode mode, std::span<const probe_argument_slot> argument_slots,
    std::span<const probe_register_pin> fixed_registers, wavefront_size wave_size,
    std::optional<batched_probe_registers> batched_pins) {
    if (wave_size!=wavefront_size::wave64)
        throw std::invalid_argument("complete compute probe requires wave64");
    const bool batched=mode==compute_probe_mode::batched;
    const auto allocation=allocate_probe_registers(mode,fixed_registers,batched_pins);
    const auto reg=[&](probe_role_id role) { return allocation.reg(static_cast<std::size_t>(role)); };
    const auto accumulators=allocation.accumulator(static_cast<std::size_t>(probe_role_id::accumulators));
    if (argument_slots.size()!=argument_count)
        throw std::invalid_argument("compute probe requires one slot for each argument role");
    std::array<argument_load,argument_count> argument_loads{};
    std::array<bool,argument_count> bound{};
    for (const auto [role,slot]:argument_slots) {
        const auto index=static_cast<std::size_t>(role);
        if (index>=argument_count || bound[index])
            throw std::invalid_argument("invalid or repeated probe argument role");
        bound[index]=true;
        argument_loads[index]={slot,reg(role)};
    }
    const mfma_tile tile{
        reg(probe_role_id::reduction_index),reg(probe_role_id::size_m),reg(probe_role_id::size_n),reg(probe_role_id::size_k),
        reg(probe_role_id::matrix_a),reg(probe_role_id::matrix_b),reg(probe_role_id::stride_a_m),reg(probe_role_id::stride_b_k),reg(probe_role_id::one)};
    const compute_registers compute{
        reg(probe_role_id::lane_serial),reg(probe_role_id::row),reg(probe_role_id::compute_column),reg(probe_role_id::lane_k),
        reg(probe_role_id::coordinate_temp),reg(probe_role_id::element_k),reg(probe_role_id::address),reg(probe_role_id::address_scratch),
        reg(probe_role_id::halves),reg(probe_role_id::packed_a),reg(probe_role_id::packed_b),reg(probe_role_id::exec_outer),reg(probe_role_id::exec_inner),
        reg(probe_role_id::scalar_scratch),accumulators.first};
    const output_inputs inputs{
        reg(probe_role_id::lane_serial),reg(probe_role_id::row),reg(probe_role_id::workgroup_y),reg(probe_role_id::size_m),reg(probe_role_id::size_n),
        reg(probe_role_id::matrix_c),reg(probe_role_id::matrix_d),reg(probe_role_id::stride_c_n),reg(probe_role_id::stride_d_n),reg(probe_role_id::alpha),
        reg(probe_role_id::beta),reg(probe_role_id::scale_alpha),reg(probe_role_id::bias),reg(probe_role_id::bias_type),reg(probe_role_id::bias_stride),
        reg(probe_role_id::batch),reg(probe_role_id::activation_type),reg(probe_role_id::activation_alpha),reg(probe_role_id::activation_beta),
        reg(probe_role_id::one)};
    const output_registers output{
        reg(probe_role_id::output_column),reg(probe_role_id::column_base),reg(probe_role_id::output_index),reg(probe_role_id::address),
        reg(probe_role_id::address_scratch),reg(probe_role_id::value),reg(probe_role_id::temporary),reg(probe_role_id::old_c),reg(probe_role_id::bias_value),
        reg(probe_role_id::scale_value),reg(probe_role_id::exec_outer),reg(probe_role_id::exec_inner),reg(probe_role_id::scalar_scratch),
        accumulators.first};
    require_effects(compute_effects(compute,tile),accumulators,accumulators.width,
        {reg(probe_role_id::row),reg(probe_role_id::compute_column),reg(probe_role_id::lane_k),reg(probe_role_id::coordinate_temp),
         reg(probe_role_id::element_k),reg(probe_role_id::address),reg(probe_role_id::address_scratch),reg(probe_role_id::halves),
         reg(probe_role_id::packed_a),reg(probe_role_id::packed_b),reg(probe_role_id::exec_outer),reg(probe_role_id::exec_inner),
         reg(probe_role_id::scalar_scratch),reg(probe_role_id::reduction_index)});
    require_effects(output_effects(output),accumulators,0,
        {reg(probe_role_id::output_column),reg(probe_role_id::column_base),reg(probe_role_id::output_index),reg(probe_role_id::address),
         reg(probe_role_id::address_scratch),reg(probe_role_id::value),reg(probe_role_id::temporary),reg(probe_role_id::old_c),
         reg(probe_role_id::bias_value),reg(probe_role_id::scale_value),reg(probe_role_id::exec_outer),reg(probe_role_id::exec_inner),
         reg(probe_role_id::scalar_scratch)});
    instruction_sequence body;
    body.append(inline_arguments(argument_loads,reg(probe_role_id::kernarg),reg(probe_role_id::one)));
    register_operand decoded_argument_form{};
    if (batched) {
        const batched_probe_registers registers{reg(probe_role_id::decoded_argument_form),reg(probe_role_id::split_count_scratch)};
        const auto guard=emit_batched_argument_guard(reg(probe_role_id::gemm_info),reg(probe_role_id::kernel_info),registers,
                                                     "batch_route_valid","probe_end");
        body.append(guard.instructions);
        decoded_argument_form=guard.decoded_argument_form;
    }
    body.emit("s_cmp_eq_u32",{reg(probe_role_id::size_m),std::int64_t(0)});
    body.emit("s_cbranch_scc1",{std::string("probe_end")});
    body.emit("s_cmp_eq_u32",{reg(probe_role_id::size_n),std::int64_t(0)});
    body.emit("s_cbranch_scc1",{std::string("probe_end")});
    body.append(decode_flat_workgroups(
        {reg(probe_role_id::workgroup_x),reg(probe_role_id::size_m),reg(probe_role_id::size_n),reg(probe_role_id::workgroup_x),
         reg(probe_role_id::workgroup_y),reg(probe_role_id::batch),reg(probe_role_id::routing_tiles_m),reg(probe_role_id::routing_tiles_n),
         reg(probe_role_id::routing_linear),reg(probe_role_id::routing_remainder),reg(probe_role_id::routing_quotient_x),
         reg(probe_role_id::routing_quotient_y),reg(probe_role_id::routing_batch_scratch).part(0)},"normal"));
    body.emit("s_cmp_ge_u32",{reg(probe_role_id::batch),reg(probe_role_id::batch_count)});
    body.emit("s_cbranch_scc1",{std::string("probe_end")});
    body.append(emit_alpha_zero_guard(reg(probe_role_id::alpha),reg(probe_role_id::size_k),"alpha_nonzero",wave_size));
    const std::array bases{
        batch_tensor{reg(probe_role_id::matrix_a),reg(probe_role_id::stride_a_batch),2},
        batch_tensor{reg(probe_role_id::matrix_b),reg(probe_role_id::stride_b_batch),2},
        batch_tensor{reg(probe_role_id::matrix_d),reg(probe_role_id::stride_d_batch),4},
        batch_tensor{reg(probe_role_id::matrix_c),reg(probe_role_id::stride_c_batch),4}};
    const auto batch_scratch=reg(probe_role_id::routing_batch_scratch);
    const auto batch=reg(probe_role_id::batch);
    if (batched) {
        body.emit("s_cmp_eq_u32",{decoded_argument_form,std::int64_t(3)});
        body.emit("s_cbranch_scc0",{std::string("batch_strided")});
        body.emit("s_cmp_eq_u32",{reg(probe_role_id::size_k),std::int64_t(0)});
        body.emit("s_cbranch_scc1",{std::string("batch_inputs_done")});
        body.append(pointer_array_base(reg(probe_role_id::matrix_a),reg(probe_role_id::batch_offset_a),batch,batch_scratch));
        body.append(pointer_array_base(reg(probe_role_id::matrix_b),reg(probe_role_id::batch_offset_b),batch,batch_scratch));
        body.label("batch_inputs_done");
        body.append(pointer_array_base(reg(probe_role_id::matrix_c),reg(probe_role_id::batch_offset_c),batch,batch_scratch));
        body.append(pointer_array_base(reg(probe_role_id::matrix_d),reg(probe_role_id::batch_offset_d),batch,batch_scratch));
        body.emit("s_branch",{std::string("batch_bases_done")});
        body.label("batch_strided");
    }
    body.append(strided_batch_bases(bases,batch,batch_scratch));
    if (batched) body.label("batch_bases_done");
    body.append(tile_coordinates(compute,reg(probe_role_id::workgroup_x),reg(probe_role_id::workgroup_y)));
    body.append(reduction(tile,compute,"compute_probe"));
    body.append(output_tile(inputs,output,"output_probe"));
    body.label("probe_end");
    body.emit("s_endpgm");
    const auto usage=resources(body,accumulators.first,accumulators.width);
    return {batched?"native_mfma_batched_probe_not_k0":"native_mfma_normal_probe_not_k0",std::move(body),usage};
}
}
