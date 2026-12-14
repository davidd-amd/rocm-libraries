// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-activation.hpp"
#include "output-lanes.hpp"
#include "reduction-writer.hpp"
#include "register-allocation.hpp"

#include <bit>

namespace tensilelite::codegen {

struct output_variant_inputs {
    output_lanes lanes;
    accumulator_range accumulators;
    std::array<register_name, 2> descriptors; // C, D buffer descriptors.
    register_name m, n, tiles_x, tiles_y, mapped_x, mapped_y, stride_c_n, stride_d_n;
    register_name alpha_pair, beta; // Packed alpha repeats the low word. High word aliases beta.
    register_name activation_type, activation_alpha, activation_beta;
    symbolic_integer buffer_oob;
    unsigned bias_lds, scale_lds; // The two staged FP32 planes.
    std::array<unsigned, 2> tile{32, 32};
    reference_memory_cache d_store_cache=reference_memory_cache::none;
    activation_transcendental_wait transcendental_wait=activation_transcendental_wait::required;
};

struct output_route_labels {
    std::string_view entry, factor_zero, normal, normal_end, edge_m, edge_n, output_end;
    std::string_view normal_activation_suffix, edge_activation_suffix;
};

struct output_variant_path_registers {
    register_operand values; // Two consecutive VGPR copies of accumulator values.
    register_operand bias, scale;
    std::array<register_operand, 2> lds_offsets, d_offsets; // Nonedge uses only the first slot in each array.
};

struct output_variant_registers {
    register_name value_alias; // Symbolic parent for the two copies.
    register_operand tile_dispatch, mask_m, mask_mn; // Distinct even SGPR pairs.
    register_operand row_scratch; // Nonedge row advance and local M.
    register_operand oob, activation_tmp; // Single VGPRs.
    output_variant_path_registers normal, edge;
};

struct output_beta_reads {
    register_operand normal_offset; // One shared C offset; the C descriptor advances by row.
    std::array<register_operand, 2> normal_values, edge_values; // C values for the two batch elements.
    // Edge clips each C offset in the VGPR that will subsequently hold its D offset.
};

namespace output_variant_detail {

using reduction_detail::writer;
using reduction_detail::styled_operand;
using reduction_detail::named;
using reduction_detail::hex;
using reduction_detail::range;
using batch_detail::shape;
using batch_detail::no_overlap;

inline void label_contract(const output_route_labels& primary,
    std::optional<std::string_view> external_entry=std::nullopt, const output_route_labels* joined=nullptr) {
    if (joined && primary.output_end!=joined->output_end)
        throw std::invalid_argument("ordinary output routes require one shared exit");

    std::vector<std::string> labels;
    const auto add=[&](std::string_view label) {
        if (label.empty() || std::find(labels.begin(), labels.end(), label)!=labels.end())
            throw std::invalid_argument("output variant labels must be unique");
        labels.emplace_back(label);
    };
    const auto add_route=[&](const output_route_labels& route) {
        for (auto label:{route.entry, route.factor_zero, route.normal, route.normal_end, route.edge_m, route.edge_n})
            add(label);
        for (auto suffix:{route.normal_activation_suffix, route.edge_activation_suffix}) {
            add(reference_activation_label("End", suffix));
            for (const auto& spec:activation_specs) add(reference_activation_label(spec.label, suffix));
        }
    };

    add(primary.output_end);
    add_route(primary);
    if (external_entry) add(*external_entry);
    if (joined) add_route(*joined);
}

inline void validate(const output_variant_inputs& in, const output_variant_registers& r) {
    for (const auto word:{in.m, in.n, in.tiles_x, in.tiles_y, in.mapped_x, in.mapped_y,
          in.stride_c_n, in.stride_d_n, in.beta, in.activation_type, in.activation_alpha, in.activation_beta})
        shape(word.range, operand_bank::scalar, 1);
    shape(in.alpha_pair.range, operand_bank::scalar, 2, 2);
    if (in.alpha_pair.range.first+1!=in.beta.range.first)
        throw std::invalid_argument("K0 output requires adjacent alpha and beta");
    for (auto desc:in.descriptors) shape(desc.range, operand_bank::scalar, 4, 4);
    if (in.accumulators.width!=4 || in.accumulators.first%4 || in.accumulators.first>prototype_register_bound-4)
        throw std::invalid_argument("K0 output accumulator range");
    for (auto pair:{r.tile_dispatch, r.mask_m, r.mask_mn}) shape(pair, operand_bank::scalar, 2, 2);
    shape(r.row_scratch, operand_bank::scalar, 1);
    no_overlap(std::array{r.tile_dispatch, r.mask_m, r.mask_mn, r.row_scratch}, std::array{
        in.descriptors[0].range, in.descriptors[1].range, in.m.range, in.n.range, in.tiles_x.range, in.tiles_y.range,
        in.mapped_x.range, in.mapped_y.range, in.stride_c_n.range, in.stride_d_n.range, in.alpha_pair.range,
        in.activation_type.range, in.activation_alpha.range, in.activation_beta.range});

    const std::array lane{in.lanes.m, in.lanes.n, in.lanes.c_row, in.lanes.d_row};
    for (const auto vgpr:lane) shape(vgpr, operand_bank::vector, 1);
    no_overlap(lane, std::array<register_operand, 0>{});
    shape(r.oob, operand_bank::vector, 1);
    shape(r.activation_tmp, operand_bank::vector, 1);
    r.value_alias.range.validate();
    for (const auto& path:{r.normal, r.edge}) {
        for (auto vgpr:{path.bias, path.scale, path.lds_offsets[0], path.d_offsets[0]})
            shape(vgpr, operand_bank::vector, 1);
        shape(path.values, operand_bank::vector, 2);
        if (r.value_alias.range.bank!=operand_bank::vector || r.value_alias.range.first>path.values.first ||
            r.value_alias.range.first+r.value_alias.range.width<path.values.first+path.values.width)
            throw std::invalid_argument("output value range does not match its reference alias");
    }
    shape(r.edge.lds_offsets[1], operand_bank::vector, 1);
    shape(r.edge.d_offsets[1], operand_bank::vector, 1);
    no_overlap(std::array{r.normal.values, r.normal.bias, r.normal.scale, r.normal.lds_offsets[0],
        r.normal.d_offsets[0], r.activation_tmp}, lane);
    no_overlap(std::array{r.edge.values, r.edge.bias, r.edge.scale, r.edge.lds_offsets[0],
        r.edge.lds_offsets[1], r.edge.d_offsets[0], r.edge.d_offsets[1], r.oob, r.activation_tmp}, lane);
    if (!std::has_single_bit(in.tile[0]) || !std::has_single_bit(in.tile[1]))
        throw std::invalid_argument("output edge checks require power-of-two tiles");
    if (in.bias_lds!=0 || in.scale_lds%4 || in.scale_lds/4<in.tile[0] ||
        in.buffer_oob.value!=0xfffff000 || in.buffer_oob.name.empty())
        throw std::invalid_argument("K0 output LDS placement or buffer OOB binding");
}

inline void validate_reads(const output_variant_inputs& in, const output_variant_registers& r, const output_beta_reads& c) {
    for (auto vgpr:{c.normal_offset, c.normal_values[0], c.normal_values[1], c.edge_values[0], c.edge_values[1]})
        shape(vgpr, operand_bank::vector, 1);
    const std::array lane{in.lanes.m, in.lanes.n, in.lanes.c_row, in.lanes.d_row};
    no_overlap(std::array{c.normal_offset, c.normal_values[0], c.normal_values[1]}, lane);
    no_overlap(c.edge_values, lane);
    no_overlap(std::array{c.normal_offset, c.normal_values[0], c.normal_values[1]}, std::array{
        r.normal.values, r.normal.bias, r.normal.scale, r.normal.lds_offsets[0], r.normal.d_offsets[0], r.activation_tmp});
    no_overlap(c.edge_values, std::array{r.edge.values, r.edge.bias, r.edge.scale, r.edge.lds_offsets[0],
        r.edge.lds_offsets[1], r.edge.d_offsets[0], r.edge.d_offsets[1], r.oob, r.activation_tmp});
    no_overlap(std::array{in.descriptors[0].range, in.descriptors[1].range}, std::array<register_operand, 0>{});
}

inline styled_operand copy_name(const output_variant_registers& r, register_operand value) {
    return named(r.value_alias, value.first-r.value_alias.range.first, 1, true);
}

inline void edge_dispatch(writer& w, const output_variant_inputs& in, const output_route_labels& l, register_operand pair) {
    const auto rem=pair.part(0), last=pair.part(1);
    const auto check=[&](std::string_view axis, register_name size, register_name tiles, register_name group,
        std::string_view edge, unsigned n) {
        const auto tile=std::to_string(in.tile[n]);
        w.block("Edge/NonEdge store path check ("+std::string(axis)+
            "): Size % "+tile+" > 0 -> Edge store; else -> NonEdge store");
        w.op("s"+std::to_string(rem.first)+" = s["+std::string(size.name)+"] % "+tile,
            "s_and_b32", rem, in.tile[n]-1, named(size));
        w.op("", "s_add_u32", last, hex(-1), named(tiles));
        w.op(n==0 ? "wg0 >= nwg0-1 ?" : "wg1 >= nwg1-1", "s_cmp_ge_u32", named(group), last);
        w.op("set rem", "s_cselect_b32", rem, rem, 0);
        w.op("rem > 0", "s_cmpk_gt_u32", rem, 0);
        w.op("jump if edges required", "s_cbranch_scc1", edge);
    };
    check("M", in.m, in.tiles_x, in.mapped_x, l.edge_m, 0);
    check("N (isSize1)", in.n, in.tiles_y, in.mapped_y, l.edge_n, 1);
}

inline void batch_heading(writer& w, bool edge, unsigned batch, bool beta_active=false) {
    const auto use=edge ? "Edge_Mask" : "Mask";
    const auto shared=edge ? "0" : "1";
    w.comment("optSingleColVgpr="+std::string(shared)+" optSharedColVgpr=0 optSGPRUsage=BufferLoad_"+
        use+" optSrdIncForRow="+shared+" factorDim=0");
    w.blank();
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
    w.comment(std::string("Global Write ")+(beta_active ? "Beta " : "")+(edge ? "Edge " : "")+
        "Batch #"+std::to_string(batch)+" (d1,d0,vc1,vc0) =");
    auto line="   (0,0,"+std::to_string(2*batch)+",0:vw1); (0,0,"+std::to_string(2*batch+1)+",0:vw1)";
    line.resize(38, ' ');
    w.comment(std::move(line));
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
    w.block("calc coords, apply mask, and issue loads (if necessary)");
}

inline void coordinate(writer& w, unsigned element) {
    w.comment("(d1,vc1,d0,vc0)=(0,"+std::to_string(element)+",0,0)");
}

inline void edge_mask(writer& w, const output_variant_inputs& in, const output_variant_registers& r, unsigned element) {
    const auto& lane=in.lanes;
    if (element) {
        w.op("coord1.1: coord1Vgpr += d1*sg1*VW + vc1", "v_add_co_u32",
            lane.n, std::string_view("vcc"), lane.n, 1);
        w.block("Fix for UseInitialStridesCD, emitAddressSetupCode");
        w.op("ROWINC- Move cinRowPtr to next row", "v_add_u32", lane.c_row, lane.c_row, named(in.stride_c_n));
        w.op("Move coutRowPtrD to next row", "v_add_u32", lane.d_row, lane.d_row, named(in.stride_d_n));
    }
    w.op("coord0 < size0", "v_cmp_lt_u32", r.mask_m, lane.m, named(in.m));
    w.op("coord1 < size1", "v_cmp_lt_u32", r.mask_mn, lane.n, named(in.n));
    w.op("in0 && in1", "s_and_b64", r.mask_mn, r.mask_m, r.mask_mn);
}

inline void epilogue_address(writer& w, register_operand offset, const output_variant_inputs& in, register_operand scalar) {
    w.op("wgp0 * MT0", "s_mul_i32", scalar, in.tile[0], named(in.mapped_x));
    w.op("", "v_sub_u32", offset, in.lanes.m, scalar);
    w.op("Bias address scaled by BPE", "v_lshlrev_b32", offset, hex(2), offset);
}

inline void epilogue_reads(writer& w, register_operand offset, const output_variant_inputs& in,
    const output_variant_path_registers& path, bool first) {
    if (first) {
        w.wait("Wait for LDS write");
        w.op("LDS write barrier", "s_barrier");
    }
    w.memory({in.bias_lds}, "load Bias", "ds_read_b32", path.bias, offset);
    w.memory({in.scale_lds}, "load scaleAlpha", "ds_read_b32", path.scale, offset);
}

inline void element_offset(writer& w, register_operand offset, register_operand row, const output_variant_inputs& in,
    const output_variant_registers& r, bool edge, bool c_read=false) {
    if (edge) {
        w.op("scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)", "v_add_lshl_u32",
            offset, row, in.lanes.m, 2);
        w.op(c_read ? "LDC clip if OOB. offset" : "LDD clip if OOB. offset", "v_cndmask_b32",
            offset, r.oob, offset, r.mask_mn);
    } else w.op("optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE."
        " BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)", "v_add_lshl_u32", offset, row, in.lanes.m, 2);
}

inline void row_increment(writer& w, register_name srd, register_name stride, register_operand scratch) {
    const auto lo=named(srd, 0, 1, true), hi=named(srd, 1);
    w.op("incToNextRow(1): Scale by BPE", "s_lshl_b32", scratch, named(stride), 2);
    w.op("incToNextRow(1): gra SRD += inc(lower)", "s_add_u32", lo, lo, scratch);
    w.op("incToNextRow(1): gra SRD += inc(upper)", "s_addc_u32", hi, hi, 0);
}

inline void copy_and_scale(writer& w, const output_variant_inputs& in, const output_variant_registers& r,
    const output_variant_path_registers& path, unsigned first, bool edge) {
    for (unsigned i=0;i<2;++i) {
        const auto element=first+i;
        w.op("copy acc to vreg["+std::to_string(element)+"]", "v_accvgpr_read_b32", copy_name(r, path.values.part(i)),
            std::string_view("acc"+std::to_string(in.accumulators.first+element)));
    }
    w.block("rC *= alpha batchElements=[(0, 0, "+std::to_string(first)+", 0), (0, 0, "+
        std::to_string(first+1)+", 0)]");
    if (edge) {
        for (unsigned i=0;i<2;++i) {
            const auto value=copy_name(r, path.values.part(i));
            w.op("*= alpha", "v_mul_f32", value, named(in.alpha_pair), value);
        }
    } else {
        const auto dst=range(r.value_alias, path.values.first-r.value_alias.range.first, 2);
        w.op("*= alpha (pk)", "v_pk_mul_f32", dst, named(in.alpha_pair, 0, 2), dst);
        auto& styles=std::get<reference_instructions>(w.assembly.sections.back()).styles;
        styles.back().modifier=reference_packed_high_select{{false, true, true}};
    }
}

inline void final_element(writer& w, const output_variant_inputs& in, const output_variant_registers& r,
    const output_variant_path_registers& path, activation_kind kind, unsigned i, unsigned element, bool edge,
    std::optional<register_operand> old_c=std::nullopt) {
    const auto value=path.values.part(i);
    const auto accum=copy_name(r, value);
    w.op("*= ScaleAlphaVecVMul", "v_mul_f32", accum, path.scale, accum);
    if (old_c) w.op("finalSum = sum*alpha + C*beta", "v_fmac_f32", accum, *old_c, named(in.beta));
    w.op("C += bias", "v_add_f32", accum, path.bias, accum);
    emit_reference_activation(w, kind, accum, r.activation_tmp, in.activation_alpha, in.activation_beta, in.transcendental_wait);
    if (!edge && element) row_increment(w, in.descriptors[1], in.stride_d_n, r.row_scratch);
    w.memory({.bytes = 0, .offen = true, .cache = in.d_store_cache}, "store D", "buffer_store_dword", value,
        path.d_offsets[edge ? i : 0], named(in.descriptors[1], 0, 4), 0);
}

inline void zero_batches(writer& w, const output_variant_inputs& in, const output_variant_registers& r,
    activation_kind kind, bool edge) {
    const auto& path=edge ? r.edge : r.normal;
    for (unsigned batch=0;batch<2;++batch) {
        const auto first=batch*2;
        batch_heading(w, edge, batch);
        if (edge) {
            w.op("", "v_mov_b32", r.oob, in.buffer_oob);
            for (unsigned i=0;i<2;++i) {
                coordinate(w, first+i);
                edge_mask(w, in, r, first+i);
                epilogue_address(w, path.lds_offsets[i], in, r.mask_m.part(0));
                if (i==0) epilogue_reads(w, path.lds_offsets[i], in, path, batch==0);
                element_offset(w, path.d_offsets[i], in.lanes.d_row, in, r, true);
            }
        } else {
            coordinate(w, first);
            if (batch==0) epilogue_address(w, path.lds_offsets[0], in, r.row_scratch);
            epilogue_reads(w, path.lds_offsets[0], in, path, batch==0);
            coordinate(w, first+1);
            if (batch==0) element_offset(w, path.d_offsets[0], in.lanes.d_row, in, r, false);
        }
        copy_and_scale(w, in, r, path, first, edge);
        if (edge) w.wait("wait for Bias LDS, ScaleAlphaVec");
        w.block("apply mask, calc new C and issue writes");
        if (!edge) {
            w.blank();
            w.wait("dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)");
        }
        for (unsigned i=0;i<2;++i) final_element(w, in, r, path, kind, i, first+i, edge);
        w.op("1 wait state required when next inst writes vgprs held by previous dwordx4 store inst", "s_nop", 0);
    }
}

inline void active_batches(writer& w, const output_variant_inputs& in, const output_variant_registers& r,
    const output_beta_reads& reads, activation_kind kind, bool edge) {
    const auto& path=edge ? r.edge : r.normal;
    const auto& old_c=edge ? reads.edge_values : reads.normal_values;
    const auto srd_c=named(in.descriptors[0], 0, 4);
    for (unsigned batch=0;batch<2;++batch) {
        const auto first=batch*2;
        batch_heading(w, edge, batch, true);
        if (edge) w.op("", "v_mov_b32", r.oob, in.buffer_oob);
        for (unsigned i=0;i<2;++i) {
            const auto element=first+i;
            const auto address=edge ? path.d_offsets[i] : reads.normal_offset;
            coordinate(w, element);
            if (edge) {
                edge_mask(w, in, r, element);
                element_offset(w, address, in.lanes.c_row, in, r, true, true);
            } else if (element==0) element_offset(w, address, in.lanes.c_row, in, r, false);
            else row_increment(w, in.descriptors[0], in.stride_c_n, r.row_scratch);
            w.memory({0, true}, "load C", "buffer_load_dword", old_c[i], address, srd_c, 0);

            const auto lds=path.lds_offsets[edge ? i : 0];
            if (edge || element==0)
                epilogue_address(w, lds, in, edge ? r.mask_m.part(0) : r.row_scratch);
            if (i==0) epilogue_reads(w, lds, in, path, batch==0);
            if (edge || element==1)
                element_offset(w, path.d_offsets[edge ? i : 0], in.lanes.d_row, in, r, edge);
        }
        copy_and_scale(w, in, r, path, first, edge);
        if (edge) w.op("wait for Beta, Bias LDS, ScaleAlphaVec", "s_waitcnt", 0);
        w.block("apply mask, calc new C and issue writes");
        if (!edge) {
            w.blank();
            w.op("vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)",
                "s_waitcnt", std::string_view("lgkmcnt(0)"), std::string_view("vmcnt(1)"));
        }
        final_element(w, in, r, path, kind, 0, first, edge, old_c[0]);
        if (!edge) {
            w.blank();
            w.op("vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)", "s_waitcnt", std::string_view("vmcnt(1)"));
        }
        final_element(w, in, r, path, kind, 1, first+1, edge, old_c[1]);
        w.op("1 wait state required when next inst writes vgprs held by previous dwordx4 store inst", "s_nop", 0);
    }
}

template<class batch_provider>
inline void activation_routes(writer& w, register_name type, std::string_view suffix,
    std::string_view output_end, bool edge, const batch_provider& batches) {
    w.block(edge ? "edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch=2" :
        "edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2");
    emit_reference_activation_routes(w, type, suffix, [&](activation_kind kind) { batches(kind, edge); });
    w.op("jump to end", "s_branch", output_end);
}

template<class batch_provider>
inline void output_routes(writer& w, const output_variant_inputs& in, const output_variant_registers& r,
    const output_route_labels& labels, const batch_provider& batches) {
    w.label(labels.entry);
    w.label(labels.factor_zero);
    edge_dispatch(w, in, labels, r.tile_dispatch);
    w.label(labels.normal);
    activation_routes(w, in.activation_type, labels.normal_activation_suffix, labels.output_end, false, batches);
    w.label(labels.normal_end);
    w.label(labels.edge_m);
    w.label(labels.edge_n);
    activation_routes(w, in.activation_type, labels.edge_activation_suffix, labels.output_end, true, batches);
}

} // namespace output_variant_detail

inline kernel_assembly emit_beta_zero_output(const output_variant_inputs& in, const output_variant_registers& r,
    const output_route_labels& labels, std::string_view beta_active_entry) {
    using namespace output_variant_detail;
    label_contract(labels, beta_active_entry);
    validate(in, r);
    writer w;
    w.op("Beta == 0", "s_cmpk_eq_u32", named(in.beta), 0);
    w.op("Branch if Beta is not zero", "s_cbranch_scc0", beta_active_entry);
    w.blank();
    output_routes(w, in, r, labels, [&](activation_kind kind, bool edge) { zero_batches(w, in, r, kind, edge); });
    return std::move(w.assembly);
}

inline kernel_assembly emit_beta_active_output(const output_variant_inputs& in, const output_variant_registers& r,
    const output_beta_reads& reads, const output_route_labels& labels) {
    using namespace output_variant_detail;
    label_contract(labels);
    validate(in, r);
    validate_reads(in, r, reads);
    writer w;
    output_routes(w, in, r, labels, [&](activation_kind kind, bool edge) { active_batches(w, in, r, reads, kind, edge); });
    w.label(labels.output_end);
    return std::move(w.assembly);
}

} // namespace tensilelite::codegen
