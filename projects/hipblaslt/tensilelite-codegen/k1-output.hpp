// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-activation.hpp"
#include "output-staging.hpp"

namespace tensilelite::codegen {

struct store_remap {
    register_operand lds_write, lds_read, global_m, global_n, local_n;
    unsigned rows_per_load, lds_row_stride;
    register_name stride_d, srd_d, m, n;
    register_operand read_values, normal_address, edge_m, edge_n, edge_address, mask_m, mask_mn;
};

enum class remap_path { normal, aligned_edge, unaligned_edge };

struct k1_output_parameters {
    output_lanes lanes;
    register_name mapped_x, mapped_y, tiles_x, tiles_y;
    register_name srd_c, alpha, beta, activation_type, activation_alpha, activation_beta;
    register_name values;
    accumulator_range accumulators;
    output_lds_offsets lds;
    std::array<unsigned, 2> tile;
    store_remap remap;
    symbolic_integer buffer_oob;
};

struct k1_vector_epilogue {
    register_operand values, bias, scale, old_c, offset_c, offset_d, offset_lds, tile_scratch;
};

struct k1_scalar_element {
    register_operand value, bias, scale, old_c, offset, offset_lds;
};

struct k1_output_register_bindings {
    k1_vector_epilogue normal, aligned, beta_normal, beta_aligned;
    std::array<k1_scalar_element, 4> unaligned, beta_unaligned;
    register_operand activation_tmp, oob, tile_dispatch, mask_c;
};

struct k1_output_labels {
    std::string_view entry, factor_zero, aligned, unaligned, normal, normal_end, unaligned_else, unaligned_then;
    std::array<std::string_view, 3> activation_suffixes;
};
struct k1_optimized_output_label_set {
    std::array<std::string_view, 3> entries;
    std::string_view activation_suffix, end;
};

namespace k1_output_detail {
using reduction_detail::writer;
using reduction_detail::hex;
using reduction_detail::named;
using reduction_detail::range;

inline void remap_store(writer& w, const store_remap& r, bool edge) {
    w.block("Handle local read and global write");
    w.wait("wait for LDS write");
    w.blank();
    const auto second_offset=r.rows_per_load*r.lds_row_stride*4;
    for (unsigned pair=0;pair<2;++pair)
        w.memory({pair*second_offset}, "storeRemap lr", "ds_read_b64", make_vector_register_operand(register_index{r.read_values.first+pair*2}, register_count{2}), r.lds_read);
    w.blank();
    const auto srd=named(r.srd_d, 0, 4);
    for (unsigned pair=0;pair<2;++pair) {
        const auto wait=pair ? std::string_view("lgkmcnt(0)") : std::string_view("lgkmcnt(1)");
        const auto row=pair*r.rows_per_load;
        if (edge) {
            w.op("wait for LDS read", "s_waitcnt", wait);
            for (unsigned element=0;element<2;++element) {
                w.op("coord1 += nColPerLoad", "v_add_u32", r.edge_n, r.global_n, row);
                w.op("coord0 += element index of load vector", "v_add_u32", r.edge_m, r.global_m, element);
                w.op("offset coord1 += nColPerLoad", "v_add_u32", r.edge_address, r.local_n, row);
                w.op("coord0 < size0", "v_cmp_lt_u32", r.mask_m, r.edge_m, named(r.m));
                w.op("coord1 < size1", "v_cmp_lt_u32", r.mask_mn, r.edge_n, named(r.n));
                w.op("in0 && in1", "s_and_b64", r.mask_mn, r.mask_m, r.mask_mn);
                w.op("coord1 element offset =  coord1 * StrideD", "v_mul_lo_u32", r.edge_address, r.edge_address, named(r.stride_d));
                w.op("scale to BPE", "v_add_lshl_u32", r.edge_address, r.edge_address, r.edge_m, hex(2));
                w.op("clip if OOB. offset", "v_cndmask_b32", r.edge_address, -1, r.edge_address, r.mask_mn);
                w.memory({0, true}, "store D StoreRemapVectorWidth", "buffer_store_dword",
                    r.read_values.part(2*pair+element), r.edge_address, srd, 0);
            }
        } else {
            const auto addr=r.normal_address;
            if (pair) w.op("coord1 += nColPerLoad", "v_add_u32", addr, r.local_n, row);
            else w.op("coord1", "v_mov_b32", addr, r.local_n);
            w.op("coord1 offset =  coord1 * StrideD", "v_mul_lo_u32", addr, addr, named(r.stride_d));
            w.op("global write D address", "v_add_lshl_u32", addr, addr, r.global_m, hex(2));
            w.op("wait for LDS read", "s_waitcnt", wait);
            w.memory({0, true}, "store D StoreRemapVectorWidth", "buffer_store_dwordx2",
                make_vector_register_operand(register_index{r.read_values.first+2*pair}, register_count{2}), addr, srd, 0);
        }
    }
    w.blank();
    w.op("1 wait state required when next inst writes vgprs held by previous dwordx4 store inst", "s_nop", 0);
}

inline void batch_heading(writer& w, bool edge, bool beta, bool scalar) {
    w.comment(std::string("optSingleColVgpr=")+(edge ? "0" : "1")+" optSharedColVgpr=0 optSGPRUsage=BufferLoad_"+
        (edge ? "Edge_Mask" : "Mask")+" optSrdIncForRow=1 factorDim=0");
    w.blank();
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
    w.comment(std::string("Global Write ")+(beta ? "Beta " : "")+(edge ? "Edge " : "")+"Batch #0 (d1,d0,vc1,vc0) =");
    auto fields=scalar ? std::string("   (0,0,0,0:vw1); (0,0,0,1:vw1); (0,0,0,2:vw1); (0,0,0,3:vw1)")
                       : std::string("   (0,0,0,0:vw4)");
    if (!scalar) fields.resize(38, ' ');
    w.comment(std::move(fields));
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
    w.block("calc coords, apply mask, and issue loads (if necessary)");
}
inline void coordinate(writer& w, unsigned element) {
    w.comment("(d1,vc1,d0,vc0)=(0,0,0,"+std::to_string(element)+")");
}
inline auto value(const k1_output_parameters& in, register_operand v) {
    return named(in.values, v.first-in.values.range.first, 1, true);
}
inline auto pair(const k1_output_parameters& in, register_operand v, unsigned i=0) {
    return range(in.values, v.first-in.values.range.first+i, 2);
}
inline void acc_copy(writer& w, const k1_output_parameters& in, register_operand target, unsigned i) {
    w.op("copy acc to vreg["+std::to_string(i)+"]", "v_accvgpr_read_b32", value(in, target),
        std::string_view("acc"+std::to_string(in.accumulators.first+i)));
}
inline void packed_alpha(writer& w, const k1_output_parameters& in, register_operand values) {
    const auto dst=pair(in, values);
    w.op("*= alpha (pk)", "v_pk_mul_f32", dst, named(in.alpha, 0, 2), dst);
    auto& styles=std::get<reference_instructions>(w.assembly.sections.back()).styles;
    styles.back().modifier=reference_packed_high_select{{false, true, true}};
}
inline void lds_reads(writer& w, const k1_output_parameters& in, register_operand m, register_operand scratch, register_operand addr, register_operand bias, register_operand scale, bool first) {
    w.op("wgp0 * MT0", "s_mul_i32", scratch, in.tile[0], named(in.mapped_x));
    w.op("", "v_sub_u32", addr, m, scratch);
    w.op("Bias address scaled by BPE", "v_lshlrev_b32", addr, hex(2), addr);
    w.op("add lds offset", "v_add_u32", addr, in.lds.base, addr);
    if (first) {
        w.wait("Wait for LDS write");
        w.op("LDS write barrier", "s_barrier");
    }
    const auto op=bias.width==4 ? "ds_read_b128" : "ds_read_b32";
    w.memory({in.lds.bias}, "load Bias", op, bias, addr);
    w.memory({in.lds.scale}, "load scaleAlpha", op, scale, addr);
}
inline void matrix_offset(writer& w, register_operand addr, register_operand row, register_operand m, bool edge) {
    w.op(edge ? "scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)"
        : "optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)",
        "v_add_lshl_u32", addr, row, m, 2);
}
inline void beta_mask(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r, register_operand m) {
    w.op("coord0 < size0", "v_cmp_lt_u32", in.remap.mask_m, m, named(in.remap.m));
    w.op("coord1 < size1", "v_cmp_lt_u32", r.mask_c, in.lanes.n, named(in.remap.n));
    w.op("in0 && in1", "s_and_b64", r.mask_c, in.remap.mask_m, r.mask_c);
}
inline void clip(writer& w, const k1_output_register_bindings& r, register_operand addr, bool load) {
    w.op(load ? "LDC clip if OOB. offset" : "LDD clip if OOB. offset", "v_cndmask_b32", addr, r.oob, addr, r.mask_c);
}
inline void load_c(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r, register_operand old_c, register_operand addr, register_operand m, bool edge) {
    if (edge) beta_mask(w, in, r, m);
    matrix_offset(w, addr, in.lanes.c_row, m, edge);
    if (edge) clip(w, r, addr, true);
    w.memory({0, true}, "load C", old_c.width==4 ? "buffer_load_dwordx4" : "buffer_load_dword",
        old_c, addr, named(in.srd_c, 0, 4), 0);
}
inline void activation(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r, activation_kind kind, register_operand v) {
    emit_reference_activation(w, kind, value(in, v), r.activation_tmp, in.activation_alpha, in.activation_beta);
}

inline void vector_batch(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r,
    const k1_vector_epilogue& regs, bool edge, bool beta, bool optimized, activation_kind kind) {
    batch_heading(w, edge, beta, false);
    if (edge) w.op("", "v_mov_b32", r.oob, in.buffer_oob);
    coordinate(w, 0);
    const auto m=in.lanes.m;
    if (beta) load_c(w, in, r, regs.old_c, regs.offset_c, m, edge);
    lds_reads(w, in, m, regs.tile_scratch, regs.offset_lds, regs.bias, regs.scale, true);
    matrix_offset(w, regs.offset_d, in.lanes.d_row, m, edge);
    if (beta && edge) clip(w, r, regs.offset_d, false);
    for (unsigned i=0;i<4;++i) acc_copy(w, in, regs.values.part(i), i);
    if (!optimized) {
        w.block("rC *= alpha batchElements=[(0, 0, 0, 0)]");
        for (unsigned i:{0, 2}) packed_alpha(w, in, regs.values.part(i));
    }
    if (edge) {
        if (beta) w.op("wait for Beta, Bias LDS, ScaleAlphaVec", "s_waitcnt", 0);
        else w.wait("wait for Bias LDS, ScaleAlphaVec");
    }
    w.block("apply mask, calc new C and issue writes");
    if (!edge) {
        w.blank();
        const std::string_view wait="dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)";
        if (beta) w.op("vlcnt(0) = 1 - 1 (beta) vscnt(0) "+std::string(wait), "s_waitcnt", 0);
        else w.wait(std::string(wait));
    }
    for (unsigned i:{0, 2}) {
        const auto p=pair(in, regs.values, i);
        w.op("*= ScaleAlphaVecVMulPK("+std::to_string(regs.scale.first)+")("+std::to_string(i)+")", "v_pk_mul_f32",
            p, make_vector_register_operand(register_index{regs.scale.first+i}, register_count{2}), p);
    }
    if (beta) for (unsigned i=0;i<4;++i)
        w.op("finalSum = sum*alpha + C*beta", "v_fmac_f32", value(in, regs.values.part(i)), regs.old_c.part(i), named(in.beta));
    for (unsigned i:{0, 2}) {
        const auto p=pair(in, regs.values, i);
        w.op("C += bias", "v_pk_add_f32", p, make_vector_register_operand(register_index{regs.bias.first+i}, register_count{2}), p);
    }
    for (unsigned i=0;i<4;++i) activation(w, in, r, kind, regs.values.part(i));
    w.memory({0}, "storeRemap lw", "ds_write_b128", in.remap.lds_write, regs.values);
    remap_store(w, in.remap, edge);
}

inline void scalar_batch(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r,
    const std::array<k1_scalar_element, 4>& regs, bool beta, activation_kind kind) {
    batch_heading(w, true, beta, true);
    w.op("", "v_mov_b32", r.oob, in.buffer_oob);
    for (unsigned i=0;i<regs.size();++i) {
        const auto& elem=regs[i];
        coordinate(w, i);
        const auto m=i ? r.activation_tmp : in.lanes.m; // Reused after memory issue.
        if (i) w.op("coord0.1: coord0 += d0*sg0*VW + vc0", "v_add_co_u32", m, std::string_view("vcc"), in.lanes.m, i);
        if (beta) load_c(w, in, r, elem.old_c, elem.offset, m, true);
        lds_reads(w, in, m, in.remap.mask_m.part(0), elem.offset_lds, elem.bias, elem.scale, i==0);
        matrix_offset(w, elem.offset, in.lanes.d_row, m, true);
        if (beta) clip(w, r, elem.offset, false);
    }
    for (unsigned i=0;i<regs.size();++i) acc_copy(w, in, regs[i].value, i);
    w.block("rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 0, 1), (0, 0, 0, 2), (0, 0, 0, 3)]");
    for (unsigned i=0;i<2;++i) {
        const auto v=value(in, regs[i].value);
        w.op("*= alpha", "v_mul_f32", v, named(in.alpha), v);
    }
    packed_alpha(w, in, regs[2].value);
    if (beta) w.op("wait for Beta, Bias LDS, ScaleAlphaVec", "s_waitcnt", 0);
    else w.wait("wait for Bias LDS, ScaleAlphaVec");
    w.block("apply mask, calc new C and issue writes");
    for (unsigned i=0;i<regs.size();++i) {
        const auto& elem=regs[i];
        const auto v=value(in, elem.value);
        w.op("*= ScaleAlphaVecVMul", "v_mul_f32", v, elem.scale, v);
        if (beta) w.op("finalSum = sum*alpha + C*beta", "v_fmac_f32", v, elem.old_c, named(in.beta));
        w.op("C += bias", "v_add_f32", v, elem.bias, v);
        activation(w, in, r, kind, elem.value);
        w.memory({i*4}, "storeRemap lw", "ds_write_b32", in.remap.lds_write, elem.value);
    }
    remap_store(w, in.remap, true);
}

inline void activation_routes(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r,
    std::string_view suffix, remap_path path, bool beta, bool optimized, std::string_view exit) {
    const bool edge=path!=remap_path::normal, scalar=path==remap_path::unaligned_edge;
    w.block((edge ? std::string("edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2") :
        std::string("edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0"))
        +" perElementMaskS=0 elementsPerBatch="+(scalar ? "4":"1"));
    emit_reference_activation_routes(w, in.activation_type, suffix, [&](activation_kind kind) {
        if (scalar) scalar_batch(w, in, r, beta ? r.beta_unaligned:r.unaligned, beta, kind);
        else vector_batch(w, in, r, beta ? (edge ? r.beta_aligned:r.beta_normal) : (edge ? r.aligned:r.normal),
            edge, beta, optimized, kind);
    });
    w.op("jump to end", "s_branch", exit);
}

inline void edge_dispatch(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r, const k1_output_labels& labels) {
    const auto rem=r.tile_dispatch.part(0), last=r.tile_dispatch.part(1);
    const auto check=[&](bool n, register_name size, register_name tiles, register_name group, std::string_view label) {
        const auto width=in.tile[n];
        const auto decimal=std::to_string(width);
        w.block(std::string("Edge/NonEdge store path check (")+(n ? "N (isSize1)" : "M")+
            "): Size % "+decimal+" > 0 -> Edge store; else -> NonEdge store");
        w.op("s"+std::to_string(rem.first)+" = s["+std::string(size.name)+"] % "+decimal,
            "s_and_b32", rem, width-1, named(size));
        w.op("", "s_add_u32", last, hex(-1), named(tiles));
        w.op(n ? "wg1 >= nwg1-1" : "wg0 >= nwg0-1 ?", "s_cmp_ge_u32", named(group), last);
        w.op("set rem", "s_cselect_b32", rem, rem, 0);
        w.op("rem > 0", "s_cmpk_gt_u32", rem, 0);
        w.op("jump if edges required", "s_cbranch_scc1", label);
    };
    check(false, in.remap.m, in.tiles_x, in.mapped_x, labels.unaligned);
    check(true, in.remap.n, in.tiles_y, in.mapped_y, labels.aligned);
}

inline void beta_arms(writer& w, const k1_output_parameters& in, const k1_output_register_bindings& r, const k1_output_labels& labels,
    bool beta, std::string_view end) {
    w.label(labels.entry);
    w.label(labels.factor_zero);
    edge_dispatch(w, in, r, labels);
    w.label(labels.normal);
    activation_routes(w, in, r, labels.activation_suffixes[0], remap_path::normal, beta, false, end);
    w.label(labels.normal_end);
    w.label(labels.aligned);
    activation_routes(w, in, r, labels.activation_suffixes[1], remap_path::aligned_edge, beta, false, end);
    w.label(labels.unaligned);
    w.label(labels.unaligned_else);
    w.label(labels.unaligned_then);
    activation_routes(w, in, r, labels.activation_suffixes[2], remap_path::unaligned_edge, beta, false, end);
}
} // namespace k1_output_detail

struct k1_store_regions { kernel_assembly optimized, beta_zero, beta_active; };

inline k1_store_regions emit_k1_output(const k1_output_parameters& in, const k1_output_register_bindings& regs,
    const k1_optimized_output_label_set& opt, const k1_output_labels& b0, const k1_output_labels& b1, std::string_view end) {
    using namespace k1_output_detail;
    writer optimized, zero, active;
    for (auto label:opt.entries) optimized.label(label);
    activation_routes(optimized, in, regs, opt.activation_suffix, remap_path::normal, false, true, opt.end);
    optimized.label(opt.end);
    optimized.blank();
    optimized.op("Kernel End", "s_endpgm");
    zero.op("Beta == 0", "s_cmpk_eq_u32", named(in.beta), 0);
    zero.op("Branch if Beta is not zero", "s_cbranch_scc0", b1.entry);
    zero.blank();
    beta_arms(zero, in, regs, b0, false, end);
    beta_arms(active, in, regs, b1, true, end);
    active.label(end);
    return {std::move(optimized.assembly), std::move(zero.assembly), std::move(active.assembly)};
}
} // namespace tensilelite::codegen
