// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-setup.hpp"
#include "reduction-writer.hpp"

namespace tensilelite::codegen {

struct output_staging_labels { std::string_view fp32, fp16, done; };
struct output_lds_offsets { unsigned bias, scale, base=0; };
inline constexpr output_lds_offsets k0_output_lds{0, 1024};

struct output_staging_inputs {
    register_name serial; // Single VGPR.
    register_name mapped_x, mapped_y, batch, size_m; // Single read-only SGPRs.
    symbolic_integer srd_control;
    output_staging_labels labels;
    std::array<unsigned, 2> tile{32, 32};
    output_lds_offsets lds=k0_output_lds;
    bool workgroup_barrier=true;
};

struct output_staging_registers {
    // Five disjoint VGPRs. The local address can replace its temporary
    // global coordinate. None overlaps the output lanes or serial.
    register_operand bias, scale, bias_address, scale_address, local_address;
    register_operand scratch; // One SGPR. Does not overlap the input, C/D or epilogue SRDs.
};

enum class output_staging_entry { after_workspace_join, optimized };

struct output_staging {
    kernel_assembly instructions;
    output_lds_offsets lds;
};

namespace output_staging_detail {

using reduction_detail::writer;
using reduction_detail::range;
using batch_detail::hex;
using batch_detail::named;
using batch_detail::no_overlap;
using batch_detail::shape;

inline void validate(const output_setup& setup, const output_staging_inputs& in, const output_staging_registers& r) {
    if (!in.tile[0] || !in.tile[1] || !in.lds.scale || in.lds.bias%4 || in.lds.scale%4 || in.lds.base%4)
        throw std::invalid_argument("output staging geometry or LDS alignment");
    const auto& o=setup.lanes;
    const std::array vec_live{o.m, o.n, o.c_row, o.d_row, in.serial.range};
    const std::array vec_write{r.bias, r.scale, r.bias_address, r.scale_address, r.local_address};
    for (auto v:vec_live) shape(v, operand_bank::vector, 1);
    for (auto v:vec_write) shape(v, operand_bank::vector, 1);
    no_overlap(vec_write, vec_live);
    shape(r.scratch, operand_bank::scalar, 1);
    const std::array scalar_live{in.mapped_x.range, in.mapped_y.range, in.batch.range, in.size_m.range};
    for (auto s:scalar_live) shape(s, operand_bank::scalar, 1);
    no_overlap(std::array{r.scratch}, scalar_live);
    for (const auto descriptor:{setup.store_descriptors[0], setup.store_descriptors[1],
             setup.epilogue.scale_srd, setup.epilogue.bias_srd})
        no_overlap(std::array{r.scratch}, std::array{descriptor.range});
    for (auto arg:setup.epilogue.arguments())
        no_overlap(std::array{r.scratch}, std::array{arg.range});
    const std::array labels{in.labels.fp32, in.labels.fp16, in.labels.done};
    for (auto p=labels.begin();p!=labels.end();++p)
        if (p->empty() || std::find(labels.begin(), p, *p)!=p) throw std::invalid_argument("invalid output staging labels");
}

inline void srd(writer& w, register_name descriptor, register_name address, auto extent, symbolic_integer control,
    std::string_view null_comment) {
    const auto base=range(descriptor, 0, 2), ptr=range(address, 0, 2);
    w.op("init SRD base address", "s_mov_b64", base, ptr);
    w.op("Set bits 127_96 in post-loop SRD", "s_mov_b32", named(descriptor, 3), control);
    w.op(std::string(null_comment), "s_cmp_eq_u64", ptr, 0);
    w.op("num_records = (Address == 0) ? 0 : len", "s_cselect_b32", named(descriptor, 2), 0, extent);
    w.blank();
}

inline void stage(writer& w, const output_epilogue_registers& e, const output_staging_inputs& in,
    const output_staging_registers& r, bool half) {
    const auto serial=named(in.serial), b_limit=named(e.bias_srd, 2);
    const auto mask=named(e.scale, 0, 2);
    const auto v=r.local_address, k=r.scratch;
    w.blank();
    w.assembly.sections.emplace_back(reference_banner{"Read vector to LDS"});
    w.op("wgp0 * MT0", "s_mul_i32", k, in.tile[0], named(in.mapped_x));
    w.op("coord 0 = wgp0 * MT0 + thread offset", "v_add_u32", v, k, serial);
    w.op("scaled by BPE", "s_mul_i32", b_limit, hex(half ? 2 : 4), b_limit);
    w.op("Stride * WG", "s_mul_i32", k, named(e.bias_stride), named(in.batch));
    w.op("coord 0 = wgp0 * MT0 + thread offset + Stride * WG", "v_add_u32", r.bias_address, k, v);
    w.op("Global bias address scaled by BPE", "v_lshlrev_b32", r.bias_address, hex(half ? 1 : 2), r.bias_address);
    w.op("Global scaleAlpha address scaled by BPE", "v_lshlrev_b32", r.scale_address, hex(2), v);
    w.op("wgp1 * MT1", "s_mul_i32", k, in.tile[1], named(in.mapped_y));
    w.op("coord 1 = wgp1 * MT1 + thread offset", "v_add_u32", v, k, serial);
    w.memory({0, true}, "Load Bias", half ? "buffer_load_short_d16" : "buffer_load_dword",
        r.bias, r.bias_address, named(e.bias_srd, 0, 4), 0);
    w.memory({0, true}, "Load ScaleAlphaVec", "buffer_load_dword",
        r.scale, r.scale_address, named(e.scale_srd, 0, 4), 0);
    w.op("Local address scaled by BPE", "v_lshlrev_b32", v, hex(2), serial);
    if (in.lds.base) w.op("add lds offset", "v_add_u32", v, in.lds.base, v);
    if (in.workgroup_barrier) w.op("wait for all global loads.", "s_barrier");
    w.op("wait for global load", "s_waitcnt", std::string_view("vmcnt(1)"));
    if (half) {
        w.op("convert to FP32", "v_cvt_f32_f16", r.bias, r.bias);
        std::get<reference_instructions>(w.assembly.sections.back()).styles.back().modifier=reference_source_word::low;
    }
    w.memory({in.lds.bias}, "store bias", "ds_write_b32", v, r.bias);
    w.op(" == 0 ?", "v_cmp_gt_u32", mask, named(e.scale_srd, 2), 0);
    w.op("wait for global load", "s_waitcnt", std::string_view("vmcnt(0)"));
    w.op("1. mul 1 if 0", "v_cndmask_b32", r.scale, std::string_view("1.0"), r.scale, mask);
    w.memory({in.lds.scale}, "store scaleAlpha", "ds_write_b32", v, r.scale);
    w.op("Branch to load bias end", "s_branch", in.labels.done);
}

} // namespace output_staging_detail

inline output_staging emit_output_staging(const output_setup& setup, const output_staging_inputs& in,
    const output_staging_registers& r, output_staging_entry entry) {
    using namespace output_staging_detail;
    validate(setup, in, r);
    const auto& e=setup.epilogue;
    const auto k=r.scratch;
    const auto m=named(in.size_m);
    writer w;
    if (entry==output_staging_entry::after_workspace_join) {
        // The partial output arm ends the kernel after undefining both aliases.
        // Restore their spelling at the shared split-one destination.
        for (auto value:{e.scale, e.scale_srd})
            w.assembly.sections.emplace_back(reference_alias{value.name, value.range});
    } else {
        w.assembly.sections.emplace_back(reference_banner{"Global Write Elements"});
        w.wait("wait for 36 bytes of kern args.");
    }
    srd(w, e.scale_srd, e.scale, m, in.srd_control, "AddressScaleAlphaVec == 0 (null) ?");
    const auto limit=named(e.scale_srd, 2);
    w.op("ScaleAlphaVec scaled by BPE", "s_mul_i32", limit, hex(4), limit);
    w.op("", "s_add_u32", k, named(in.batch), hex(1));
    w.op("stride * (wg+1)", "s_mul_i32", k, named(e.bias_stride), k);
    w.op("bias stride = 0?", "s_cmp_eq_u32", k, 0);
    w.op("", "s_cselect_b32", k, m, k);
    srd(w, e.bias_srd, e.bias, k, in.srd_control, "AddressBias == 0 (null) ?");
    w.label(in.labels.fp32);
    w.op("BiasType != 0", "s_cmpk_lg_u32", named(e.bias_type), 0);
    w.op("Branch if true", "s_cbranch_scc1", in.labels.fp16);
    stage(w, e, in, r, false);
    w.label(in.labels.fp16);
    w.op("BiasType != 4", "s_cmpk_lg_u32", named(e.bias_type), 4);
    w.op("Branch if true", "s_cbranch_scc1", in.labels.done);
    stage(w, e, in, r, true);
    w.label(in.labels.done);
    for (auto value:{e.scale, e.scale_srd})
        w.assembly.sections.emplace_back(reference_alias_undef{value.name});
    return {std::move(w.assembly), in.lds};
}

} // namespace tensilelite::codegen
