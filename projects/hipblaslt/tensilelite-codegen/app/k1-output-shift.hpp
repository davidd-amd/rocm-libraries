// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-output-setup.hpp"

namespace tensilelite::app {

namespace k1_shift_detail {
using namespace codegen;
using codegen::batch_detail::hex;
using codegen::batch_detail::named;
using codegen::reduction_detail::writer;

inline constexpr std::string_view shift_end="label_ShiftVectorComponents1_GLVW0";
inline constexpr auto shift_labels=[] {
    struct label_set { std::string_view remainder, matrix_block, vector; };
    return std::array{
        label_set{"label_ShiftVectorComponents1_GLVW1", "label_ShiftVectorComponents1_GLVW1_BM0", "label_ShiftVectorComponents1_GLVW1_BM0_VW0"},
        label_set{"label_ShiftVectorComponents1_GLVW2", "label_ShiftVectorComponents1_GLVW2_BM0", "label_ShiftVectorComponents1_GLVW2_BM0_VW0"},
        label_set{"label_ShiftVectorComponents1_GLVW3", "label_ShiftVectorComponents1_GLVW3_BM0", "label_ShiftVectorComponents1_GLVW3_BM0_VW0"},
        label_set{"label_ShiftVectorComponents1_GLVW4", "label_ShiftVectorComponents1_GLVW4_BM0", "label_ShiftVectorComponents1_GLVW4_BM0_VW0"},
        label_set{"label_ShiftVectorComponents1_GLVW5", "label_ShiftVectorComponents1_GLVW5_BM0", "label_ShiftVectorComponents1_GLVW5_BM0_VW0"},
        label_set{"label_ShiftVectorComponents1_GLVW6", "label_ShiftVectorComponents1_GLVW6_BM0", "label_ShiftVectorComponents1_GLVW6_BM0_VW0"},
        label_set{"label_ShiftVectorComponents1_GLVW7", "label_ShiftVectorComponents1_GLVW7_BM0", "label_ShiftVectorComponents1_GLVW7_BM0_VW0"}};
}();

inline constexpr std::string_view vcc="vcc";
inline constexpr auto save_exec=make_scalar_register_operand(register_index{12}, register_count{2});

inline void fall_through(writer& w) {
    w.block("no shifting");
    w.branch("s_branch", shift_end);
    w.blank();
}

inline void banner(writer& w, std::string title) {
    w.blank();
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
    title.resize(38, ' ');
    w.comment(std::move(title));
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
}

inline void compute_remainder(writer& w) {
    const auto serial=named(k1_setup_detail::serial);
    const auto& c=grouped_gfx950;
    const auto tile=c.tile[1], matrix=c.mfma.n, wave_group=c.wave_group[1], width=c.global_read_width[1];
    const auto n=named(register_name{"sgprSizesFree", make_scalar_register_operand(register_index{24}, register_count{3})}, 1, 1, true);
    const auto extent=make_vector_register_operand(register_index{3}), block=make_vector_register_operand(register_index{4}), wave=make_vector_register_operand(register_index{5}), global_block=make_vector_register_operand(register_index{6}), thread=make_vector_register_operand(register_index{7});
    w.block("shift vector components d1");
    w.op("", "v_mov_b32", extent, named(k1_setup_detail::wg_n));
    w.op("wg*MT", "v_mul_i32_i24", extent, hex(-std::int64_t(tile)), extent);
    w.op("wgMT = Size - wg*MT", "v_add_co_u32", extent, vcc, n, extent);
    w.op("MT", "v_mov_b32", block, hex(tile));
    w.op("wgMT < MT", "v_cmp_lt_u32", save_exec, extent, block);
    w.op("wgMT = (wgMT < MT) ? wgMT : MT", "v_cndmask_b32", extent, block, extent, save_exec);
    w.op("5 = Serial / 64", "v_lshrrev_b32", wave, std::countr_zero(c.wavefront), serial);
    w.op("v5 = v5 % 1", "v_and_b32", wave, wave_group-1, wave);
    w.op("6 = 3 / 16", "v_lshrrev_b32", global_block, std::countr_zero(matrix), extent);
    w.op("v6 = v6 % 1", "v_and_b32", global_block, wave_group-1, global_block);
    w.op("wave_id == block_belong_to_wave?", "v_cmp_eq_u32", save_exec, global_block, wave);
    w.op("wgMT = (wgMT < MT) ? wgMT : MT", "v_cndmask_b32", extent, block, extent, save_exec);

    w.block("mbReg: which mb block need to shift, mb(matrixInstCoal(16) * VectorWidth(1))");
    w.op("4 = 3 / 16", "v_lshrrev_b32", block, std::countr_zero(matrix), extent);
    w.op("v6 = v5 * 1", "v_lshlrev_b32", global_block, 0, wave);
    w.op("", "v_sub_u32", block, block, global_block);

    w.block("gbReg: glvw block id");
    w.op("6 = 3 / 8", "v_lshrrev_b32", global_block, std::countr_zero(width), extent);
    w.block("tgbReg: glvw block id");
    w.op("7 = Serial / 1", "v_lshrrev_b32", thread, 0, serial);
    w.op("v7 = v7 % 16", "v_and_b32", thread, matrix-1, thread);
    w.assembly.sections.emplace_back(reference_comment{"v7 = v7 * 1 (multiplier is 1, do nothing)", reference_comment_style::line, 51});
    w.op("7 = 7 / 8", "v_lshrrev_b32", thread, std::countr_zero(width), thread);
    w.op("v5 = v5 * 2", "v_lshlrev_b32", wave, std::countr_zero(matrix/width), wave);
    w.op("tgbReg = (tid_coal * continOut) / GLVW", "v_add_co_u32", thread, vcc, wave, thread);
    w.op("", "v_sub_u32", global_block, global_block, thread);

    w.block("vwReg: glvw in which vw block?");
    w.op("permute register between threads", "v_and_b32", wave, 0, extent);
    w.op("permute register between threads", "v_lshrrev_b32", wave, std::countr_zero(width), wave);
    w.block("rReg : reminder of M_size % GlobalReadVectorWidth");
    w.op("v7 = v3 % 8", "v_and_b32", thread, width-1, extent);
    for (unsigned i=0;i<shift_labels.size();++i) {
        const auto r=i+1;
        w.op("wgMT%VW == "+std::to_string(r), "v_cmp_eq_u32", vcc, thread, hex(r));
        w.op("branch to shift d1 r="+std::to_string(r), "s_cbranch_vccnz", shift_labels[i].remainder);
    }
    fall_through(w);
}

inline void emit_dispatch_tables(writer& w) {
    for (unsigned i=0;i<shift_labels.size();++i) {
        const auto r=std::to_string(i+1);
        banner(w, "shift d1 r="+r);
        w.label(shift_labels[i].remainder);
        w.op("", "v_cmp_eq_u32", vcc, make_vector_register_operand(register_index{4}), hex(0));
        w.block("branch to shift d1 r"+r+" mb0");
        w.branch("s_cbranch_vccnz", shift_labels[i].matrix_block);
    }
    for (unsigned i=0;i<shift_labels.size();++i) {
        const auto r=std::to_string(i+1);
        banner(w, "shift d1 r="+r+" mb=0");
        w.label(shift_labels[i].matrix_block, "r"+r+" mb0");
        w.op("", "v_cmp_eq_u32", vcc, make_vector_register_operand(register_index{5}), hex(0));
        w.block("branch to shift d1 r"+r+" mb0 vw0");
        w.branch("s_cbranch_vccnz", shift_labels[i].vector);
    }
}

inline void emit_permutations(writer& w, accumulator_range range) {
    const auto serial=named(k1_setup_detail::serial);
    const auto width=grouped_gfx950.global_read_width[1];
    const auto partner_byte_address=make_vector_register_operand(register_index{0}), temporary=make_vector_register_operand(register_index{7});
    for (unsigned i=0;i<shift_labels.size();++i) {
        const auto r=std::to_string(i+1);
        banner(w, "shift d1 r="+r+" mb=0 vw0");
        w.label(shift_labels[i].vector, "r"+r+" mb0 vw0");
        w.op("", "s_mov_b32", save_exec.part(0), 0);
        w.op("is thread in edge glvw region", "v_cmpx_eq_u32", save_exec, make_vector_register_operand(register_index{6}), save_exec.part(0));
        w.op("permute register between threads", "v_and_b32", partner_byte_address, grouped_gfx950.wavefront-1, serial);
        w.op("permute register between threads", "v_lshlrev_b32", partner_byte_address, 2, partner_byte_address);
        for (unsigned j=0;j<range.width;++j) {
            const auto acc="acc"+std::to_string(range.first+j);
            w.op("glvw "+r+" mb 0 tt1 "+std::to_string(j)+" r 0", "v_accvgpr_read_b32", temporary, std::string_view(acc));
            w.op("v_accvgpr read vgpr after write vgpr: 2 wait states", "s_nop", 1);
            w.memory({4*(width-i-1)}, "permute edge values", "ds_bpermute_b32", temporary, partner_byte_address, temporary);
            w.op("(Wait all)", "s_waitcnt", 0);
            w.op("", "v_accvgpr_write_b32", std::string_view(acc), temporary);
        }
        w.op("to restore all threads active", "s_mov_b64", save_exec, std::string_view("0xFFFFFFFFFFFFFFFF"));
        w.op("all threads active", "s_or_saveexec_b64", vcc, save_exec);
        fall_through(w);
    }
}
} // namespace k1_shift_detail

inline codegen::kernel_assembly emit_k1_output_shift(codegen::accumulator_range accumulators) {
    if (accumulators.width!=4 || accumulators.first%4 || accumulators.first>codegen::prototype_register_bound-4)
        throw std::invalid_argument("K1 shifted output accumulators");
    k1_shift_detail::writer w;
    k1_shift_detail::compute_remainder(w);
    // The first banner uses the blank already emitted by fall_through.
    w.assembly.sections.pop_back();
    k1_shift_detail::emit_dispatch_tables(w);
    k1_shift_detail::emit_permutations(w, accumulators);
    return std::move(w.assembly);
}
} // namespace tensilelite::app
