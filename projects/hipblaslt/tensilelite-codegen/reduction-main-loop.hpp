// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-writer.hpp"
#include "kernel-configuration.hpp"
#include "register-allocation.hpp"

#include <bit>

namespace tensilelite::codegen {

struct reduction_operand_pairs {
    register_name a, b, b_high; // Two VGPRs per range.
};

struct reduction_main_loop_registers {
    std::array<batch_read_registers, 2> reads; // A, B descriptor and offsets from batch setup.
    std::array<register_name, 2> write_address, read_address, staging; // A, B LDS addresses and d16 staging.
    std::array<reduction_operand_pairs, 2> operands; // X0, X1 pipeline buffers.
    register_name loop_counter, gsu, alpha, beta, m, n, k, tile_count_x, tile_count_y, mapped_x, mapped_y;
    register_operand split_scratch, edge_scratch; // One SGPR and one SGPR pair.
    mfma_shape mfma{};
    matrix_layout_order matrix_order=matrix_layout_order::ba;
    reduction_read_layout local_reads{};
    std::array<unsigned, 2> local_write_pitch{544, 576}, tile{32, 32};
    unsigned depth_u=32, workgroup_threads=256, buffer_select_bit=0x2000;
    bool emit_priority=true;
    mfma_operand_suffix fp16_mfma_spelling=mfma_operand_suffix::separated_f16;
};

struct reduction_main_loop_labels {
    std::string_view loop_begin, loop_end, to_pgr1, gsu_three, opt_nll_end, pgr1_end_opt_nll;
};

struct reduction_main_loop {
    kernel_assembly main, ordinary_no_load; // A/B read increments and stagger wrap go between these.
};

namespace reduction_detail {

inline void wait_count(writer& w, std::string_view counter, unsigned count, std::string comment) {
    const auto value=std::string(counter)+"("+std::to_string(count)+")";
    w.op(std::move(comment), "s_waitcnt", std::string_view(value));
}

inline void priority(writer& w, unsigned level) {
    w.op("store optimization", "s_setprio", level);
}

inline void pack_b(writer& w, const reduction_operand_pairs& p) {
    // The d16_hi LDS reads already placed each high half in bits 16–31.
    for (unsigned i=0;i<2;++i) {
        const auto low=named(p.b, i, 1, true);
        w.op("pack two half Vgpr to one Vgpr", "v_or_b32", low, low, named(p.b_high, i, 1, true));
    }
}

inline void mfma(writer& w, const reduction_operand_pairs& p, accumulator_range acc, unsigned extra_range_zeros=2,
    mfma_shape shape={}, matrix_layout_order order=matrix_layout_order::ba,
    mfma_operand_suffix suffix=mfma_operand_suffix::separated_f16) {
    if (acc.width!=4 || acc.first%4 || acc.first>prototype_register_bound-acc.width)
        throw std::invalid_argument("reduction MFMA accumulator range");
    const auto first=std::to_string(acc.first), last=std::to_string(acc.first+acc.width-1);
    const auto dest="acc["+first+":"+last+"]";
    const auto lhs=order==matrix_layout_order::ba ? p.b : p.a;
    const auto rhs=order==matrix_layout_order::ba ? p.a : p.b;
    w.op("left value = acc["+first+"+0:"+last+"+0]", mfma_opcode(shape, suffix),
        std::string_view(dest), range(lhs, 0, 2, extra_range_zeros), range(rhs, 0, 2, extra_range_zeros),
        std::string_view(dest));
}

inline void local_read_operands(writer& w, const reduction_operand_pairs& p, register_name read_a, register_name read_b,
    unsigned buffer, unsigned lds_bank, bool tail_markers=false, const reduction_read_layout& layout={}) {
    if (tail_markers) w.block("local read a");
    packed_local_reads(w, p.a, p.b, p.b_high, read_a, read_b, layout, buffer, lds_bank, tail_markers ? "local read b" : "");
}

inline unsigned scheduled_writes(const reduction_main_loop_registers& r) {
    return global_read_count(r.reads[0])+global_read_count(r.reads[1]);
}

inline void writes_and_loads(writer& w, const reduction_main_loop_registers& r, bool prefetch) {
    if (r.emit_priority) priority(w, 3);
    auto outstanding=scheduled_writes(r)-1;
    for (unsigned tensor=0;tensor<2;++tensor) {
        const auto& read=r.reads[tensor];
        for (unsigned i=0;i<global_read_count(read);++i) {
            w.comment("sched write - iter 0 writesPerItem=1");
            wait_count(w, "vmcnt", outstanding, "wait for global read before writing to local");
            input_lds_write(w, r.write_address[tensor], r.staging[tensor], tensor, i, r.local_write_pitch[tensor], prefetch ? 1 : 0, read);
            if (prefetch) input_load(w, read, r.staging[tensor], i);
            else if (outstanding) --outstanding;
        }
    }
}

inline void swap_buffers(writer& w, const reduction_main_loop_registers& r) {
    const auto swap=[&](std::string_view access, const auto& addresses) {
        for (unsigned i=0;i<2;++i) {
            w.block("local "+std::string(access)+" swap offsets "+char('a'+i));
            const auto vgpr=named(addresses[i]);
            w.op("swap Red Blk", "v_xor_b32", vgpr, hex(r.buffer_select_bit), vgpr);
        }
    };
    swap("write", r.write_address);
    swap("read", r.read_address);
    for (auto tensor:{"a", "b"}) {
        w.block("local read init pointers "+std::string(tensor));
        w.block("localReadInitPointers");
    }
}

enum class iteration_state { keep_prefetch, drain_pipeline };

inline void compute_iteration(writer& w, const reduction_operand_pairs& p, accumulator_range acc,
    unsigned iteration, unsigned writes, unsigned reads, iteration_state state=iteration_state::keep_prefetch,
    mfma_shape shape={}, matrix_layout_order order=matrix_layout_order::ba, bool emit_priority=true,
    mfma_operand_suffix suffix=mfma_operand_suffix::separated_f16) {
    auto text="wait for prior local read local write old=0, new="+std::to_string(writes+reads)+
        " newLW="+std::to_string(writes)+" newLR="+std::to_string(reads);
    if (iteration==0) text+=" for iteration == 0";
    // Preserve the writer's conservative four-bit wait limit for this schedule.
    wait_count(w, "lgkmcnt", std::min(writes+reads, 15u), std::move(text));
    w.comment("pack scheduling: packAIdx:0, packBIdx:2");
    pack_b(w, p);
    w.op("VALU packing writes to be consumed by matrix instruction", "s_nop", 1);
    mfma(w, p, acc, 2, shape, order, suffix);
    const bool next_read=state==iteration_state::keep_prefetch;
    if (next_read && emit_priority) priority(w, 0);
    w.comment("numPrefetchIter="+std::to_string(next_read ? iteration : 0));
    for (const auto tensor:{"A", "B"}) {
        const auto t=std::string(tensor);
        w.comment("dataAtIter"+t+"="+std::to_string(int(iteration)-1)+" numReadsIter"+t+"=1 skipReadsIter"+
            t+"="+(next_read ? "1" : "0")+" readsPerIter"+t+"="+(t=="A" ? "1" : "4"));
    }
}

inline void schedule_iteration(writer& w, unsigned iteration, std::string_view note={}) {
    const auto index=std::to_string(iteration);
    w.comment("iter "+index+std::string(note));
    w.comment(" grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0 ");
    w.comment(" numMfmaForLR:0, syncPlrMfmaIndex:1 ");
    w.comment(" mfmaIndex:"+index+" ");
}

inline void steady_iteration(writer& w, const reduction_main_loop_registers& r, accumulator_range acc, bool prefetch) {
    writes_and_loads(w, r, prefetch);
    swap_buffers(w, r);
    const auto writes=scheduled_writes(r);
    compute_iteration(w, r.operands[0], acc, 0, writes, 5, iteration_state::keep_prefetch,
        r.mfma, r.matrix_order, r.emit_priority, r.fp16_mfma_spelling);
    w.blank();
    schedule_iteration(w, 1);
    wait_count(w, "lgkmcnt", 0, "3wait for local write");
    lds_sync(w, prefetch ? "PGR, and wait until LW done to sync" : "noLoadLoop sync", r.workgroup_threads);
    local_read_operands(w, r.operands[0], r.read_address[0], r.read_address[1], 0, prefetch ? 1 : 0, false, r.local_reads);
    compute_iteration(w, r.operands[1], acc, 1, writes, 5, iteration_state::keep_prefetch,
        r.mfma, r.matrix_order, r.emit_priority, r.fp16_mfma_spelling);
}

inline void finish_main_loop(writer& w, const reduction_main_loop_registers& r, const reduction_main_loop_labels& l) {
    w.blank();
    w.assembly.sections.emplace_back(reference_banner{"Unrolled Loop - End"});
    w.block("closeLoop loopL finalLoop=1 tailLoop=0");
    const auto loop=named(r.loop_counter);
    w.op("dec counterL", "s_sub_u32", loop, loop, 1);
    w.op("counterL==2", "s_cmp_eq_i32", loop, hex(2));
    w.op("restart LoopL", "s_cbranch_scc0", l.loop_begin);
    w.label(l.loop_end);
    w.block("Before NLL: Check VGPR.checkin for INT8 LW");
    w.blank();
    w.assembly.sections.emplace_back(reference_banner{"Ord. NoGlobalLoadLoop_1 - Begin"});
    w.blank();
    schedule_iteration(w, 0,
        " (reset local read pointers iteration)  (swap and reset local write pointers iteration)"
        "  (swap local read pointers iteration) ");
    local_read_operands(w, r.operands[1], r.read_address[0], r.read_address[1], 1, 1, false, r.local_reads);
    w.block("Global Read IncA");
    w.blank();
}

inline void optimized_no_load_guard(writer& w, const reduction_main_loop_registers& r, const reduction_main_loop_labels& l) {
    w.label(l.to_pgr1);
    w.op("Restore GSU", "s_and_b32", r.split_scratch, named(r.gsu), hex(0xfff));
    w.op("GSU == 1 ?", "s_cmp_eq_u32", r.split_scratch, 1);
    w.op("branch if GSU != 1", "s_cbranch_scc0", l.gsu_three);
    w.blank();
    w.assembly.sections.emplace_back(reference_banner{"Opt. NoLoadLoop - Begin"});
    w.op("Beta == 0", "s_cmpk_eq_u32", named(r.beta), 0);
    w.op("Branch if Beta is not zero", "s_cbranch_scc0", l.opt_nll_end);
    w.blank();
    w.op("Alpha == 1.0 ?", "s_cmp_eq_u32", named(r.alpha), std::string_view("1.0"));
    w.op("branch if alpha != 1", "s_cbranch_scc0", l.opt_nll_end);
    w.blank();
    const auto rem=r.edge_scratch.part(0), last=r.edge_scratch.part(1);
    const auto sgpr=[](register_operand reg) {return "s"+std::to_string(reg.first);};
    const auto edge=[&](register_name size, register_name groups, register_name mapped, std::string_view axis, unsigned i) {
        const auto ordinal=std::to_string(i);
        const auto tile=std::to_string(r.tile[i]);
        w.block("Edge/NonEdge store path check ("+std::string(axis)+
            "): Size % "+tile+" > 0 -> Edge store; else -> NonEdge store");
        w.op(sgpr(rem)+" = s["+std::string(size.name)+"] % "+tile, "s_and_b32", rem, r.tile[i]-1, named(size));
        w.op("", "s_add_u32", last, hex(-1), named(groups));
        w.op("wg"+ordinal+" >= nwg"+ordinal+(i==0 ? "-1 ?" : "-1"), "s_cmp_ge_u32", named(mapped), last);
        w.op("set rem", "s_cselect_b32", rem, rem, 0);
        w.op("rem > 0", "s_cmpk_gt_u32", rem, 0);
        w.op("jump if edges required", "s_cbranch_scc1", l.opt_nll_end);
    };
    edge(r.m, r.tile_count_x, r.mapped_x, "M", 0);
    edge(r.n, r.tile_count_y, r.mapped_y, "N (isSize1)", 1);
    w.blank();
    w.op(sgpr(last)+" = s["+std::string(r.k.name)+"+0] % "+std::to_string(r.depth_u),
        "s_and_b32", last, r.depth_u-1, named(r.k, 0, 1, true));
    w.op("numIterL == 0", "s_cmp_eq_u32", last, 0);
    w.op("skip if tail loop required", "s_cbranch_scc0", l.opt_nll_end);
}

inline void drain_prefetched_loop(writer& w, const reduction_main_loop_registers& r, accumulator_range acc) {
    w.blank();
    schedule_iteration(w, 0, " (last unrolled loop)");
    local_read_operands(w, r.operands[1], r.read_address[0], r.read_address[1], 1, 0, false, r.local_reads);
    if (r.emit_priority) priority(w, 3);
    compute_iteration(w, r.operands[0], acc, 0, 0, 5, iteration_state::keep_prefetch,
        r.mfma, r.matrix_order, r.emit_priority, r.fp16_mfma_spelling);
    w.blank();
    schedule_iteration(w, 1, " (last unrolled loop)");
    compute_iteration(w, r.operands[1], acc, 1, 0, 0, iteration_state::drain_pipeline,
        r.mfma, r.matrix_order, r.emit_priority, r.fp16_mfma_spelling);
}

inline void optimized_no_load(writer& w, const reduction_main_loop_registers& r, const reduction_main_loop_labels& l,
    accumulator_range acc) {
    optimized_no_load_guard(w, r, l);
    drain_prefetched_loop(w, r, acc);
    w.label(l.pgr1_end_opt_nll);
}

inline void validate_main_loop(const reduction_main_loop_registers& r, const reduction_main_loop_labels& l) {
    using batch_detail::shape;
    using batch_detail::no_overlap;
    if (!std::has_single_bit(r.depth_u) || !std::has_single_bit(r.tile[0]) || !std::has_single_bit(r.tile[1]))
        throw std::invalid_argument("reduction guards require power-of-two dimensions");
    const std::array scalar_live{r.loop_counter.range, r.gsu.range, r.alpha.range, r.beta.range, r.m.range, r.n.range,
        r.k.range, r.tile_count_x.range, r.tile_count_y.range, r.mapped_x.range, r.mapped_y.range};
    for (const auto reg:scalar_live) shape(reg, operand_bank::scalar, 1);
    shape(r.split_scratch, operand_bank::scalar, 1);
    shape(r.edge_scratch, operand_bank::scalar, 2);
    // The split check completes before the edge checks can reuse its scratch.
    no_overlap(std::array{r.split_scratch}, scalar_live);
    no_overlap(std::array{r.edge_scratch}, scalar_live);
    for (unsigned i=0;i<2;++i) {
        shape(r.write_address[i].range, operand_bank::vector, 1);
        shape(r.read_address[i].range, operand_bank::vector, 1);
        shape(r.staging[i].range, operand_bank::vector, staging_width(r.reads[i]));
        shape(r.reads[i].descriptor.range, operand_bank::scalar, 4, 4);
        if (!r.reads[i].vector_coordinates) {
            shape(r.reads[i].lane_offset.range, operand_bank::vector, 1);
            no_overlap(std::array{r.edge_scratch, r.split_scratch},
                std::array{r.reads[i].scalar_offsets.range});
        }
        for (auto p:{r.operands[i].a, r.operands[i].b, r.operands[i].b_high}) shape(p.range, operand_bank::vector, 2);
    }
    no_overlap(std::array{r.write_address[0].range, r.write_address[1].range, r.read_address[0].range,
        r.read_address[1].range, r.staging[0].range, r.staging[1].range, r.operands[0].a.range,
        r.operands[0].b.range, r.operands[0].b_high.range, r.operands[1].a.range, r.operands[1].b.range,
        r.operands[1].b_high.range}, std::array{r.reads[0].lane_offset.range, r.reads[1].lane_offset.range});
    for (const auto label:{l.loop_begin, l.loop_end, l.to_pgr1, l.gsu_three, l.opt_nll_end, l.pgr1_end_opt_nll})
        if (label.empty()) throw std::invalid_argument("empty reduction main loop label");
}

} // namespace reduction_detail

inline reduction_main_loop emit_reduction_main_loop(const reduction_main_loop_registers& r, const reduction_main_loop_labels& l,
    accumulator_range accumulators) {
    using namespace reduction_detail;
    validate_main_loop(r, l);
    writer main, no_load;
    steady_iteration(main, r, accumulators, true);
    finish_main_loop(main, r, l);
    steady_iteration(no_load, r, accumulators, false);
    optimized_no_load(no_load, r, l, accumulators);
    return {std::move(main.assembly), std::move(no_load.assembly)};
}

} // namespace tensilelite::codegen
