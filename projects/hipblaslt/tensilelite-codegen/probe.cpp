// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "probe.hpp"

#include "batch.hpp"
#include "compute.hpp"
#include "output.hpp"
#include "routing.hpp"

namespace tensilelite::codegen {
namespace {
using Role = ProbeRegisterRole;

struct ReferenceRole {
    Role role;
    RegisterRole request;
};

// The batched source numbers the instruction and label nodes. Outside the branch
// guard, coarse intervals retain a register through the end of its last region.
constexpr std::array<ReferenceRole, static_cast<std::size_t>(Role::count)> reference_roles{{
    {Role::size_m, {"size_m", RegisterBank::sgpr, 1, 1, {0, 1030}, 20}},
    {Role::size_n, {"size_n", RegisterBank::sgpr, 1, 1, {1, 1030}, 21}},
    {Role::batch_count, {"batch_count", RegisterBank::sgpr, 1, 1, {2, 99}, 23}},
    {Role::size_k, {"size_k", RegisterBank::sgpr, 1, 1, {3, 398}, 22}},
    {Role::matrix_a, {"matrix_a", RegisterBank::sgpr, 2, 2, {4, 398}, 24}},
    {Role::matrix_b, {"matrix_b", RegisterBank::sgpr, 2, 2, {5, 398}, 26}},
    {Role::stride_a_m, {"stride_a_m", RegisterBank::sgpr, 1, 1, {6, 398}, 28}},
    {Role::stride_b_k, {"stride_b_k", RegisterBank::sgpr, 1, 1, {7, 398}, 29}},
    {Role::alpha, {"alpha", RegisterBank::sgpr, 1, 1, {8, 1030}, 30}},
    {Role::beta, {"beta", RegisterBank::sgpr, 1, 1, {9, 1030}, 31}},
    {Role::matrix_d, {"matrix_d", RegisterBank::sgpr, 2, 2, {10, 1030}, 32}},
    {Role::matrix_c, {"matrix_c", RegisterBank::sgpr, 2, 2, {11, 1030}, 34}},
    {Role::stride_d_n, {"stride_d_n", RegisterBank::sgpr, 1, 1, {12, 1030}, 36}},
    {Role::stride_c_n, {"stride_c_n", RegisterBank::sgpr, 1, 1, {13, 1030}, 37}},
    {Role::scale_alpha, {"scale_alpha", RegisterBank::sgpr, 2, 2, {14, 1030}, 38}},
    {Role::bias, {"bias", RegisterBank::sgpr, 2, 2, {15, 1030}, 40}},
    {Role::bias_type, {"bias_type", RegisterBank::sgpr, 1, 1, {16, 1030}, 42}},
    {Role::bias_stride, {"bias_stride", RegisterBank::sgpr, 1, 1, {17, 1030}, 43}},
    {Role::activation_alpha, {"activation_alpha", RegisterBank::sgpr, 1, 1, {18, 1030}, 44}},
    {Role::activation_beta, {"activation_beta", RegisterBank::sgpr, 1, 1, {19, 1030}, 45}},
    {Role::activation_type, {"activation_type", RegisterBank::sgpr, 1, 1, {20, 1030}, 46}},
    {Role::stride_a_batch, {"stride_a_batch", RegisterBank::sgpr, 1, 1, {21, 163}, 48}},
    {Role::stride_b_batch, {"stride_b_batch", RegisterBank::sgpr, 1, 1, {22, 163}, 49}},
    {Role::stride_d_batch, {"stride_d_batch", RegisterBank::sgpr, 1, 1, {23, 163}, 50}},
    {Role::stride_c_batch, {"stride_c_batch", RegisterBank::sgpr, 1, 1, {24, 163}, 51}},
    {Role::gemm_info, {"gemm_info", RegisterBank::sgpr, 1, 1, {25, 35}, 52}},
    {Role::kernel_info, {"kernel_info", RegisterBank::sgpr, 1, 1, {26, 41}, 53}},
    {Role::kernel_info1, {"kernel_info1", RegisterBank::sgpr, 1, 1, {27, 33}, 54}},
    {Role::workgroup_count, {"workgroup_count", RegisterBank::sgpr, 1, 1, {28, 33}, 55}},
    {Role::batch_offset_d, {"batch_offset_d", RegisterBank::sgpr, 2, 2, {29, 163}, 56}},
    {Role::batch_offset_c, {"batch_offset_c", RegisterBank::sgpr, 2, 2, {30, 163}, 58}},
    {Role::batch_offset_a, {"batch_offset_a", RegisterBank::sgpr, 2, 2, {31, 163}, 60}},
    {Role::batch_offset_b, {"batch_offset_b", RegisterBank::sgpr, 2, 2, {32, 163}, 62}},
    {Role::kernarg, {"kernarg", RegisterBank::sgpr, 2, 2, {0, 32}, 0}},
    {Role::workgroup_x, {"workgroup_x", RegisterBank::sgpr, 1, 1, {0, 171}, 2}},
    {Role::workgroup_y, {"workgroup_y", RegisterBank::sgpr, 1, 1, {0, 1030}, 3}},
    {Role::batch, {"batch", RegisterBank::sgpr, 1, 1, {0, 1030}, 4}},
    {Role::routing_linear, {"routing_linear", RegisterBank::sgpr, 1, 1, {48, 99}, 76}},
    {Role::routing_tiles_m, {"routing_tiles_m", RegisterBank::sgpr, 1, 1, {48, 99}, 77}},
    {Role::routing_tiles_n, {"routing_tiles_n", RegisterBank::sgpr, 1, 1, {48, 99}, 78}},
    {Role::routing_remainder, {"routing_remainder", RegisterBank::sgpr, 1, 1, {48, 99}, 79}},
    {Role::routing_quotient_x, {"routing_quotient_x", RegisterBank::sgpr, 1, 1, {48, 99}, 66}},
    {Role::routing_quotient_y, {"routing_quotient_y", RegisterBank::sgpr, 1, 1, {48, 99}, 67}},
    {Role::routing_batch_scratch, {"routing_batch_scratch", RegisterBank::sgpr, 2, 2, {48, 163}, 64}},
    {Role::reduction_index, {"reduction_index", RegisterBank::sgpr, 1, 1, {185, 398}, 68}},
    {Role::one, {"one", RegisterBank::sgpr, 1, 1, {34, 1030}, 69}},
    {Role::exec_outer, {"exec_outer", RegisterBank::sgpr, 2, 2, {181, 1030}, 70}},
    {Role::exec_inner, {"exec_inner", RegisterBank::sgpr, 2, 2, {181, 1030}, 72}},
    {Role::scalar_scratch, {"scalar_scratch", RegisterBank::sgpr, 1, 1, {165, 1030}, 74}},
    {Role::lane_serial, {"lane_serial", RegisterBank::vgpr, 1, 1, {0, 1030}, 0}},
    {Role::row, {"row", RegisterBank::vgpr, 1, 1, {165, 1030}, 1}},
    {Role::compute_column, {"compute_column", RegisterBank::vgpr, 1, 1, {165, 398}, 2}},
    {Role::lane_k, {"lane_k", RegisterBank::vgpr, 1, 1, {165, 398}, 3}},
    {Role::coordinate_temp, {"coordinate_temp", RegisterBank::vgpr, 1, 1, {165, 398}, 4}},
    {Role::element_k, {"element_k", RegisterBank::vgpr, 1, 1, {165, 398}, 7}},
    {Role::address, {"address", RegisterBank::vgpr, 2, 2, {181, 1030}, 8}},
    {Role::address_scratch, {"address_scratch", RegisterBank::vgpr, 2, 2, {181, 1030}, 10}},
    {Role::halves, {"halves", RegisterBank::vgpr, 4, 2, {181, 398}, 18}},
    {Role::packed_a, {"packed_a", RegisterBank::vgpr, 2, 2, {181, 398}, 14}},
    {Role::packed_b, {"packed_b", RegisterBank::vgpr, 2, 2, {181, 398}, 16}},
    {Role::output_column, {"output_column", RegisterBank::vgpr, 1, 1, {399, 1030}, 6}},
    {Role::column_base, {"column_base", RegisterBank::vgpr, 1, 1, {399, 1030}, 5}},
    {Role::output_index, {"output_index", RegisterBank::vgpr, 1, 1, {399, 1030}, 7}},
    {Role::value, {"value", RegisterBank::vgpr, 1, 1, {399, 1030}, 24}},
    {Role::temporary, {"temporary", RegisterBank::vgpr, 1, 1, {399, 1030}, 25}},
    {Role::old_c, {"old_c", RegisterBank::vgpr, 1, 1, {399, 1030}, 26}},
    {Role::bias_value, {"bias_value", RegisterBank::vgpr, 1, 1, {399, 1030}, 27}},
    {Role::scale_value, {"scale_value", RegisterBank::vgpr, 1, 1, {399, 1030}, 28}},
    {Role::accumulators, {"accumulators", RegisterBank::agpr, 4, 4, {181, 1030}, 0}},
    {Role::decoded_argument_form, {"decoded_argument_form", RegisterBank::sgpr, 1, 1, {35, 105}, 80}},
    {Role::split_count_scratch, {"split_count_scratch", RegisterBank::sgpr, 1, 1, {41, 42}, 81}},
}};

constexpr RegisterLimits gfx950_limits{102, 128, 128};
constexpr auto argument_count=static_cast<std::size_t>(Role::kernarg);
constexpr auto ordinary_count=static_cast<std::size_t>(Role::decoded_argument_form);

constexpr auto reference_pins=[] {
    std::array<ProbeRegisterPin,reference_roles.size()> pins{};
    for (std::size_t index=0; index<reference_roles.size(); ++index) {
        const auto& entry=reference_roles[index];
        validate_register_request(entry.request,gfx950_limits);
        if (static_cast<std::size_t>(entry.role)!=index || !entry.request.fixed_first)
            throw std::invalid_argument("invalid reference register role order");
        pins[index]={entry.role,*entry.request.fixed_first};
    }
    return pins;
}();

std::size_t probe_role_count(ComputeProbeMode mode) {
    switch (mode) {
    case ComputeProbeMode::compute: return ordinary_count;
    case ComputeProbeMode::batched: return reference_roles.size();
    }
    throw std::invalid_argument("invalid compute probe mode");
}

RegisterAllocation allocate_probe_registers(ComputeProbeMode mode,
    std::span<const ProbeRegisterPin> fixed_registers, std::optional<BatchedProbeRegisters> batched_pins) {
    const auto count=probe_role_count(mode);
    std::vector<RegisterRole> roles;
    roles.reserve(count);
    for (const auto& reference:std::span(reference_roles).first(count)) {
        auto role=reference.request;
        if (reference.role!=Role::kernarg && reference.role!=Role::workgroup_x &&
            reference.role!=Role::workgroup_y && reference.role!=Role::batch &&
            reference.role!=Role::lane_serial)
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
    if (mode==ComputeProbeMode::batched && batched_pins) {
        for (const auto reg:{batched_pins->decoded_argument_form,batched_pins->split_count_scratch}) {
            validate_guard_scalar(reg);
            if (reg.first<80 || reg.first>=gfx950_limits.sgpr)
                throw std::invalid_argument("batched probe guard requires an unreserved gfx950 scalar register");
        }
        roles[static_cast<std::size_t>(Role::decoded_argument_form)].fixed_first=batched_pins->decoded_argument_form.first;
        roles[static_cast<std::size_t>(Role::split_count_scratch)].fixed_first=batched_pins->split_count_scratch.first;
    }
    return allocate_registers(roles,gfx950_limits);
}

void require_effects(const RegionEffects& effects, AccumulatorRange accumulators,
                     unsigned accumulator_writes, std::initializer_list<Reg> expected_writes) {
    const auto equal=[](Reg left, Reg right) {
        return left.bank==right.bank && left.first==right.first && left.width==right.width;
    };
    if (effects.accumulator_first!=accumulators.first || effects.accumulator_count!=accumulator_writes ||
        !std::equal(expected_writes.begin(),expected_writes.end(),effects.register_writes.begin(),
                    effects.register_writes.end(),equal))
        throw std::invalid_argument("probe region effects disagree with allocated register roles");
}
}

std::span<const ProbeRegisterPin> reference_probe_register_pins(ComputeProbeMode mode) {
    return std::span(reference_pins).first(probe_role_count(mode));
}

AccumulatorRange reference_probe_accumulators(ComputeProbeMode mode) {
    return allocate_probe_registers(mode,reference_probe_register_pins(mode),std::nullopt)
        .accumulator(static_cast<std::size_t>(Role::accumulators));
}

ComputeProbe build_compute_probe(ComputeProbeMode mode, std::span<const ProbeArgumentSlot> argument_slots,
    std::span<const ProbeRegisterPin> fixed_registers, WavefrontSize wave_size,
    std::optional<BatchedProbeRegisters> batched_pins) {
    if (wave_size!=WavefrontSize::wave64)
        throw std::invalid_argument("complete compute probe requires wave64");
    const bool batched=mode==ComputeProbeMode::batched;
    const auto allocation=allocate_probe_registers(mode,fixed_registers,batched_pins);
    const auto reg=[&](Role role) { return allocation.reg(static_cast<std::size_t>(role)); };
    const auto accumulators=allocation.accumulator(static_cast<std::size_t>(Role::accumulators));
    if (argument_slots.size()!=argument_count)
        throw std::invalid_argument("compute probe requires one slot for each argument role");
    std::array<ArgumentLoad,argument_count> argument_loads{};
    std::array<bool,argument_count> bound{};
    for (const auto [role,slot]:argument_slots) {
        const auto index=static_cast<std::size_t>(role);
        if (index>=argument_count || bound[index])
            throw std::invalid_argument("invalid or repeated probe argument role");
        bound[index]=true;
        argument_loads[index]={slot,reg(role)};
    }
    const MfmaTile tile{
        reg(Role::reduction_index),reg(Role::size_m),reg(Role::size_n),reg(Role::size_k),
        reg(Role::matrix_a),reg(Role::matrix_b),reg(Role::stride_a_m),reg(Role::stride_b_k),reg(Role::one)};
    const ComputeRegisters compute{
        reg(Role::lane_serial),reg(Role::row),reg(Role::compute_column),reg(Role::lane_k),
        reg(Role::coordinate_temp),reg(Role::element_k),reg(Role::address),reg(Role::address_scratch),
        reg(Role::halves),reg(Role::packed_a),reg(Role::packed_b),reg(Role::exec_outer),reg(Role::exec_inner),
        reg(Role::scalar_scratch),accumulators.first};
    const OutputInputs inputs{
        reg(Role::lane_serial),reg(Role::row),reg(Role::workgroup_y),reg(Role::size_m),reg(Role::size_n),
        reg(Role::matrix_c),reg(Role::matrix_d),reg(Role::stride_c_n),reg(Role::stride_d_n),reg(Role::alpha),
        reg(Role::beta),reg(Role::scale_alpha),reg(Role::bias),reg(Role::bias_type),reg(Role::bias_stride),
        reg(Role::batch),reg(Role::activation_type),reg(Role::activation_alpha),reg(Role::activation_beta),
        reg(Role::one)};
    const OutputRegisters output{
        reg(Role::output_column),reg(Role::column_base),reg(Role::output_index),reg(Role::address),
        reg(Role::address_scratch),reg(Role::value),reg(Role::temporary),reg(Role::old_c),reg(Role::bias_value),
        reg(Role::scale_value),reg(Role::exec_outer),reg(Role::exec_inner),reg(Role::scalar_scratch),
        accumulators.first};
    require_effects(compute_effects(compute,tile),accumulators,accumulators.width,
        {reg(Role::row),reg(Role::compute_column),reg(Role::lane_k),reg(Role::coordinate_temp),
         reg(Role::element_k),reg(Role::address),reg(Role::address_scratch),reg(Role::halves),
         reg(Role::packed_a),reg(Role::packed_b),reg(Role::exec_outer),reg(Role::exec_inner),
         reg(Role::scalar_scratch),reg(Role::reduction_index)});
    require_effects(output_effects(output),accumulators,0,
        {reg(Role::output_column),reg(Role::column_base),reg(Role::output_index),reg(Role::address),
         reg(Role::address_scratch),reg(Role::value),reg(Role::temporary),reg(Role::old_c),
         reg(Role::bias_value),reg(Role::scale_value),reg(Role::exec_outer),reg(Role::exec_inner),
         reg(Role::scalar_scratch)});
    Sequence body;
    body.append(inline_arguments(argument_loads,reg(Role::kernarg),reg(Role::one)));
    Reg decoded_argument_form{};
    if (batched) {
        const BatchedProbeRegisters registers{reg(Role::decoded_argument_form),reg(Role::split_count_scratch)};
        const auto guard=emit_batched_argument_guard(reg(Role::gemm_info),reg(Role::kernel_info),registers,
                                                     "batch_route_valid","probe_end");
        body.append(guard.instructions);
        decoded_argument_form=guard.decoded_argument_form;
    }
    body.emit("s_cmp_eq_u32",{reg(Role::size_m),std::int64_t(0)});
    body.emit("s_cbranch_scc1",{std::string("probe_end")});
    body.emit("s_cmp_eq_u32",{reg(Role::size_n),std::int64_t(0)});
    body.emit("s_cbranch_scc1",{std::string("probe_end")});
    body.append(decode_flat_workgroups(
        {reg(Role::workgroup_x),reg(Role::size_m),reg(Role::size_n),reg(Role::workgroup_x),
         reg(Role::workgroup_y),reg(Role::batch),reg(Role::routing_tiles_m),reg(Role::routing_tiles_n),
         reg(Role::routing_linear),reg(Role::routing_remainder),reg(Role::routing_quotient_x),
         reg(Role::routing_quotient_y),reg(Role::routing_batch_scratch).part(0)},"normal"));
    body.emit("s_cmp_ge_u32",{reg(Role::batch),reg(Role::batch_count)});
    body.emit("s_cbranch_scc1",{std::string("probe_end")});
    body.append(emit_alpha_zero_guard(reg(Role::alpha),reg(Role::size_k),"alpha_nonzero",wave_size));
    const std::array bases{
        BatchTensor{reg(Role::matrix_a),reg(Role::stride_a_batch),2},
        BatchTensor{reg(Role::matrix_b),reg(Role::stride_b_batch),2},
        BatchTensor{reg(Role::matrix_d),reg(Role::stride_d_batch),4},
        BatchTensor{reg(Role::matrix_c),reg(Role::stride_c_batch),4}};
    const auto batch_scratch=reg(Role::routing_batch_scratch);
    const auto batch=reg(Role::batch);
    if (batched) {
        body.emit("s_cmp_eq_u32",{decoded_argument_form,std::int64_t(3)});
        body.emit("s_cbranch_scc0",{std::string("batch_strided")});
        body.emit("s_cmp_eq_u32",{reg(Role::size_k),std::int64_t(0)});
        body.emit("s_cbranch_scc1",{std::string("batch_inputs_done")});
        body.append(pointer_array_base(reg(Role::matrix_a),reg(Role::batch_offset_a),batch,batch_scratch));
        body.append(pointer_array_base(reg(Role::matrix_b),reg(Role::batch_offset_b),batch,batch_scratch));
        body.label("batch_inputs_done");
        body.append(pointer_array_base(reg(Role::matrix_c),reg(Role::batch_offset_c),batch,batch_scratch));
        body.append(pointer_array_base(reg(Role::matrix_d),reg(Role::batch_offset_d),batch,batch_scratch));
        body.emit("s_branch",{std::string("batch_bases_done")});
        body.label("batch_strided");
    }
    body.append(strided_batch_bases(bases,batch,batch_scratch));
    if (batched) body.label("batch_bases_done");
    body.append(tile_coordinates(compute,reg(Role::workgroup_x),reg(Role::workgroup_y)));
    body.append(reduction(tile,compute,"compute_probe"));
    body.append(output_tile(inputs,output,"output_probe"));
    body.label("probe_end");
    body.emit("s_endpgm");
    const auto usage=resources(body,accumulators.first,accumulators.width);
    return {batched?"native_mfma_batched_probe_not_k0":"native_mfma_normal_probe_not_k0",std::move(body),usage};
}
}
