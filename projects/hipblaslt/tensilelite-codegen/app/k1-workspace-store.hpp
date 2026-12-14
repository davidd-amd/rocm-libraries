// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-output-setup.hpp"

namespace tensilelite::app {

namespace k1_workspace_detail {
using namespace codegen;
using namespace codegen::k1_output_detail;

inline constexpr k1_output_labels labels{
    "label_GW_B0_MB", "label_GW_B0_FD0_MB", "label_GW_B0_FD0_VW4_MB_Then", "label_GW_B0_FD0_VW4_MB_Else",
    "label_GW_B0_FD0_VW4_MB_NonEdge", "label_GW_B0_FD0_VW4_MB_NonEdgeEnd",
    "label_GW_B0_FD0_VW1_MB_Else", "label_GW_B0_FD0_VW1_MB_Then", {}};
inline constexpr std::string_view workspace_end="label_GW_End_1", split_one="label_GSU_5", kernel_end="label_KernelEnd";

inline void long_branch(writer& w, register_operand pc, register_operand delta, std::string_view target) {
    const auto lo=pc.part(0), hi=pc.part(1);
    w.op("addr of next instr", "s_getpc_b64", pc);
    w.op("target branch offset", "s_add_i32", delta, target, 4);
    w.op("add target branch offset", "s_add_u32", lo, lo, delta);
    w.op("add high and carry", "s_addc_u32", hi, hi, 0);
    w.op("branch to "+std::string(target), "s_setpc_b64", pc);
}

inline void batch(writer& w, const k1_output_parameters& in, remap_path path) {
    const bool edge=path!=remap_path::normal, scalar=path==remap_path::unaligned_edge;
    w.block((edge ? std::string("edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2") :
        std::string("edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0"))
        +" perElementMaskS=0 elementsPerBatch="+(scalar ? "4":"1"));
    batch_heading(w, edge, false, scalar);
    if (edge) w.op("", "v_mov_b32", make_vector_register_operand(register_index{16}), in.buffer_oob);
    for (unsigned i=0;i<(scalar ? 4u : 1u);++i) {
        coordinate(w, i);
        const auto m=i ? make_vector_register_operand(register_index{14}) : in.lanes.m;
        if (i) w.op("coord0.1: coord0 += d0*sg0*VW + vc0", "v_add_co_u32", m, std::string_view("vcc"), in.lanes.m, i);
        matrix_offset(w, scalar ? make_vector_register_operand(register_index{20+i}) : make_vector_register_operand(register_index{9}), in.lanes.d_row, m, edge);
    }
    const std::array values=scalar ? std::array{make_vector_register_operand(register_index{9}), make_vector_register_operand(register_index{17}), make_vector_register_operand(register_index{18}), make_vector_register_operand(register_index{19})} : std::array{make_vector_register_operand(register_index{20}), make_vector_register_operand(register_index{21}), make_vector_register_operand(register_index{22}), make_vector_register_operand(register_index{23})};
    for (unsigned i=0;i<values.size();++i) acc_copy(w, in, values[i], i);
    w.block(scalar ? "rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 0, 1), (0, 0, 0, 2), (0, 0, 0, 3)]"
                   : "rC *= alpha batchElements=[(0, 0, 0, 0)]");
    w.block("apply mask, calc new C and issue writes");
    if (scalar) {
        for (unsigned i=0;i<values.size();++i)
            w.memory({i*4}, "storeRemap lw", "ds_write_b32", in.remap.lds_write, values[i]);
    } else w.memory({0}, "storeRemap lw", "ds_write_b128", in.remap.lds_write, make_vector_register_operand(register_index{values[0].first}, register_count{4}));
    auto remap=in.remap;
    remap.normal_address=make_vector_register_operand(register_index{18});
    remap_store(w, remap, edge);
    w.op("jump to end", "s_branch", workspace_end);
}

} // namespace k1_workspace_detail

inline codegen::kernel_assembly emit_k1_workspace_store(codegen::register_name d_descriptor,
    codegen::register_name gsu, codegen::accumulator_range accumulators) {
    using namespace k1_workspace_detail;
    if (d_descriptor.range.bank!=operand_bank::scalar || d_descriptor.range.first!=16 || d_descriptor.range.width!=4
        || gsu.range.bank!=operand_bank::scalar || gsu.range.first!=46 || gsu.range.width!=1)
        throw std::invalid_argument("K1 workspace register bindings");
    if (accumulators.width!=4 || accumulators.first%4 || accumulators.first>prototype_register_bound-4)
        throw std::invalid_argument("K1 workspace accumulators");
    auto in=k1_output_inputs(k1_setup_detail::k1_lanes, {}, accumulators);
    in.remap.srd_d=d_descriptor;
    writer w;
    w.assembly.sections.emplace_back(reference_banner{"Global Write Elements"});
    w.wait("wait for 36 bytes of kern args.");
    w.op("Restore GSU", "s_and_b32", make_scalar_register_operand(register_index{8}), named(gsu), hex(0xfff));
    w.op("GSU == 1 ?", "s_cmp_eq_u32", make_scalar_register_operand(register_index{8}), 1);
    w.op("Only branch on scc1", "s_cbranch_scc0", std::string_view("label_NoBranch_8"));
    w.assembly.sections.emplace_back(reference_comment{"long branch if GSU == 1", reference_comment_style::line});
    long_branch(w, make_scalar_register_operand(register_index{58}, register_count{2}), make_scalar_register_operand(register_index{60}), split_one);
    w.label("label_NoBranch_8");
    for (auto name:{"sgprAddressScaleAlphaVec", "sgprSrdScaleAlphaVec"})
        w.assembly.sections.emplace_back(reference_alias_undef{name});
    w.label(labels.entry);
    w.label(labels.factor_zero);
    edge_dispatch(w, in, k1_output_registers, labels);
    w.label(labels.normal);
    batch(w, in, remap_path::normal);
    w.label(labels.normal_end);
    w.label(labels.aligned);
    batch(w, in, remap_path::aligned_edge);
    w.label(labels.unaligned);
    w.label(labels.unaligned_else);
    w.label(labels.unaligned_then);
    batch(w, in, remap_path::unaligned_edge);
    w.label(workspace_end);
    long_branch(w, make_scalar_register_operand(register_index{28}, register_count{2}), make_scalar_register_operand(register_index{30}), kernel_end);
    w.label(split_one);
    return std::move(w.assembly);
}

} // namespace tensilelite::app
