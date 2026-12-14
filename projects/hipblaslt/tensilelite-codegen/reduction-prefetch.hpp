// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-writer.hpp"

namespace tensilelite::codegen {

struct reduction_prefetch_labels {
    std::string_view shadow_init, last_iter, skip_long_branch;
    std::string_view skip_second_load, after_second_load;
    std::string_view open_loop, one_step, loop_end, loop_begin;
};

struct reduction_prefetch_registers {
    std::array<batch_read_registers, 2> reads;
    std::array<register_name, 2> local_write, local_read, staging;
    std::array<register_name, 2> a_values, b_values, b_high;
    register_name full_steps;
    register_operand branch_pc, branch_offset;
};

struct reduction_prefetch_layout {
    std::array<unsigned, 2> local_write_pitch;
    std::array<unsigned, 2> second_read_base;
    unsigned b_read_pitch, buffer_select_bit;
    std::array<unsigned, 2> step_elements{16, 512};
    std::array<unsigned, 2> tile{32, 32};
    unsigned workgroup_threads=256;
    bool emit_priority=true;
};

struct reduction_initial_prefetch {
    kernel_assembly first_load, shadow_entry;
};

struct reduction_prefetch {
    kernel_assembly first_load, shadow_entry, staging;
    accumulator_range accumulators;
};

namespace reduction_detail {

inline void require_shape(register_operand reg, operand_bank bank, unsigned width) {
    reg.validate();
    if (reg.bank!=bank || reg.width!=width)
        throw std::invalid_argument("reduction register shape");
}

inline void global_tile(writer& w, const std::array<batch_read_registers, 2>& reads,
    const std::array<register_name, 2>& staging) {
    for (unsigned i=0;i<reads.size();++i) {
        const auto& read=reads[i];
        require_shape(staging[i].range, operand_bank::vector, staging_width(read));
        require_shape(read.descriptor.range, operand_bank::scalar, 4);
        if (!read.vector_coordinates) {
            require_shape(read.lane_offset.range, operand_bank::vector, 1);
        }
        for (unsigned j=0;j<global_read_count(read);++j) input_load(w, read, staging[i], j);
    }
}

inline void local_write_tile(writer& w, const reduction_prefetch_registers& r, const reduction_prefetch_layout& layout) {
    for (unsigned i=0;i<r.reads.size();++i) {
        w.block(i==0 ? "local write a":"local write b");
        for (unsigned j=0;j<global_read_count(r.reads[i]);++j)
            input_lds_write(w, r.local_write[i], r.staging[i], i, j, layout.local_write_pitch[i], 0, r.reads[i]);
    }
}

inline void local_prefetch(writer& w, const reduction_prefetch_registers& r,
    const reduction_prefetch_layout& layout, unsigned phase) {
    const reduction_read_layout read{layout.step_elements, layout.second_read_base, layout.b_read_pitch, layout.tile};
    packed_local_reads(w, r.a_values[phase], r.b_values[phase], r.b_high[phase], r.local_read[0], r.local_read[1],
        read, phase, 0, phase ? "" : "local read prefetch b");
}

inline void render_prefetch_pool_release(writer& w, const reduction_prefetch_registers& r,
    accumulator_range accum) {
    const auto acc_end=accum.first+accum.width;
    const auto value_begin=r.a_values[0].range.first;
    const auto value_end=r.b_high[1].range.first+r.b_high[1].range.width;
    w.comment("initC: remove ValuC vgpr buffer [0...0) from pool");
    w.blank();
    w.comment("initC: remove acc vgpr buffer ["+std::to_string(accum.first)+"..."+
        std::to_string(acc_end)+") from pool");
    w.blank();
    w.comment("initC: remove ValuA/B vgpr buffer ["+std::to_string(value_begin)+"..."+
        std::to_string(value_end)+") from pool");
}

} // namespace reduction_detail

inline reduction_initial_prefetch emit_initial_reduction_prefetch(
    const std::array<batch_read_registers, 2>& reads, const std::array<register_name, 2>& staging,
    register_name full_steps, std::string_view shadow_label, bool emit_priority) {
    using namespace reduction_detail;
    require_shape(full_steps.range, operand_bank::scalar, 1);
    if (shadow_label.empty()) throw std::invalid_argument("missing prefetch zero-count exit");
    writer first, shadow;
    first.comment("local read addresses: init pointers a");
    first.block("localReadInitPointers");
    first.comment("local read addresses: init pointers b");
    first.block("localReadInitPointers");
    first.block("prefetch: global -> local");
    first.op("at last iteration?", "s_cmp_eq_u32", named(full_steps), 0);
    if (emit_priority) first.op("optimization store", "s_setprio", 0);
    first.op("skip to ShadowInitStart iter b/c numIter==0", "s_cbranch_scc1", shadow_label);
    global_tile(first, reads, staging);
    first.blank();
    shadow.label(shadow_label);
    shadow.op("alpha >= numSgprPreload, wait for kern args before", "s_nop", 1);
    return {std::move(first.assembly), std::move(shadow.assembly)};
}

inline reduction_prefetch emit_reduction_prefetch(const reduction_prefetch_registers& r,
    const reduction_prefetch_labels& labels, const reduction_prefetch_layout& layout, accumulator_range accum) {
    using namespace reduction_detail;
    if (accum.width!=4 || accum.first>prototype_register_bound-accum.width)
        throw std::invalid_argument("gfx950 prefetch accumulator range");
    for (unsigned input=0;input<2;++input) {
        const auto& read=r.reads[input];
        require_shape(read.descriptor.range, operand_bank::scalar, 4);
        if (!read.vector_coordinates) {
            require_shape(read.lane_offset.range, operand_bank::vector, 1);
        }
        require_shape(r.local_write[input].range, operand_bank::vector, 1);
        require_shape(r.local_read[input].range, operand_bank::vector, 1);
        require_shape(r.staging[input].range, operand_bank::vector, staging_width(read));
        require_shape(r.a_values[input].range, operand_bank::vector, 2);
        require_shape(r.b_values[input].range, operand_bank::vector, 2);
        require_shape(r.b_high[input].range, operand_bank::vector, 2);
    }
    require_shape(r.full_steps.range, operand_bank::scalar, 1);
    require_shape(r.branch_pc, operand_bank::scalar, 2);
    require_shape(r.branch_offset, operand_bank::scalar, 1);

    auto initial=emit_initial_reduction_prefetch(r.reads, r.staging, r.full_steps, labels.shadow_init, layout.emit_priority);
    writer staged;
    render_prefetch_pool_release(staged, r, accum);
    for (unsigned i=0;i<accum.width;++i)
        staged.op("initC", "v_accvgpr_write", "acc"+std::to_string(accum.first+i), 0);
    const auto count=named(r.full_steps);
    staged.op("at last iteration?", "s_cmp_eq_u32", count, 0);
    staged.block("after InitC, skip to end of prefetch last iter if numIter==0");
    staged.block(std::string(labels.last_iter));
    staged.op("Only branch on scc1", "s_cbranch_scc0", labels.skip_long_branch);
    staged.op("addr of next instr", "s_getpc_b64", r.branch_pc);
    staged.op("target branch offset", "s_add_i32", r.branch_offset, labels.last_iter, 4);
    staged.op("add target branch offset", "s_add_u32", r.branch_pc.part(0), r.branch_pc.part(0), r.branch_offset);
    staged.op("add high and carry", "s_addc_u32", r.branch_pc.part(1), r.branch_pc.part(1), 0);
    staged.op("branch to "+std::string(labels.last_iter), "s_setpc_b64", r.branch_pc);
    staged.label(labels.skip_long_branch);
    staged.op("wait for global read", "s_waitcnt", "vmcnt(0)");

    local_write_tile(staged, r, layout);
    for (unsigned input=0;input<2;++input) {
        staged.block(input==0 ? "local write swap a":"local write swap b");
        const auto address=named(r.local_write[input]);
        staged.op("swap Red Blk", "v_xor_b32", address, hex(layout.buffer_select_bit), address);
    }
    staged.op("PGR=2 but only 1 loop", "s_cmp_eq_u32", count, hex(1));
    staged.op("PGR=2 but only 1 loop", "s_cbranch_scc1", labels.skip_second_load);
    global_tile(staged, r.reads, r.staging);
    staged.op("jump to PGR=2 label", "s_branch", labels.after_second_load);
    staged.label(labels.skip_second_load);
    staged.label(labels.after_second_load);
    staged.op("0prefetch wait for local write", "s_waitcnt", "lgkmcnt(0)");
    lds_sync(staged, "LW to PLR, sync", layout.workgroup_threads);
    staged.block("local read prefetch a");
    local_prefetch(staged, r, layout, 0);
    for (unsigned input=0;input<2;++input) {
        staged.block(input==0 ? "local read inc a":"local read inc b");
        staged.comment("N/A, lro->"+std::to_string(layout.step_elements[input]));
        staged.comment("localReadDoCntA 1 localReadDoCntMXSA 0 localReadDoCntB 1 localReadDoCntMXSB 0 localReadDoCntM 0");
    }
    staged.blank();
    staged.assembly.sections.emplace_back(reference_banner{"Unrolled Loop(s) - Begin"});
    staged.label(labels.open_loop);
    staged.op("LoopCounterL == 1 (PGR>=2, not Suppress: single-loop -> toPGR1)", "s_cmp_eq_u32", count, hex(1));
    staged.op("PGR=2 but only 1 loop, toPGR1", "s_cbranch_scc1", labels.one_step);
    staged.op("LoopCounterL < EndCounter", "s_cmp_le_u32", count, hex(2));
    staged.op("do not enter LoopL", "s_cbranch_scc1", labels.loop_end);
    staged.assembly.sections.emplace_back(reference_alignment{16});
    staged.label(labels.loop_begin);
    staged.blank();
    staged.assembly.sections.emplace_back(reference_banner{"Unrolled Loop 1/1 - Begin"});
    staged.block("Begin Each Unroll: Check VGPR.checkin for INT8 LW");
    staged.block("iter 0 (reset local read pointers iteration)  (swap and reset local write pointers iteration)  (swap local read pointers iteration) ");
    staged.comment(" grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0 ");
    staged.comment(" numMfmaForLR:0, syncPlrMfmaIndex:1 ");
    staged.comment(" mfmaIndex:0 ");
    local_prefetch(staged, r, layout, 1);
    staged.blank();

    return {std::move(initial.first_load), std::move(initial.shadow_entry), std::move(staged.assembly), accum};
}

} // namespace tensilelite::codegen
