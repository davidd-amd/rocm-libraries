// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "output-lanes.hpp"
#include "reduction-writer.hpp"
#include "register-allocation.hpp"

#include <algorithm>
#include <bit>
#include <limits>

namespace tensilelite::codegen {

// Stable projection of TL-09's partition. The index is in the low dword;
// TL-09 may use the other dword for the normalization remainder.
struct workspace_partition_info {
    register_name packed_gsu, index_pair, x, y, batch;
};

template<class partition>
inline workspace_partition_info workspace_partition(const partition& p) {
    return {p.coordinates.argument.packed, p.coordinates.index_pair, p.mapped.x, p.mapped.y, p.mapped.batch};
}

struct workspace_layout {
    // TL-05's SGPR descriptors: D's base already includes tile Y and batch.
    // Only its first two dwords are modified.
    register_name c_descriptor, d_descriptor;
    register_name free_sizes; // Consecutive M, N, batch SGPRs.
    register_name stride_c_n, stride_c_batch; // Separate one-word aliases into the C strides.
    unsigned element_bytes; // K0 partials are FP32.
    std::string_view split_one;
    std::array<std::string_view, 2> retired_aliases;
};

struct workspace_address_registers {
    register_operand offset, term; // Distinct even SGPR pairs, live only in address adjustment.
};

struct workspace_slice {
    kernel_assembly instructions;
    workspace_partition_info partition;
    register_name c_descriptor, d_descriptor;
    unsigned element_bytes;
};

struct workspace_store_labels {
    std::string_view split_one, workspace, workspace_factor_zero, nonedge, nonedge_end,
        edge_m, edge_n, workspace_end, kernel_end;
};

struct workspace_store_inputs {
    register_name m, n, tiles_x, tiles_y, stride_c_n, stride_d_n; // Single SGPRs.
    symbolic_integer buffer_oob;
    workspace_store_labels labels;
    std::array<std::string_view, 2> retired_scale_aliases;
    std::array<unsigned, 2> tile{32, 32};
    reference_memory_cache d_store_cache=reference_memory_cache::none;
};

struct workspace_store_registers {
    output_lanes lane;
    register_operand split_count, row_scratch; // Single SGPRs.
    // Reuse edge-dispatch remainder/last as the saved program counter after
    // both partial-store variants. Masks and the PC branch use even SGPR pairs.
    register_operand dispatch_pc, m_mask, mn_mask, exit_delta;
    register_operand normal_offset, normal_values; // One VGPR and a two-VGPR value range.
    register_operand edge_oob, edge_offsets, edge_values; // A VGPR and two two-VGPR ranges.
    register_name value_alias; // Symbolic parent range covering both value ranges.
};

struct workspace_byte_range {
    std::uint64_t begin, end; // Half-open absolute byte interval.
    constexpr bool overlaps(workspace_byte_range other) const {
        return begin<other.end && other.begin<end;
    }
};

struct workspace_byte_pitches {
    std::uint64_t base, batch, split;
};

namespace workspace_detail {

using reduction_detail::writer;
using reduction_detail::named;
using reduction_detail::hex;
using batch_detail::shape;
using batch_detail::no_overlap;

inline std::uint64_t add(std::uint64_t a, std::uint64_t b) {
    if (b>std::numeric_limits<std::uint64_t>::max()-a)
        throw std::overflow_error("workspace byte address overflow");
    return a+b;
}

inline std::uint64_t multiply(std::uint64_t a, std::uint64_t b) {
    if (b && a>std::numeric_limits<std::uint64_t>::max()/b)
        throw std::overflow_error("workspace byte product overflow");
    return a*b;
}

inline void check_names(std::initializer_list<std::string_view> names) {
    for (auto p=names.begin();p!=names.end();++p)
        if (p->empty() || std::find(names.begin(), p, *p)!=p)
            throw std::invalid_argument("workspace requires nonempty, distinct names");
}

inline void validate_partition(const workspace_partition_info& p) {
    for (const auto word:{p.packed_gsu, p.x, p.y, p.batch}) shape(word.range, operand_bank::scalar, 1);
    shape(p.index_pair.range, operand_bank::scalar, 2, 2);
    no_overlap(std::array{p.packed_gsu.range, p.index_pair.range, p.x.range, p.y.range, p.batch.range},
        std::array<register_operand, 0>{});
}

inline void validate_address(const workspace_partition_info& p, const workspace_layout& in,
    const workspace_address_registers& r) {
    validate_partition(p);
    for (const auto descriptor:{in.c_descriptor, in.d_descriptor}) shape(descriptor.range, operand_bank::scalar, 4, 4);
    for (const auto stride:{in.stride_c_n, in.stride_c_batch}) shape(stride.range, operand_bank::scalar, 1);
    shape(in.free_sizes.range, operand_bank::scalar, 3);
    shape(r.offset, operand_bank::scalar, 2, 2);
    shape(r.term, operand_bank::scalar, 2, 2);
    const std::array live{in.c_descriptor.range, p.index_pair.range, p.packed_gsu.range, p.x.range, p.y.range,
        p.batch.range, in.free_sizes.range, in.stride_c_n.range, in.stride_c_batch.range};
    no_overlap(std::array{r.offset, r.term, in.d_descriptor.range}, live);
    if (in.element_bytes!=4) throw std::invalid_argument("K0 workspace partials are FP32");
    check_names({in.split_one, in.retired_aliases[0], in.retired_aliases[1]});
}

inline void validate_store(const workspace_slice& slice, const workspace_store_inputs& in,
    const workspace_store_registers& r, accumulator_range acc) {
    validate_partition(slice.partition);
    for (const auto descriptor:{slice.c_descriptor, slice.d_descriptor})
        shape(descriptor.range, operand_bank::scalar, 4, 4);
    if (slice.element_bytes!=4 || acc.width!=4 || acc.first%4 || acc.first>prototype_register_bound-acc.width)
        throw std::invalid_argument("K0 workspace accumulator shape");

    const std::array scalar_live{slice.c_descriptor.range, slice.partition.packed_gsu.range, slice.partition.x.range,
        slice.partition.y.range, slice.partition.batch.range, slice.partition.index_pair.range,
        in.m.range, in.n.range, in.tiles_x.range, in.tiles_y.range, in.stride_c_n.range, in.stride_d_n.range};
    for (const auto word:{in.m, in.n, in.tiles_x, in.tiles_y, in.stride_c_n, in.stride_d_n})
        shape(word.range, operand_bank::scalar, 1);
    for (const auto word:{r.split_count, r.row_scratch, r.exit_delta}) shape(word, operand_bank::scalar, 1);
    for (const auto pair:{r.dispatch_pc, r.m_mask, r.mn_mask}) shape(pair, operand_bank::scalar, 2, 2);
    no_overlap(std::array{slice.d_descriptor.range, r.split_count, r.row_scratch, r.exit_delta,
        r.dispatch_pc, r.m_mask, r.mn_mask}, scalar_live);

    const std::array lane{r.lane.m, r.lane.n, r.lane.c_row, r.lane.d_row};
    for (const auto vgpr:lane) shape(vgpr, operand_bank::vector, 1);
    no_overlap(lane, std::array<register_operand, 0>{});
    for (const auto vgpr:{r.normal_offset, r.edge_oob}) shape(vgpr, operand_bank::vector, 1);
    for (const auto pair:{r.normal_values, r.edge_values, r.edge_offsets}) shape(pair, operand_bank::vector, 2);
    // The scalar dispatch selects exactly one variant. Its scratch can
    // overlap the other variant but must preserve the four coordinates.
    no_overlap(std::array{r.normal_offset, r.normal_values}, lane);
    no_overlap(std::array{r.edge_oob, r.edge_offsets, r.edge_values}, lane);
    r.value_alias.range.validate();
    for (auto pair:{r.normal_values, r.edge_values})
        if (r.value_alias.range.bank!=operand_bank::vector || r.value_alias.range.first>pair.first ||
            r.value_alias.range.first+r.value_alias.range.width<pair.first+pair.width)
            throw std::invalid_argument("workspace accumulator copies must use the supplied alias");
    if (in.buffer_oob.value!=0xfffff000 || in.buffer_oob.name.empty())
        throw std::invalid_argument("K0 workspace buffer OOB sentinel");
    if (!std::has_single_bit(in.tile[0]) || !std::has_single_bit(in.tile[1]))
        throw std::invalid_argument("workspace edge checks require power-of-two tiles");
    const auto& l=in.labels;
    check_names({l.split_one, l.workspace, l.workspace_factor_zero, l.nonedge, l.nonedge_end,
        l.edge_m, l.edge_n, l.workspace_end, l.kernel_end});
    check_names({in.retired_scale_aliases[0], in.retired_scale_aliases[1]});
}

inline void edge_guards(writer& w, const workspace_partition_info& p, const workspace_store_inputs& in, register_operand pair) {
    const auto rem=pair.part(0), last=pair.part(1);
    const auto check=[&](std::string_view axis, register_name size, register_name tiles,
        register_name workgroup, std::string_view label, unsigned i) {
        const auto tile=std::to_string(in.tile[i]);
        w.block("Edge/NonEdge store path check ("+std::string(axis)+
            "): Size % "+tile+" > 0 -> Edge store; else -> NonEdge store");
        w.op("s"+std::to_string(rem.first)+" = s["+std::string(size.name)+"] % "+tile,
            "s_and_b32", rem, in.tile[i]-1, named(size));
        w.op("", "s_add_u32", last, hex(-1), named(tiles));
        w.op(i==0 ? "wg0 >= nwg0-1 ?" : "wg1 >= nwg1-1", "s_cmp_ge_u32", named(workgroup), last);
        w.op("set rem", "s_cselect_b32", rem, rem, 0);
        w.op("rem > 0", "s_cmpk_gt_u32", rem, 0);
        w.op("jump if edges required", "s_cbranch_scc1", label);
    };
    check("M", in.m, in.tiles_x, p.x, in.labels.edge_m, 0);
    check("N (isSize1)", in.n, in.tiles_y, p.y, in.labels.edge_n, 1);
}

inline void batch_heading(writer& w, bool edge, unsigned batch) {
    const auto use=edge ? "Edge_Mask" : "Mask";
    const auto shared=edge ? "0" : "1";
    w.comment("optSingleColVgpr="+std::string(shared)+" optSharedColVgpr=0 optSGPRUsage=BufferLoad_"+
        use+" optSrdIncForRow="+shared+" factorDim=0");
    w.blank();
    // The two-line batch banner uses the reference renderer's common divider.
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
    w.comment(std::string("Global Write ")+(edge ? "Edge " : "")+"Batch #"+
        std::to_string(batch)+" (d1,d0,vc1,vc0) =");
    auto line="   (0,0,"+std::to_string(2*batch)+",0:vw1); (0,0,"+std::to_string(2*batch+1)+",0:vw1)";
    line.resize(38, ' ');
    w.comment(std::move(line));
    w.assembly.sections.emplace_back(reference_declarations{reference_detail::divider});
    w.block("calc coords, apply mask, and issue loads (if necessary)");
}

inline void edge_offset(writer& w, const workspace_store_inputs& in, const workspace_store_registers& r,
    register_operand offset, unsigned element, unsigned element_shift) {
    if (element) {
        w.op("coord1.1: coord1Vgpr += d1*sg1*VW + vc1", "v_add_co_u32",
            r.lane.n, std::string_view("vcc"), r.lane.n, 1);
        w.block("Fix for UseInitialStridesCD, emitAddressSetupCode");
        w.op("ROWINC- Move cinRowPtr to next row", "v_add_u32", r.lane.c_row, r.lane.c_row, named(in.stride_c_n));
        w.op("Move coutRowPtrD to next row", "v_add_u32", r.lane.d_row, r.lane.d_row, named(in.stride_d_n));
    }
    w.op("coord0 < size0", "v_cmp_lt_u32", r.m_mask, r.lane.m, named(in.m));
    w.op("coord1 < size1", "v_cmp_lt_u32", r.mn_mask, r.lane.n, named(in.n));
    w.op("in0 && in1", "s_and_b64", r.mn_mask, r.m_mask, r.mn_mask);
    w.op("scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)", "v_add_lshl_u32",
        offset, r.lane.d_row, r.lane.m, element_shift);
    w.op("LDD clip if OOB. offset", "v_cndmask_b32", offset, r.edge_oob, offset, r.mn_mask);
}

inline void row_increment(writer& w, register_name d, register_name stride, register_operand scratch, unsigned element_shift) {
    const auto lo=named(d, 0, 1, true), hi=named(d, 1);
    w.op("incToNextRow(1): Scale by BPE", "s_lshl_b32", scratch, named(stride), element_shift);
    w.op("incToNextRow(1): gra SRD += inc(lower)", "s_add_u32", lo, lo, scratch);
    w.op("incToNextRow(1): gra SRD += inc(upper)", "s_addc_u32", hi, hi, 0);
}

inline void store_variant(writer& w, const workspace_slice& slice, const workspace_store_inputs& in,
    const workspace_store_registers& r, accumulator_range acc, bool edge, unsigned element_shift) {
    w.block(edge ? "edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch=2" :
        "edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2");
    const auto values=edge ? r.edge_values : r.normal_values;
    for (unsigned batch=0;batch<2;++batch) {
        batch_heading(w, edge, batch);
        if (edge) w.op("", "v_mov_b32", r.edge_oob, in.buffer_oob);
        for (unsigned i=0;i<2;++i) {
            const auto element=2*batch+i;
            w.comment("(d1,vc1,d0,vc0)=(0,"+std::to_string(element)+",0,0)");
            if (edge) edge_offset(w, in, r, r.edge_offsets.part(i), element, element_shift);
        }
        if (!edge && batch==0)
            w.op("optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE."
                " BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)",
                "v_add_lshl_u32", r.normal_offset, r.lane.d_row, r.lane.m, element_shift);
        for (unsigned i=0;i<2;++i) {
            const auto element=2*batch+i;
            const auto value=named(r.value_alias, values.first+i-r.value_alias.range.first, 1, true);
            const auto src="acc"+std::to_string(acc.first+element);
            w.op("copy acc to vreg["+std::to_string(element)+"]", "v_accvgpr_read_b32", value, std::string_view(src));
        }
        w.block("rC *= alpha batchElements=[(0, 0, "+std::to_string(2*batch)+", 0), (0, 0, "+
            std::to_string(2*batch+1)+", 0)]");
        w.block("apply mask, calc new C and issue writes");
        for (unsigned i=0;i<2;++i) {
            if (!edge && (batch || i)) row_increment(w, slice.d_descriptor, in.stride_d_n, r.row_scratch, element_shift);
            w.memory({.bytes = 0, .offen = true, .cache = in.d_store_cache}, "store D", "buffer_store_dword", values.part(i),
                edge ? r.edge_offsets.part(i) : r.normal_offset, named(slice.d_descriptor, 0, 4), 0);
        }
        w.op("1 wait state required when next inst writes vgprs held by previous dwordx4 store inst", "s_nop", 0);
    }
    w.op("jump to end", "s_branch", in.labels.workspace_end);
}

} // namespace workspace_detail

// CPU check for the caller's pitches. This also accepts synthetic layouts
// that do not use K0's split-major compact host ordering.
inline workspace_byte_range checked_workspace_tile(workspace_byte_pitches pitch, std::uint64_t batch,
    std::uint64_t split, std::uint64_t tile_offset, std::uint64_t tile_bytes) {
    using namespace workspace_detail;
    if (!pitch.batch || !pitch.split || !tile_bytes)
        throw std::invalid_argument("empty workspace extent");
    const auto offset=add(add(multiply(batch, pitch.batch), multiply(split, pitch.split)), tile_offset);
    const auto base=add(pitch.base, offset);
    return {base, add(base, tile_bytes)};
}

// Mirror the representability limits of the saved split-plane calculation.
inline std::uint64_t checked_workspace_split_offset(std::array<std::uint32_t, 3> sizes,
    std::array<std::uint32_t, 2> c_strides, std::uint32_t index, unsigned element_bytes) {
    using namespace workspace_detail;
    if (!sizes[0] || !sizes[1] || !sizes[2] || element_bytes!=4)
        throw std::invalid_argument("workspace split domain");
    auto elems=multiply(sizes[0], index);
    for (unsigned i=0;i<2;++i) {
        const auto term=multiply(sizes[i+1]-1, index);
        if (term>std::numeric_limits<std::uint32_t>::max())
            throw std::overflow_error("workspace split dimension product does not fit K0");
        elems=add(elems, multiply(term, c_strides[i]));
    }
    return multiply(elems, element_bytes);
}

inline workspace_slice emit_workspace_address(const workspace_partition_info& p, const workspace_layout& in,
    const workspace_address_registers& r) {
    using namespace workspace_detail;
    validate_address(p, in, r);
    writer w;
    const auto lo=r.offset.part(0), hi=r.offset.part(1), term=r.term.part(0);
    const auto split=named(p.index_pair);
    w.op("Restore GSU", "s_and_b32", lo, named(p.packed_gsu), hex(0xfff));
    w.op("GSU == 1 ?", "s_cmp_eq_u32", lo, 1);
    w.op("branch if GSU == 1", "s_cbranch_scc1", in.split_one);
    w.assembly.sections.emplace_back(reference_comment{
        "GSU Output Buffer offset: Free0 + (Free1-1)*StrideC1J + (Free2-1)*StrideCK * GSUIdx * bpe%s",
        reference_comment_style::line});
    w.product("Free0", r.offset, named(in.free_sizes, 0, 1, true), split);
    const std::array strides{in.stride_c_n, in.stride_c_batch};
    for (unsigned i=0;i<2;++i) {
        const auto comment="Free"+std::to_string(i+1);
        w.op(comment, "s_sub_u32", term, named(in.free_sizes, i+1), 1);
        w.op(comment, "s_mul_i32", term, term, split);
        w.product(comment, r.term, term, named(strides[i]));
        w.op(comment, "s_add_u32", lo, lo, term);
        w.op(comment, "s_addc_u32", hi, hi, r.term.part(1));
    }
    w.op("scale by bpe", "s_lshl_b64", r.offset, r.offset, std::countr_zero(in.element_bytes));
    const auto d0=named(in.d_descriptor, 0, 1, true), d1=named(in.d_descriptor, 1);
    w.op("add lo GSU offset to SRD", "s_add_u32", d0, d0, lo);
    w.op("add hi GSU offset to SRD", "s_addc_u32", d1, d1, hi);
    w.label(in.split_one);
    for (const auto alias:in.retired_aliases) w.assembly.sections.emplace_back(reference_alias_undef{alias});
    w.blank();
    return {std::move(w.assembly), p, in.c_descriptor, in.d_descriptor, in.element_bytes};
}

inline kernel_assembly emit_workspace_store(const workspace_slice& slice, accumulator_range acc,
    const workspace_store_inputs& in, const workspace_store_registers& r) {
    using namespace workspace_detail;
    validate_store(slice, in, r, acc);
    writer w;
    const auto& l=in.labels;
    w.assembly.sections.emplace_back(reference_banner{"Global Write Elements"});
    w.wait("wait for 36 bytes of kern args.");
    w.op("Restore GSU", "s_and_b32", r.split_count, named(slice.partition.packed_gsu), hex(0xfff));
    w.op("GSU == 1 ?", "s_cmp_eq_u32", r.split_count, 1);
    w.op("branch if GSU == 1", "s_cbranch_scc1", l.split_one);
    for (const auto alias:in.retired_scale_aliases) w.assembly.sections.emplace_back(reference_alias_undef{alias});
    w.label(l.workspace);
    w.label(l.workspace_factor_zero);
    edge_guards(w, slice.partition, in, r.dispatch_pc);
    w.label(l.nonedge);
    const auto shift=std::countr_zero(slice.element_bytes);
    store_variant(w, slice, in, r, acc, false, shift);
    w.label(l.nonedge_end);
    w.label(l.edge_m);
    w.label(l.edge_n);
    store_variant(w, slice, in, r, acc, true, shift);
    const auto lo=r.dispatch_pc.part(0), hi=r.dispatch_pc.part(1);
    w.label(l.workspace_end);
    w.op("addr of next instr", "s_getpc_b64", r.dispatch_pc);
    w.op("target branch offset", "s_add_i32", r.exit_delta, l.kernel_end, 4);
    w.op("add target branch offset", "s_add_u32", lo, lo, r.exit_delta);
    w.op("add high and carry", "s_addc_u32", hi, hi, 0);
    w.op("branch to "+std::string(l.kernel_end), "s_setpc_b64", r.dispatch_pc);
    w.label(l.split_one);
    return std::move(w.assembly);
}

} // namespace tensilelite::codegen
