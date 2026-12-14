// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "launch-mapping.hpp"

#include <span>

namespace tensilelite::codegen {

struct split_loop_count {
    // Distinct single SGPRs: the changing full-step counter and its saved initial count.
    register_name remaining, original;
};

struct stagger_labels {
    std::string_view begin, end;
    std::array<std::string_view, 4> mappings;
    std::string_view mapped;
    std::array<std::string_view, 2> negative, multiply_done;
};

enum class stagger_decode { historical_in_place, preserve_packed };

struct stagger_inputs {
    // Tiles X is read only, as are MappedTile's X, Y and batch.
    register_name packed, tiles_x;
    std::array<register_name, 2> increments; // One read-only SGPR per tensor, in bytes.
    // Use the split's already adjusted A/B SRDs (four aligned SGPRs)
    // and shadow limits (two aligned SGPRs). The live scalar offsets
    // (three SGPRs per input) and vector offsets are left untouched.
    std::array<batch_read_registers, 2> reads;
    symbolic_integer buffer_limit;
    stagger_labels labels;
    unsigned prefetch_depth; // K0 uses two global prefetch stages.
    stagger_decode decode=stagger_decode::historical_in_place;
};

struct stagger_registers {
    // One SGPR holds the relative start in full steps during setup and
    // then the biased wrap target (start + prefetch depth).
    register_name wrap_target;
    std::array<register_name, 2> wrap; // Two aligned SGPRs per input, signed byte deltas.
    // Four aligned SGPRs at setup/first advance; two aligned SGPRs at
    // scheduled advances/tail restore. The two phases may reuse scratch.
    register_operand setup_scratch, loop_scratch;
};

struct stagger_traversal {
    kernel_assembly initialize, first_advance;
    std::array<kernel_assembly, 2> scheduled_advance;
    kernel_assembly tail_restore;
    register_name wrap_target;
    split_loop_count count;
};

namespace stagger_detail {

using batch_detail::writer;
using batch_detail::hex;
using batch_detail::named;

inline void validate(const mapped_tile& tile, const split_loop_count& count,
    const stagger_inputs& in, const stagger_registers& r) {
    using launch_detail::single_scalars;
    using batch_detail::no_overlap;
    using batch_detail::shape;
    std::vector<register_operand> live{tile.x.range, tile.y.range, tile.batch.range, count.remaining.range,
        count.original.range, in.tiles_x.range, in.increments[0].range, in.increments[1].range};
    single_scalars(live);
    single_scalars(std::array{in.packed.range, r.wrap_target.range});
    for (unsigned i=0;i<2;++i) {
        shape(in.reads[i].descriptor.range, operand_bank::scalar, 4, 4);
        shape(in.reads[i].shadow_limit.range, operand_bank::scalar, 2, 2);
        if (!in.reads[i].vector_coordinates) {
            const auto offsets=in.reads[i].scalar_offsets.range;
            if (!scalar_read_offset_width(offsets.width))
                throw std::invalid_argument("stagger scalar read offsets");
            shape(offsets, operand_bank::scalar, offsets.width);
            live.push_back(in.reads[i].scalar_offsets.range);
        }
        shape(r.wrap[i].range, operand_bank::scalar, 2, 2);
    }
    no_overlap(live, std::array<register_operand, 0>{});
    shape(r.setup_scratch, operand_bank::scalar, 4, 2);
    shape(r.loop_scratch, operand_bank::scalar, 2, 2);
    const std::array durable{r.wrap_target.range, r.wrap[0].range, r.wrap[1].range,
        in.reads[0].descriptor.range, in.reads[1].descriptor.range,
        in.reads[0].shadow_limit.range, in.reads[1].shadow_limit.range};
    no_overlap(durable, live);
    no_overlap(std::array{in.packed.range, r.setup_scratch}, durable);
    no_overlap(std::array{in.packed.range, r.setup_scratch}, live);
    no_overlap(std::array{r.loop_scratch}, durable);
    no_overlap(std::array{r.loop_scratch}, live);
    const auto& l=in.labels;
    launch_detail::require_labels({l.begin, l.end, l.mappings[0], l.mappings[1], l.mappings[2],
        l.mappings[3], l.mapped, l.negative[0], l.negative[1], l.multiply_done[0], l.multiply_done[1]});
    if (in.prefetch_depth!=2) throw std::invalid_argument("stagger traversal requires two global prefetch stages");
}

inline void select_start(writer& w, const mapped_tile& tile, const split_loop_count& count,
    const stagger_inputs& in, const stagger_registers& r) {
    const auto value=r.setup_scratch.part(0), mask=r.setup_scratch.part(1);
    const auto shift=r.setup_scratch.part(2), mapping=r.setup_scratch.part(3);
    const auto packed=named(in.packed), start=named(r.wrap_target);
    const auto& l=in.labels;
    w.op("", "s_and_b32", shift, packed, hex(0x1f00));
    w.op("", "s_lshr_b32", shift, shift, hex(8));
    w.op("", "s_and_b32", mapping, packed, hex(0xe000));
    if (in.decode==stagger_decode::preserve_packed) {
        w.op("init staggerU", "s_and_b32", value, packed, hex(0xff));
    } else {
        w.op("", "s_and_b32", packed, packed, hex(0xff));
        w.op("init staggerU", "s_mov_b32", value, packed);
    }
    w.label(l.begin);
    w.op("shift by StaggerUStride", "s_lshl_b32", mask, value, shift);
    w.op("loopCount >= current shift Count", "s_cmp_ge_u32", named(count.original), mask);
    w.op("jump to end", "s_cbranch_scc1", l.end);
    w.op("step down to smaller stagger", "s_lshr_b32", value, value, 1);
    w.op("jump to begin", "s_branch", l.begin);
    w.label(l.end);
    w.op("staggerU mask", "s_sub_u32", mask, value, 1);
    w.op("if current staggerU >= 1", "s_cmp_ge_u32", value, 1);
    w.op("set Mask", "s_cselect_b32", start, mask, 0);
    for (unsigned i=0;i<5;++i) {
        if (i!=0) w.label(l.mappings[i-1]);
        w.op("", "s_cmp_eq_u32", mapping, hex(i<<13));
        w.branch("s_cbranch_scc0", i==4 ? l.mapped : l.mappings[i]);
        if (i==0 || i==1)
            w.op("", "s_mov_b32", value, named(i==0 ? tile.x : tile.y));
        else if (i==3) {
            w.op("", "s_mul_i32", mask, named(in.tiles_x), named(tile.y));
            w.op("", "s_add_u32", value, value, mask);
            w.op("", "s_add_u32", value, value, named(tile.x));
        } else w.op("", "s_mov_b32", value, hex(-1));
        w.branch("s_branch", l.mapped);
    }
    w.label(l.mapped);
    w.op("Compute actual stagger start for this tile", "s_and_b32", start, start, value);
    w.op("shift by StaggerUStride", "s_lshl_b32", start, start, shift);
}

inline void update_descriptor(writer& w, const batch_read_registers& r, register_operand delta, symbolic_integer limit) {
    const auto d0=named(r.descriptor, 0, 1, true), d1=named(r.descriptor, 1);
    const auto l0=named(r.shadow_limit, 0, 1, true), l1=named(r.shadow_limit, 1);
    const auto lo=delta.part(0), hi=delta.part(1);
    w.op("gra SRD += inc(lower)", "s_add_u32", d0, d0, lo);
    w.op("gra SRD += inc(upper)", "s_addc_u32", d1, d1, hi);
    w.op("limit -= inc)", "s_sub_u32", l0, l0, lo);
    w.op("limit -= inc)", "s_subb_u32", l1, l1, hi);
    w.op("are we within 2^32?", "s_cmp_eq_u32", l1, 0);
    w.op("Move shadow to real if we are within 2^32", "s_cselect_b32", named(r.descriptor, 2), l0, limit);
}

inline void apply_start(writer& w, unsigned i, const split_loop_count& count, const stagger_inputs& in,
    const stagger_registers& r) {
    const auto delta=make_scalar_register_operand(register_index{r.setup_scratch.first}, register_count{2});
    const auto start=named(r.wrap_target), inc=named(in.increments[i], 0, 1, true);
    const auto wrap_lo=named(r.wrap[i], 0, 1, true), wrap_hi=named(r.wrap[i], 1);
    const auto remaining=named(count.remaining);
    w.block(std::string("addr += (StaggerUIter) * GlobalReadIncs")+(i==0 ? 'A' : 'B')+"+0");
    w.product(" stagger byte offset", delta, start, inc);
    w.op("Number of bytes accessed by the unroll loop", "s_mul_hi_u32", wrap_hi, remaining, inc);
    w.op("Number of bytes accessed by the unroll loop", "s_mul_i32", wrap_lo, remaining, inc);
    w.op("remove one iteration", "s_sub_u32", wrap_lo, inc, wrap_lo);
    w.op("remove one iteration", "s_subb_u32", wrap_hi, 0, wrap_hi);
    update_descriptor(w, in.reads[i], delta, in.buffer_limit);
}

enum class advance_site { first, main_loop, ordinary_no_load };

inline kernel_assembly advance(advance_site site, const split_loop_count& count, const stagger_inputs& in,
    const stagger_registers& r) {
    writer w;
    const bool first=site==advance_site::first;
    const auto delta=first ? make_scalar_register_operand(register_index{r.setup_scratch.first}, register_count{2}) : r.loop_scratch;
    const auto target=named(r.wrap_target), remaining=named(count.remaining);
    for (unsigned i=0;i<2;++i) {
        const char tensor=i==0 ? 'A' : 'B';
        if (i==1) {
            if (site==advance_site::ordinary_no_load) w.block("Global Read IncB");
            w.blank();
        }
        w.comment(std::string("global read inc ")+tensor+" loopL");
        if (first) {
            const auto compare=r.setup_scratch.part(2);
            w.op("remove pf(1)", "s_add_u32", compare, remaining, in.prefetch_depth-1);
            w.op("Is this wrapIter? (pf)", "s_cmp_eq_u32", target, compare);
        } else w.op("Is this the wrapIter?", "s_cmp_eq_u32", remaining, target);
        w.op("incLower <- ?", "s_cselect_b32", delta.part(0), named(r.wrap[i], 0, 1, true), named(in.increments[i], 0, 1, true));
        w.op("incUpper <- ?", "s_cselect_b32", delta.part(1), named(r.wrap[i], 1), 0);
        update_descriptor(w, in.reads[i], delta, in.buffer_limit);
    }
    if (first) w.blank();
    return std::move(w.assembly);
}

inline void restore_tail(writer& w, unsigned i, const stagger_inputs& in, const stagger_registers& r) {
    const auto delta=r.loop_scratch;
    const auto lo=delta.part(0), hi=delta.part(1);
    const auto inc=named(in.increments[i], 0, 1, true);
    const auto& l=in.labels;
    w.assembly.sections.emplace_back(reference_comment{std::string(" removeStagger ")+(i==0 ? 'A' : 'B'),
        reference_comment_style::line});
    w.op("", "s_sub_i32", lo, in.prefetch_depth+1, named(r.wrap_target));
    w.op("", "s_cmp_ge_i32", lo, 0);
    w.branch("s_cbranch_scc0", l.negative[i]);
    w.product("start offset S in bytes", delta, lo, inc);
    w.branch("s_branch", l.multiply_done[i]);
    w.label(l.negative[i]);
    w.op("", "s_abs_i32", lo, lo);
    w.product("start offset S in bytes", delta, lo, inc);
    w.op("", "s_xor_b32", lo, lo, hex(0xffffffff));
    w.op("", "s_xor_b32", hi, hi, hex(0xffffffff));
    w.op("", "s_add_u32", lo, lo, hex(1));
    w.op("", "s_addc_u32", hi, hi, 0);
    w.label(l.multiply_done[i]);
    w.op("S - WrapU", "s_sub_u32", lo, lo, named(r.wrap[i]));
    w.op("S - WrapU", "s_subb_u32", hi, hi, named(r.wrap[i], 1));
    update_descriptor(w, in.reads[i], delta, in.buffer_limit);
}

} // namespace stagger_detail

inline stagger_traversal emit_stagger_traversal(const mapped_tile& tile, const split_loop_count& count,
    const stagger_inputs& in, const stagger_registers& r) {
    using namespace stagger_detail;
    validate(tile, count, in, r);
    writer setup, tail;
    select_start(setup, tile, count, in, r);
    for (unsigned i=0;i<2;++i) apply_start(setup, i, count, in, r);
    const auto target=named(r.wrap_target);
    setup.op("Subtract (PGR-1); StaggerUIter now contains target iteration to wrap",
        "s_add_u32", target, target, in.prefetch_depth);
    tail.comment("remove stagger offsets for tail loop");
    for (unsigned i=0;i<2;++i) restore_tail(tail, i, in, r);
    tail.blank();
    return {std::move(setup.assembly), advance(advance_site::first, count, in, r),
        {advance(advance_site::main_loop, count, in, r), advance(advance_site::ordinary_no_load, count, in, r)},
        std::move(tail.assembly), r.wrap_target, count};
}

} // namespace tensilelite::codegen
