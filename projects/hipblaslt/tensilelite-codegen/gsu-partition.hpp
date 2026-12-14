// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "host-argument-policy.hpp"
#include "stagger-traversal.hpp"

#include <bit>
#include <limits>

namespace tensilelite::codegen {

struct split_argument {
    // One SGPR, immutable. The host resolves auto and rejects a zero
    // effective count before the flattened-grid decoder can divide by it.
    register_name packed;
    split_argument_encoding encoding;
    bool adaptive_non_temporal;
    uniform_division arithmetic=uniform_division::historical_f32;
};

struct split_coordinate_labels { std::string_view single, round_robin, round_robin_end, done; };
struct split_coordinate_inputs {
    register_name tiles_y; // Single read-only SGPR.
    split_argument argument;
    split_coordinate_labels labels;
};

struct split_coordinate_registers {
    register_name normalized_y; // Single SGPR. Replaces raw Y in place.
    // Even SGPR pair: the low dword is the split index. The high dword
    // is initialized on split one and becomes split arithmetic scratch.
    register_name index_pair;
    std::array<register_name, 2> element_shifts; // Single SGPRs for K0's FP32 C and D.
    register_operand scratch, division; // One transient SGPR and two VGPRs.
};

struct split_coordinates {
    kernel_assembly instructions;
    register_name raw_x;
    normalized_tile_y normalized_y;
    register_name batch, index_pair;
    // The mask is emitted where needed: the coordinate scratch does not
    // carry a masked count across both branches and through WGM.
    split_argument argument;
};

struct split_loop_labels {
    std::array<std::string_view, 2> coalesced_offset, offset_done; // A, B.
    std::string_view single_count, coalesced_tail, tail_done;
};

struct split_loop_inputs {
    register_name size_k, stride_b; // Single read-only SGPRs. B stride is in elements.
    split_loop_labels labels;
    unsigned depth_u, input_element_bytes;
};

struct split_loop_registers {
    split_loop_count count; // Two distinct single SGPRs. Tail writes remaining in place.
    // Even scalar pair. The split start is in elements, live until the
    // corresponding TL-05 descriptor consumes it. Later uses are scratch.
    register_operand offset;
    std::array<register_name, 2> increments; // One SGPR per input, live through tail restore.
    // Two scratch VGPRs per divide. The caller keeps these separate from
    // the lane offsets live at each insertion site. Later phases may reuse
    // earlier vector ranges after the last descriptor address calculation.
    register_operand offset_division, count_division, tail_division;
    register_operand tail_scratch; // Three consecutive SGPRs, reusable after tail ownership.
};

struct split_local_loop {
    std::array<kernel_assembly, 2> start_offsets;
    kernel_assembly read_increments, full_count, tail;
    split_loop_count count;
    std::array<register_name, 2> increments; // Stride in bytes, including the input tensor's K stride.
    register_operand start_offset_elements; // Start in elements; divide by elements_per_step for whole K steps.
    unsigned elements_per_step;
    split_argument stride_source; // One step when coalesced, otherwise the masked split count.
};

struct split_partition {
    split_coordinates coordinates;
    mapped_tile mapped;
    split_local_loop loop;
    stagger_traversal stagger;
};

namespace gsu_detail {

using batch_detail::writer;
using batch_detail::hex;
using batch_detail::named;
using batch_detail::no_overlap;
using batch_detail::shape;
using launch_detail::describe;
using launch_detail::grid_quotient;
using launch_detail::single_scalars;

inline void validate_argument(split_argument argument) {
    shape(argument.packed.range, operand_bank::scalar, 1);
    if (argument.encoding!=split_argument_encoding::version3 || argument.adaptive_non_temporal)
        throw std::invalid_argument("split partition requires K0's version 3 argument encoding");
}

inline void mask_count(writer& w, auto destination, split_argument argument) {
    w.op("Restore GSU", "s_and_b32", destination, named(argument.packed), hex(split_count_mask(argument.encoding)));
}

inline void validate_coordinates(const raw_grid& raw, const split_coordinate_inputs& in,
    const split_coordinate_registers& r) {
    validate_argument(in.argument);
    const std::array live{raw.x.range, raw.y.range, raw.batch.range, in.tiles_y.range, in.argument.packed.range};
    const std::array scratch{r.scratch, r.element_shifts[0].range, r.element_shifts[1].range};
    single_scalars(live);
    single_scalars(scratch);
    shape(r.normalized_y.range, operand_bank::scalar, 1);
    shape(r.index_pair.range, operand_bank::scalar, 2, 2);
    shape(r.division, operand_bank::vector, 2);
    no_overlap(live, std::array<register_operand, 0>{});
    no_overlap(scratch, live);
    no_overlap(std::array{r.index_pair.range}, live);
    no_overlap(std::array{r.index_pair.range}, scratch);
    if (r.normalized_y.range.first!=raw.y.range.first)
        throw std::invalid_argument("split coordinate normalization must replace raw Y in place");
    const auto& l=in.labels;
    launch_detail::require_labels({l.single, l.round_robin, l.round_robin_end, l.done});
}

inline void validate_loop(const split_coordinates& split, const split_loop_inputs& in, const split_loop_registers& r) {
    validate_argument(split.argument);
    const std::array live{split.raw_x.range, split.normalized_y.binding.range, split.batch.range,
        in.size_k.range, in.stride_b.range, split.argument.packed.range};
    const std::array persistent{r.count.remaining.range, r.count.original.range, r.increments[0].range, r.increments[1].range};
    single_scalars(live);
    single_scalars(persistent);
    shape(split.index_pair.range, operand_bank::scalar, 2, 2);
    shape(r.offset, operand_bank::scalar, 2, 2);
    shape(r.tail_scratch, operand_bank::scalar, 3);
    for (auto div:{r.offset_division, r.count_division, r.tail_division}) shape(div, operand_bank::vector, 2);
    no_overlap(live, std::array<register_operand, 0>{});
    no_overlap(std::array{split.index_pair.range}, live);
    no_overlap(persistent, live);
    no_overlap(persistent, std::array{split.index_pair.range});
    for (auto scratch:{r.offset, r.tail_scratch}) {
        no_overlap(std::array{scratch}, persistent);
        no_overlap(std::array{scratch}, live);
        no_overlap(std::array{scratch}, std::array{split.index_pair.range});
    }
    const auto& l=in.labels;
    launch_detail::require_labels({l.coalesced_offset[0], l.coalesced_offset[1], l.offset_done[0],
        l.offset_done[1], l.single_count, l.coalesced_tail, l.tail_done});
    if (!std::has_single_bit(in.depth_u) || !in.input_element_bytes ||
        in.input_element_bytes>std::numeric_limits<unsigned>::max()/in.depth_u)
        throw std::invalid_argument("split loop requires a power-of-two depth and representable byte increment");
}

inline std::string count_comment_name(register_name name) {
    if (name.name.starts_with("sgpr")) name.name.remove_prefix(4);
    return describe(name);
}

inline std::string size_zero_comment(register_name name) {
    return "s["+std::string(name.name)+"+0]";
}

inline kernel_assembly start_offset(unsigned i, const split_coordinates& split, const split_loop_inputs& in,
    const split_loop_registers& r) {
    writer w;
    const auto lo=r.offset.part(0), hi=r.offset.part(1);
    const auto packed=named(split.argument.packed), index=named(split.index_pair);
    const register_offset rem{split.index_pair, 1};
    const auto count=r.count.remaining;
    const auto loops=named(count), excess=named(rem.base, rem.offset);
    w.op("SCC = (GSUC == 1) ?", "s_and_b32", lo, packed, hex(0x8000));
    w.op("branch if GSUC == 1", "s_cbranch_scc1", in.labels.coalesced_offset[i]);
    w.product("gsuOffset = DepthU*GSUSumIdx", r.offset, in.depth_u, index);
    w.branch("s_branch", in.labels.offset_done[i]);
    w.label(in.labels.coalesced_offset[i]);
    w.op(count_comment_name(count)+" = "+describe(in.size_k)+" / "+std::to_string(in.depth_u),
        "s_lshr_b32", loops, named(in.size_k), std::countr_zero(in.depth_u));
    mask_count(w, excess, split.argument);
    grid_quotient(w, count, count, rem, r.offset_division, rem, split.argument.arithmetic);
    w.op("quotient*GSUSumIdx", "s_mul_i32", hi, loops, index);
    w.op("quotient+1", "s_add_u32", lo, 1, loops);
    w.op("quotient*GSUSumIdx+remainder", "s_add_u32", hi, hi, excess);
    w.op("(quotient+1)*GSUSumIdx", "s_mul_i32", lo, lo, index);
    w.op("gsuSumIdx < numIterPerWgRemainder", "s_cmp_lt_u32", index, excess);
    w.op("(quotient+1)*GSUSumIdx if needed", "s_cselect_b32", lo, lo, hi);
    w.product("gsuOffset = DepthU*accumulatedNumOfLoopCounterL", r.offset, lo, in.depth_u);
    w.label(in.labels.offset_done[i]);
    return std::move(w.assembly);
}

inline kernel_assembly read_increments(const split_coordinates& split, const split_loop_inputs& in,
    const split_loop_registers& r) {
    writer w;
    const auto packed=named(split.argument.packed), a=named(r.increments[0], 0, 1, true), b=named(r.increments[1], 0, 1, true);
    const auto lo=r.offset.part(0), hi=r.offset.part(1);
    const auto bytes=in.depth_u*in.input_element_bytes;
    for (unsigned i=0;i<2;++i) {
        const auto inc=i==0 ? a : b;
        if (i!=0) w.blank();
        w.comment(i==0 ? "global read addresses: increments a" : "global read addresses: increments b");
        mask_count(w, hi, split.argument);
        w.op("GSU*DepthU*Bpe*MI_dim(1)", "s_mov_b32", inc, bytes);
        w.op("GSU*DepthU*Bpe*MI_dim(1)", "s_mul_i32", hi, hi, inc);
        w.op("SCC = (GSUC == 1) ?", "s_and_b32", lo, packed, hex(0x8000));
        if (i==0) w.op("incrA (unrollIdx)", "s_cselect_b32", inc, inc, hi);
        else {
            w.op("DepthU*Bpe if GSUC = 1", "s_cmov_b32", hi, bytes);
            w.op("incrB unrollIdx)", "s_mul_i32", inc, hi, named(in.stride_b));
        }
    }
    return std::move(w.assembly);
}

inline kernel_assembly full_count(const split_coordinates& split, const split_loop_inputs& in,
    const split_loop_registers& r) {
    writer w;
    const auto count=r.count.remaining;
    const auto loops=named(count), index=named(split.index_pair);
    const register_offset rem{split.index_pair, 1};
    const auto excess=named(rem.base, rem.offset);
    const auto scratch=r.offset.part(0);
    w.comment("declare loop num iterations");
    w.op(describe(count)+" = "+size_zero_comment(in.size_k)+" / "+std::to_string(in.depth_u),
        "s_lshr_b32", loops, named(in.size_k, 0, 1, true), std::countr_zero(in.depth_u));
    mask_count(w, scratch, split.argument);
    w.op("GSU == 1 ?", "s_cmp_eq_u32", scratch, 1);
    w.op("branch if GSU == 1", "s_cbranch_scc1", in.labels.single_count);
    mask_count(w, excess, split.argument);
    grid_quotient(w, count, count, rem, r.count_division, rem, split.argument.arithmetic);
    w.op("tmp<-numIterMyWg+1", "s_add_u32", scratch, 1, loops);
    w.op("gsuSumIdx < numIterPerWgRemainder", "s_cmp_lt_u32", index, excess);
    w.op("numIterMyWg++ if needed", "s_cmov_b32", loops, scratch);
    w.label(in.labels.single_count);
    w.op("copy loop counter", "s_mov_b32", named(r.count.original), loops);
    return std::move(w.assembly);
}

inline kernel_assembly tail_count(const split_coordinates& split, const split_loop_inputs& in,
    const split_loop_registers& r) {
    writer w;
    const auto count=r.count.remaining;
    const auto tail=named(count), index=named(split.index_pair);
    const register_offset rem{split.index_pair, 1};
    const auto excess=named(rem.base, rem.offset);
    const auto q=r.tail_scratch.part(0), n=r.tail_scratch.part(1), d=r.tail_scratch.part(2);
    w.assembly.sections.emplace_back(reference_comment{
        "numIterL = LOCAL_SPLITU * min(sizeL % LOCAL_DEPTHU, DEPTHU / LOCAL_SPLITU)", reference_comment_style::line});
    w.op(describe(count)+" = "+size_zero_comment(in.size_k)+" % "+std::to_string(in.depth_u),
        "s_and_b32", tail, in.depth_u-1, named(in.size_k, 0, 1, true));
    w.op("SCC = (GSUC == 1) ?", "s_and_b32", q, named(split.argument.packed), hex(0x8000));
    w.op("branch if GSUC == 1", "s_cbranch_scc1", in.labels.coalesced_tail);
    w.op("gsuSumIdx == numIterPerWgRemainder", "s_cmp_lg_u32", index, excess);
    w.op("numIter=0 if gsuSimIdx != numIterPerWgRemainder", "s_cmov_b32", tail, 0);
    w.branch("s_branch", in.labels.tail_done);
    w.label(in.labels.coalesced_tail);
    w.op(describe(n)+" = "+describe(in.size_k)+" / "+std::to_string(in.depth_u),
        "s_lshr_b32", n, named(in.size_k), std::countr_zero(in.depth_u));
    mask_count(w, d, split.argument);
    grid_quotient(w, q, n, d, r.tail_division, rem, split.argument.arithmetic);
    w.op("GSU-1", "s_sub_u32", n, d, 1);
    w.op("quotient == 0", "s_cmp_eq_u32", q, 0);
    w.op("lastWg = (quotient==0) ? numIterPerWgRemainder : GSU-1", "s_cselect_b32", q, excess, n);
    w.op("gsuSumIdx == lastWg", "s_cmp_lg_u32", index, q);
    w.op("numIter=0 if gsuSumIdx != lastWg", "s_cmov_b32", tail, 0);
    w.label(in.labels.tail_done);
    return std::move(w.assembly);
}

} // namespace gsu_detail

inline split_coordinates emit_split_coordinates(const raw_grid& raw, const split_coordinate_inputs& in,
    const split_coordinate_registers& r) {
    using namespace gsu_detail;
    validate_coordinates(raw, in, r);
    writer w;
    const auto scratch=r.scratch;
    const auto& l=in.labels;
    const register_offset index{r.index_pair, 0}, normalized{r.normalized_y, 0};
    w.comment("global read addresses: work-group");
    w.comment("graWorkGroup mapping");
    mask_count(w, scratch, in.argument);
    w.op("GSU == 1 ?", "s_cmp_eq_u32", scratch, 1);
    w.op("branch if GSU == 1", "s_cbranch_scc1", l.single);
    w.assembly.sections.emplace_back(reference_comment{"GSU-not-WGMapRR :nwg1 = (size1J + MT1J - 1) / MT1J;",
        reference_comment_style::line});
    w.op("SCC = (GSUWGMRR == 1) ?", "s_and_b32", scratch, named(in.argument.packed), hex(0x4000));
    w.op("branch if GSUWGMRR == 1", "s_cbranch_scc1", l.round_robin);
    mask_count(w, scratch, in.argument);
    grid_quotient(w, r.normalized_y, raw.y, scratch, r.division, index, in.argument.arithmetic);
    w.branch("s_branch", l.round_robin_end);
    w.label(l.round_robin);
    grid_quotient(w, index, raw.y, in.tiles_y, r.division, normalized, in.argument.arithmetic);
    w.label(l.round_robin_end);
    for (auto shift:r.element_shifts) w.op("", "s_mov_b32", named(shift), 2);
    w.branch("s_branch", l.done);
    w.label(l.single);
    w.op("Set GSUSumIdx to 0", "s_mov_b64", named(r.index_pair, 0, 2), 0);
    for (auto shift:r.element_shifts) w.op("", "s_mov_b32", named(shift), 2);
    w.label(l.done);
    return {std::move(w.assembly), raw.x, {r.normalized_y}, raw.batch, r.index_pair, in.argument};
}

inline split_local_loop emit_split_loop(const split_coordinates& split, const split_loop_inputs& in,
    const split_loop_registers& r) {
    using namespace gsu_detail;
    validate_loop(split, in, r);
    return {{start_offset(0, split, in, r), start_offset(1, split, in, r)}, read_increments(split, in, r),
        full_count(split, in, r), tail_count(split, in, r), r.count, r.increments, r.offset, in.depth_u, split.argument};
}

inline split_partition compose_split_partition(split_coordinates coordinates, mapped_tile mapped, split_local_loop loop,
    stagger_inputs stagger, const stagger_registers& registers) {
    if (coordinates.raw_x.range.first!=mapped.x.range.first
        || coordinates.normalized_y.binding.range.first!=mapped.y.range.first
        || coordinates.batch.range.first!=mapped.batch.range.first)
        throw std::invalid_argument("split partition requires the mapped coordinates and preserved batch binding");
    stagger.increments=loop.increments;
    auto traversal=emit_stagger_traversal(mapped, loop.count, stagger, registers);
    return {std::move(coordinates), std::move(mapped), std::move(loop), std::move(traversal)};
}

} // namespace tensilelite::codegen
