// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once
#include "kernel.hpp"
namespace tensilelite::codegen {
struct mfma_tile {
    register_operand reduction;
    register_operand m;
    register_operand n;
    register_operand k;
    register_operand address_a;
    register_operand address_b;
    register_operand stride_a_m;
    register_operand stride_b_k;
    register_operand one;
};
struct compute_registers {
    register_operand serial, row, column, lane_k, coordinate_temp, element_k;
    register_operand address, address_scratch, halves, packed_a, packed_b;
    register_operand exec_outer, exec_inner, workgroup_scratch;
    unsigned accumulator_first;
};
inline std::vector<register_operand> compute_clobbers(const compute_registers& r, const mfma_tile& tile) {
    return {r.row, r.column, r.lane_k, r.coordinate_temp, r.element_k, r.address, r.address_scratch,
            r.halves, r.packed_a, r.packed_b, r.exec_outer, r.exec_inner, r.workgroup_scratch, tile.reduction};
}
inline region_effects compute_effects(const compute_registers& r, const mfma_tile& tile) {
    return {compute_clobbers(r, tile), true, true, true, r.accumulator_first, 4, true, false};
}
inline void validate_compute(const mfma_tile& tile, const compute_registers& r) {
    const std::array vector_roles{r.serial, r.row, r.column, r.lane_k, r.coordinate_temp, r.element_k,
                                  r.address, r.address_scratch, r.halves, r.packed_a, r.packed_b};
    const std::array<unsigned, 11> vector_widths{1, 1, 1, 1, 1, 1, 2, 2, 4, 2, 2};
    for(std::size_t i=0;i<vector_roles.size();++i) {
        vector_roles[i].validate();
        if(vector_roles[i].bank!=operand_bank::vector || vector_roles[i].width!=vector_widths[i])
            throw std::invalid_argument("MFMA vector role shape");
    }
    for(const auto reg:{r.exec_outer, r.exec_inner}) {
        reg.validate();
        if(reg.bank!=operand_bank::scalar || reg.width!=2 || reg.first%2)
            throw std::invalid_argument("MFMA saved-exec role shape");
    }
    r.workgroup_scratch.validate();
    if(r.workgroup_scratch.bank!=operand_bank::scalar || r.workgroup_scratch.width!=1)
        throw std::invalid_argument("MFMA workgroup scratch shape");
    for(const auto reg:{tile.reduction, tile.m, tile.n, tile.k, tile.stride_a_m, tile.stride_b_k, tile.one}) {
        reg.validate();
        if(reg.bank!=operand_bank::scalar || reg.width!=1)
            throw std::invalid_argument("MFMA scalar input shape");
    }
    for(const auto reg:{tile.address_a, tile.address_b}) {
        reg.validate();
        if(reg.bank!=operand_bank::scalar || reg.width!=2 || reg.first%2)
            throw std::invalid_argument("MFMA base address shape");
    }
    auto writes=compute_clobbers(r, tile);
    const auto overlaps=[](register_operand a, register_operand b) {
        return a.bank==b.bank && a.first<b.first+b.width && b.first<a.first+a.width;
    };
    for(std::size_t i=0;i<writes.size();++i) {
        writes[i].validate();
        for(std::size_t j=0;j<i;++j)
            if(overlaps(writes[i], writes[j])) throw std::invalid_argument("MFMA clobber roles overlap");
        for(const auto input:{r.serial, tile.m, tile.n, tile.k, tile.address_a, tile.address_b,
                              tile.stride_a_m, tile.stride_b_k, tile.one})
            if(overlaps(writes[i], input)) throw std::invalid_argument("MFMA clobber overlaps input");
    }
    if(r.accumulator_first>prototype_register_bound-4)
        throw std::invalid_argument("prototype MFMA accumulator bound");
}
inline instruction_sequence mfma_input(const mfma_tile& tile, const compute_registers& r, bool side_a, unsigned element) {
    instruction_sequence out;
    out.emit("v_add_u32", {r.element_k, std::int64_t(element), r.lane_k});
    out.emit("v_mov_b32", {r.halves.part(element), std::int64_t(0)});
    out.emit("v_cmp_lt_u32", {std::string("vcc"), side_a?r.row:r.column, side_a?tile.m:tile.n});
    out.emit("s_and_saveexec_b64", {r.exec_outer, std::string("vcc")});
    out.emit("v_cmp_lt_u32", {std::string("vcc"), r.element_k, r.workgroup_scratch});
    out.emit("s_and_saveexec_b64", {r.exec_inner, std::string("vcc")});
    out.emit("v_add_u32", {r.element_k, tile.reduction, r.element_k});
    if(side_a)
        out.append(tensor_address(r.address, tile.address_a, {{r.row, tile.stride_a_m}, {r.element_k, tile.one}}, 2, r.address_scratch));
    else
        out.append(tensor_address(r.address, tile.address_b, {{r.column, tile.one}, {r.element_k, tile.stride_b_k}}, 2, r.address_scratch));
    out.append(flat_load(r.halves.part(element), r.address, 2));
    out.emit("s_mov_b64", {std::string("exec"), r.exec_inner});
    out.emit("s_mov_b64", {std::string("exec"), r.exec_outer});
    return out;
}
inline instruction_sequence pack_half_quad(register_operand destination, register_operand halves) {
    destination.validate(); halves.validate();
    if(destination.bank!=operand_bank::vector || destination.width!=2 || halves.bank!=operand_bank::vector || halves.width!=4 ||
       (destination.first<halves.first+halves.width && halves.first<destination.first+destination.width))
        throw std::invalid_argument("packed MFMA input register shape or overlap");
    instruction_sequence out;
    out.emit("v_lshlrev_b32", {halves.part(1), std::int64_t(16), halves.part(1)});
    out.emit("v_or_b32", {destination.part(0), halves.part(0), halves.part(1)});
    out.emit("v_lshlrev_b32", {halves.part(3), std::int64_t(16), halves.part(3)});
    out.emit("v_or_b32", {destination.part(1), halves.part(2), halves.part(3)});
    return out;
}
inline instruction_sequence reduction(const mfma_tile& tile, const compute_registers& r, std::string_view prefix) {
    validate_compute(tile, r);
    const auto loop=std::string(prefix)+"_loop";
    const auto end=std::string(prefix)+"_end";
    instruction_sequence out;
    for(int i=0;i<4;++i)
        out.emit("v_accvgpr_write_b32", {std::string("acc")+std::to_string(r.accumulator_first+i), std::int64_t(0)});
    out.emit("s_mov_b32", {tile.reduction, std::int64_t(0)});
    out.emit("s_cmp_eq_u32", {tile.k, std::int64_t(0)});
    out.emit("s_cbranch_scc1", {end});
    out.label(loop);
    out.emit("s_sub_u32", {r.workgroup_scratch, tile.k, tile.reduction});
    for(bool side_a:{true, false}) {
        for(unsigned i=0;i<4;++i) out.append(mfma_input(tile, r, side_a, i));
        out.emit("s_waitcnt", {std::string("vmcnt(0) lgkmcnt(0)")});
        out.append(pack_half_quad(side_a?r.packed_a:r.packed_b, r.halves));
    }
    out.emit("s_nop", {std::int64_t(1)});
    const auto accumulator="acc["+std::to_string(r.accumulator_first)+":"+std::to_string(r.accumulator_first+3)+"]";
    out.emit("v_mfma_f32_16x16x16_f16", {accumulator, r.packed_b, r.packed_a, accumulator});
    out.emit("s_cmp_le_u32", {r.workgroup_scratch, std::int64_t(16)});
    out.emit("s_cbranch_scc1", {end});
    out.emit("s_add_u32", {tile.reduction, tile.reduction, std::int64_t(16)});
    out.emit("s_branch", {loop});
    out.label(end);
    return out;
}
inline instruction_sequence tile_coordinates(const compute_registers& r, register_operand workgroup_x, register_operand workgroup_y) {
    instruction_sequence out;
    out.emit("v_and_b32", {r.row, std::int64_t(15), r.serial});
    out.emit("v_lshrrev_b32", {r.coordinate_temp, std::int64_t(6), r.serial});
    out.emit("v_and_b32", {r.coordinate_temp, std::int64_t(1), r.coordinate_temp});
    out.emit("v_lshlrev_b32", {r.coordinate_temp, std::int64_t(4), r.coordinate_temp});
    out.emit("v_add_u32", {r.row, r.coordinate_temp, r.row});
    out.emit("s_lshl_b32", {r.workgroup_scratch, workgroup_x, std::int64_t(5)});
    out.emit("v_add_u32", {r.row, r.workgroup_scratch, r.row});
    out.emit("v_and_b32", {r.column, std::int64_t(15), r.serial});
    out.emit("v_lshrrev_b32", {r.coordinate_temp, std::int64_t(7), r.serial});
    out.emit("v_lshlrev_b32", {r.coordinate_temp, std::int64_t(4), r.coordinate_temp});
    out.emit("v_add_u32", {r.column, r.coordinate_temp, r.column});
    out.emit("s_lshl_b32", {r.workgroup_scratch, workgroup_y, std::int64_t(5)});
    out.emit("v_add_u32", {r.column, r.workgroup_scratch, r.column});
    out.emit("v_and_b32", {r.lane_k, std::int64_t(63), r.serial});
    out.emit("v_lshrrev_b32", {r.lane_k, std::int64_t(4), r.lane_k});
    out.emit("v_lshlrev_b32", {r.lane_k, std::int64_t(2), r.lane_k});
    return out;
}
}
