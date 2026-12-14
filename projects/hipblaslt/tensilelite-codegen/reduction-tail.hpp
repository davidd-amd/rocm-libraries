// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reduction-main-loop.hpp"

namespace tensilelite::codegen {

struct reduction_tail_bindings {
    std::array<batch_read_registers, 2> reads;
    std::array<register_name, 2> local_read, local_write;
    register_name loop_counter, original_loop_counter, size_l, serial;
    // Two MFMA operand pairs per input, live after tail staging is released.
    register_operand values_a, values_b, packed_b_high;
    register_operand lds_increment, mask, shift, lane_k, remaining_k, shifted;
    accumulator_range accumulator;
};

enum class tail_load_notes { omit, include_components };

struct reduction_tail_layout {
    reduction_read_layout local_reads{};
    std::array<unsigned, 2> local_write_pitch{544, 576};
    unsigned buffer_select_bit=0x2000, b_pad_interval=256;
    mfma_operand_suffix fp16_mfma_spelling=mfma_operand_suffix::separated_f16;
    tail_load_notes load_notes=tail_load_notes::omit;
};

namespace reduction_tail_detail {

using batch_detail::hex;
using batch_detail::named;
using reduction_detail::writer;
using reduction_detail::range;

inline constexpr std::array<std::string_view, 2> staging_bases{"vgprG2LA_BASE", "vgprG2LB_BASE"};
inline constexpr std::array<std::string_view, 2> staging_names{"vgprG2LA", "vgprG2LB"};
inline constexpr std::array<std::string_view, 3> lds_bases{
    "vgprValuA_X0_I0_BASE", "vgprValuB_X0_I0_BASE", "vgprValuB_X0_I0_D0_PACK"};
inline constexpr std::array<std::array<std::string_view, 2>, 3> lds_names{{
    {"vgprValuA_X0_I0", "vgprValuA_X1_I0"},
    {"vgprValuB_X0_I0", "vgprValuB_X1_I0"},
    {"vgprValuB_X0_I0_D1", "vgprValuB_X1_I0_D1"},
}};
inline constexpr std::string_view tail_begin="label_TailLoopBeginL", tail_skip="label_SkipTailLoopL";
inline constexpr std::string_view tail_skip_mask="label_TailLoop_SkipZeroOutMask_6";

inline void validate_counters(const reduction_tail_bindings& b) {
    for (const auto binding:{b.loop_counter, b.original_loop_counter}) {
        batch_detail::shape(binding.range, operand_bank::scalar, 1);
        if (binding.name.empty())
            throw std::invalid_argument("reduction requires named loop counters");
    }
    if (entry_detail::overlaps(b.loop_counter.range, b.original_loop_counter.range))
        throw std::invalid_argument("reduction loop counters overlap");
}

inline std::array<register_operand, 2> staging_ranges(const reduction_tail_bindings& b) {
    const auto a_width=reduction_detail::global_read_count(b.reads[0]);
    const auto b_width=reduction_detail::global_read_count(b.reads[1]);
    return {make_vector_register_operand(register_index{b.values_a.first}, register_count{a_width}), make_vector_register_operand(register_index{b.values_a.first+a_width}, register_count{b_width})};
}

inline void validate(const reduction_tail_bindings& b) {
    validate_counters(b);
    for (const auto reg:{b.values_a, b.values_b, b.packed_b_high})
        batch_detail::shape(reg, operand_bank::vector, 4, 2);
    for (const auto binding:{b.local_read[0], b.local_read[1], b.local_write[0], b.local_write[1], b.serial}) {
        batch_detail::shape(binding.range, operand_bank::vector, 1);
        if (binding.name.empty())
            throw std::invalid_argument("reduction requires named LDS addresses and serial");
    }
    batch_detail::shape(b.lds_increment, operand_bank::scalar, 1);
    batch_detail::shape(b.mask, operand_bank::scalar, 2, 2);
    batch_detail::shape(b.shift, operand_bank::scalar, 1);
    batch_detail::shape(b.size_l.range, operand_bank::scalar, 1);
    batch_detail::shape(b.lane_k, operand_bank::vector, 1);
    batch_detail::shape(b.remaining_k, operand_bank::vector, 1);
    batch_detail::shape(b.shifted, operand_bank::vector, 2, 2);
    if (b.size_l.name.empty() || b.accumulator.width!=4
        || b.accumulator.first%4 || b.accumulator.first>prototype_register_bound-4)
        throw std::invalid_argument("reduction tail size or accumulator shape");
    for (const auto& read:b.reads) {
        batch_detail::shape(read.descriptor.range, operand_bank::scalar, 4, 4);
        batch_detail::shape(read.lane_offset.range, operand_bank::vector, 1);
        if (read.vector_coordinates) throw std::invalid_argument("expected scalar tail offsets");
        (void)reduction_detail::global_read_count(read);
        if (read.descriptor.name.empty() || read.lane_offset.name.empty() || read.scalar_offsets.name.empty())
            throw std::invalid_argument("reduction requires named buffer load operands");
    }
    const std::array<register_operand, 0> empty{};
    const auto staging=staging_ranges(b);
    batch_detail::no_overlap(std::array{staging[0], staging[1], b.local_write[0].range, b.local_write[1].range,
        b.reads[0].lane_offset.range, b.reads[1].lane_offset.range},
        std::array{b.serial.range, b.local_read[0].range, b.local_read[1].range});
    batch_detail::no_overlap(std::array{b.values_a, b.values_b, b.packed_b_high, b.serial.range,
        b.local_read[0].range, b.local_read[1].range, b.lane_k, b.remaining_k, b.shifted}, empty);
    batch_detail::no_overlap(std::array{b.reads[0].descriptor.range, b.reads[1].descriptor.range,
        b.reads[0].scalar_offsets.range, b.reads[1].scalar_offsets.range}, empty);
    batch_detail::no_overlap(std::array{b.lds_increment, b.mask, b.shift},
        std::array{b.size_l.range, b.loop_counter.range, b.original_loop_counter.range});
    batch_detail::no_overlap(std::array{b.lds_increment, b.mask, b.shift},
        std::array{b.reads[0].scalar_offsets.range, b.reads[1].scalar_offsets.range});
}

inline reduction_operand_pairs mfma_operands(const reduction_tail_bindings& b, unsigned buffer) {
    return {
        {lds_names[0][buffer], make_vector_register_operand(register_index{b.values_a.part(buffer*2).first}, register_count{2})},
        {lds_names[1][buffer], make_vector_register_operand(register_index{b.values_b.part(buffer*2).first}, register_count{2})},
        {lds_names[2][buffer], make_vector_register_operand(register_index{b.packed_b_high.part(buffer*2).first}, register_count{2})},
    };
}

inline void tail_staging(writer& w, const std::array<register_operand, 2>& staging) {
    for (unsigned i=0;i<staging_bases.size();++i) {
        const auto value=staging[i];
        w.assembly.sections.emplace_back(reference_alias{staging_bases[i], value});
        w.assembly.sections.emplace_back(reference_alias{staging_names[i], register_offset{{staging_bases[i], value}, 0}});
    }
}

inline void lds_aliases(writer& w, const reduction_tail_bindings& b, bool release) {
    const std::array values{b.values_a, b.values_b, b.packed_b_high};
    for (unsigned i=0;i<lds_bases.size();++i) {
        if (release) {
            w.assembly.sections.emplace_back(reference_alias_undef{lds_bases[i]});
            for (const auto name:lds_names[i])
                w.assembly.sections.emplace_back(reference_alias_undef{name});
        } else {
            w.assembly.sections.emplace_back(reference_alias{lds_bases[i], values[i]});
            for (unsigned j=0;j<lds_names[i].size();++j)
                w.assembly.sections.emplace_back(reference_alias{lds_names[i][j],
                    register_offset{{lds_bases[i], values[i]}, j*2}});
        }
    }
}

inline void tail_global_reads(writer& w, register_name dest, const batch_read_registers& read, char tensor,
    tail_load_notes notes) {
    w.comment("Update M0 for DTLDS");
    w.block(std::string("Tail global read ")+tensor);
    const auto count=dest.range.width;
    for (unsigned i=0;i<count;++i) {
        const unsigned pair=i/2, half=(i%2)*(count/2);
        if (notes==tail_load_notes::include_components)
            w.comment("g2l="+std::to_string(pair)+", load component 0");
        auto staging=named(dest, pair, 1, true);
        std::get<symbolic_register>(staging.format).extra_offset=half;
        staging.value=dest.range.part(reduction_detail::d16_staging_index(i, count));
        const auto scalar_offset=i==0 ? batch_detail::operand(0) : named(read.scalar_offsets, i-1, 1, true);
        w.memory(reference_memory_offset{0, true}, "load one buffer value",
            half ? "buffer_load_short_d16_hi" : "buffer_load_short_d16",
            staging, named(read.lane_offset, 0, 1, true), named(read.descriptor, 0, 4), scalar_offset);
    }
}

inline void mask_tail_operands(writer& w, const reduction_tail_bindings& b, const reduction_operand_pairs& values) {
    const auto count=named(b.loop_counter);
    const auto lane=b.lane_k, remaining=b.remaining_k, mask=b.mask, shift=b.shift;
    const auto lane_index=std::to_string(lane.first);
    w.op("v"+lane_index+" = v["+std::string(b.serial.name)+"] % 64", "v_and_b32", lane, 63, named(b.serial));
    w.op(lane_index+" = "+lane_index+" / 16", "v_lshrrev_b32", lane, 4, lane);
    w.op("v"+lane_index+" = v"+lane_index+" * 4", "v_lshlrev_b32", lane, 2, lane);
    w.op("check K index >= Size L", "v_cmp_ge_i32", mask, lane, count);
    for (const auto value:{values.a, values.b})
        for (unsigned i=0;i<2;++i) {
            const auto word=range(value, i, 1, 3);
            w.op("set 0 if K_idx >= sizeL", "v_cndmask_b32", word, word, 0, mask);
        }
    w.op("get distance between size and k index", "v_sub_u32", remaining, count, lane);
    w.op("set partial 0 if distance less than input per thread", "v_cmp_lt_i32", mask, remaining, 4);
    w.op("if summation is multiple of 8, skip masking", "s_and_b32", shift, named(b.size_l), 7);
    w.op("", "s_cmp_eq_u32", shift, 0);
    w.op("skip mask", "s_cbranch_scc1", tail_skip_mask);
    w.op("get inputs for edge thread", "s_and_b32", shift, count, 3);
    w.op("use shift to fill 0 for outside element", "s_sub_u32", shift, 4, shift);
    w.op("use shift to fill 0 for outside element", "s_lshl_b32", shift, shift, 4);
    for (const auto value:{values.a, values.b}) {
        w.op("", "v_lshlrev_b64", b.shifted, shift, range(value, 0, 2, 3));
        for (unsigned i=0;i<2;++i) {
            const auto word=range(value, i, 1, 3);
            w.op("", "v_cndmask_b32", word, word, b.shifted.part(i), mask);
        }
    }
    w.label(tail_skip_mask);
}

} // namespace reduction_tail_detail

inline kernel_assembly emit_reduction_no_load(const reduction_tail_bindings& b, const reduction_tail_layout& layout={}) {
    using namespace reduction_tail_detail;
    validate(b);
    writer w;
    w.label("label_OptNLL_End");
    w.label("label_GSU_3");
    w.blank();
    w.assembly.sections.emplace_back(reference_banner{"Ord. NoLoadLoop - Begin"});
    for (unsigned i=0;i<2;++i) {
        w.blank();
        reduction_detail::schedule_iteration(w, i, " (last unrolled loop)");
        if (i==0) {
            reduction_detail::local_read_operands(w, mfma_operands(b, 1), b.local_read[0], b.local_read[1],
                1, 0, false, layout.local_reads);
            reduction_detail::priority(w, 3);
        }
        const auto state=i==0 ? reduction_detail::iteration_state::keep_prefetch
                              : reduction_detail::iteration_state::drain_pipeline;
        reduction_detail::compute_iteration(w, mfma_operands(b, i), b.accumulator, i, 0, i==0 ? 5:0, state,
            {}, matrix_layout_order::ba, true, layout.fp16_mfma_spelling);
    }
    w.label("label_toPGR1end_OrdNLL");
    w.label("label_PrefetchGlobalLastIterEnd");
    w.block("Tail: add ValuA/B vgpr buffer ["+std::to_string(b.values_a.first)+"..."+
            std::to_string(b.packed_b_high.first+b.packed_b_high.width)+") to pool");
    const auto staging=staging_ranges(b);
    const auto main_staging_first=b.packed_b_high.first+b.packed_b_high.width;
    w.block("Tail: add address/G2L vgpr ["+std::to_string(main_staging_first)+"..."+
        std::to_string(main_staging_first+staging[0].width+staging[1].width)+") to pool");
    w.blank();
    w.assembly.sections.emplace_back(reference_banner{"Tail Loop"});
    for (unsigned i=0;i<2;++i) {
        const auto address=named(b.local_write[i]);
        w.block(i==0 ? "local write reset offsets a":"local write reset offsets b");
        w.op("reset to Red", "v_and_b32", address, hex(0xf00000u|(layout.buffer_select_bit-1)), address);
    }
    w.comment("Check out VGPR (numG2LA,numG2LB,numG2LMXSA,numG2LMXSB,numG2LMetadata) = ("+
        std::to_string(staging[0].width)+","+std::to_string(staging[1].width)+",0,0,0)");
    tail_staging(w, staging);
    w.blank();
    return std::move(w.assembly);
}

inline kernel_assembly emit_reduction_tail_guard(const reduction_tail_bindings& b) {
    using namespace reduction_tail_detail;
    validate_counters(b);
    writer w;
    w.op("numIterL == 0", "s_cmp_eq_u32", named(b.loop_counter), 0);
    w.op("repurpose to count each localRead increment", "s_mov_b32", named(b.original_loop_counter), 0);
    w.op("skip to end of tail loop b/c numIter==0", "s_cbranch_scc1", tail_skip);
    w.blank();
    return std::move(w.assembly);
}

inline kernel_assembly emit_reduction_tail(const reduction_tail_bindings& b, const reduction_tail_layout& layout={}) {
    using namespace reduction_tail_detail;
    validate(b);
    writer w;
    const auto ranges=staging_ranges(b);
    const std::array staging{register_name{staging_names[0], ranges[0]}, register_name{staging_names[1], ranges[1]}};
    tail_global_reads(w, staging[0], b.reads[0], 'A', layout.load_notes);
    w.blank();
    tail_global_reads(w, staging[1], b.reads[1], 'B', layout.load_notes);
    w.op("2wait for global read", "s_waitcnt", "vmcnt(0)");
    w.assembly.sections.emplace_back(reference_comment{"Skip force waitcnt0", reference_comment_style::line});
    w.op("", "s_barrier");
    for (unsigned i=0;i<2;++i) {
        w.block(i==0 ? "local write a" : "local write b");
        for (unsigned j=0;j<staging[i].range.width;++j)
            reduction_detail::input_lds_write(w, b.local_write[i], staging[i], i, j, layout.local_write_pitch[i], 0, b.reads[i]);
    }
    w.block("Recalc local read offsets");
    w.wait("5wait for local write");
    w.assembly.sections.emplace_back(reference_comment{"Skip force waitcnt0", reference_comment_style::line});
    w.op("Tail loop LW->LR, sync LDS0", "s_barrier");
    for (unsigned i=0;i<staging_bases.size();++i) {
        w.assembly.sections.emplace_back(reference_alias_undef{staging_bases[i]});
        w.assembly.sections.emplace_back(reference_alias_undef{staging_names[i]});
    }
    lds_aliases(w, b, false);
    for (unsigned i=0;i<2;++i) {
        const auto read_address=named(b.local_read[i], 0, 1, true);
        w.block(i==0 ? "Tail: local read reset offsets a":"Tail: local read reset offsets b");
        w.block("localReadResetOffsets");
        w.comment("handled internally");
        w.op("reset Red,Blk -> Red", "v_and_b32", read_address, hex(layout.buffer_select_bit-1), read_address);
    }
    for (unsigned i=0;i<2;++i) {
        w.block(i==0 ? "Tail: local read init pointers a":"Tail: local read init pointers b");
        w.block("localReadInitPointers");
    }
    w.block("tail loop: macs");
    w.assembly.sections.emplace_back(reference_alignment{16});
    w.label(tail_begin);
    const auto values=mfma_operands(b, 0);
    reduction_detail::local_read_operands(w, values, b.local_read[0], b.local_read[1], 0, 0, true, layout.local_reads);
    for (unsigned i=0;i<2;++i) {
        const auto read_address=named(b.local_read[i], 0, 1, true);
        w.block(i==0 ? "local read inc a":"local read inc b");
        const auto bytes=layout.local_reads.step_bytes[i], raw_bytes=2*layout.local_reads.step_elements[i];
        if (i==1) w.comment("Adding additional "+std::to_string(bytes-raw_bytes)+
            " pad since cumulative inc has reached "+std::to_string(layout.b_pad_interval));
        w.op("inc", "s_mov_b32", b.lds_increment, bytes);
        w.op(i==0 ? "lrA += "+std::to_string(raw_bytes)+" (bpeDS)" :
             "lrB += "+std::to_string(raw_bytes)+" ((MT+PAD)*bpeDS)",
             "v_add_co_u32", read_address, "vcc", b.lds_increment, read_address);
    }
    w.wait("4wait for local read");
    reduction_detail::pack_b(w, values);
    mask_tail_operands(w, b, values);
    w.op("", "s_nop", 1);
    reduction_detail::mfma(w, values, b.accumulator, 2, {}, matrix_layout_order::ba, layout.fp16_mfma_spelling);
    w.block("closeLoop loopL finalLoop=1 tailLoop=1");
    const auto loop=named(b.loop_counter), original=named(b.original_loop_counter);
    w.op("dec counterL (tailLoop)", "s_sub_i32", loop, loop, hex(16));
    w.op("inc counterL", "s_add_u32", original, original, hex(16));
    w.op("counterL<=0", "s_cmp_le_i32", loop, hex(0));
    w.op("restart LoopL", "s_cbranch_scc0", tail_begin);
    w.label("label_TailLoopEndL");
    w.label(tail_skip);
    lds_aliases(w, b, true);
    w.block("Tail: add MISC Vgpr [0...6) to pool");
    return std::move(w.assembly);
}

} // namespace tensilelite::codegen
