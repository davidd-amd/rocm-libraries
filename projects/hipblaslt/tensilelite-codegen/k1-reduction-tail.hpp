// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "kernel-configuration.hpp"
#include "reduction-tail.hpp"

namespace tensilelite::codegen {

struct packed_tail_repair {
    register_name mapped_m, size_m, size_sum; // The tail also spells size L as sgprSizesSum+0.
    register_operand slot, odd_mask, tail_size, valid_bytes, attempts, predicate, last_mask;
    register_operand components; // Two packed destination words, reused from the later LDS pack buffer.
    std::array<std::string_view, 12> retired_read_aliases;
};

struct packed_tail_lds {
    unsigned a_write_step, b_read_pad, b_pad_interval;
};

namespace packed_tail_detail {

using reduction_tail_detail::writer;
using reduction_tail_detail::hex;
using reduction_tail_detail::named;
using reduction_tail_detail::range;
using reduction_tail_detail::staging_names;
using reduction_tail_detail::staging_bases;

inline void validate(const kernel_configuration& config, const reduction_tail_bindings& b,
    const packed_tail_repair& r) {
    using batch_detail::shape;
    if (!validate_configuration(config).empty() || config.global_read_width!=std::array{4u, 8u}
        || config.depth_u!=32 || config.workgroup.threads()!=config.wavefront
        || config.scalar_global_read_offsets || config.operand_order!=matrix_layout_order::ab)
        throw std::invalid_argument("unsupported packed single-wave reduction tail");
    reduction_tail_detail::validate_counters(b);
    for (const auto word:{r.mapped_m.range, r.size_m.range, r.size_sum.range, b.size_l.range}) shape(word, operand_bank::scalar, 1);
    if (r.size_sum.range.first!=b.size_l.range.first)
        throw std::invalid_argument("packed tail K aliases must name the same live SGPR");
    for (const auto word:{r.slot, r.tail_size, r.valid_bytes, r.attempts}) shape(word, operand_bank::scalar, 1);
    for (const auto pair:{r.odd_mask, r.predicate, r.last_mask}) shape(pair, operand_bank::scalar, 2, 2);
    shape(r.components, operand_bank::vector, 2);
    const std::array destinations{r.slot, r.odd_mask, r.tail_size, r.valid_bytes, r.attempts, r.predicate, r.last_mask};
    batch_detail::no_overlap(destinations, std::array{r.mapped_m.range, r.size_m.range, b.size_l.range});
    for (const auto values:{b.values_a, b.values_b, b.packed_b_high}) shape(values, operand_bank::vector, 4, 2);
    for (const auto address:{b.local_read[0], b.local_read[1], b.local_write[0], b.local_write[1], b.serial})
        shape(address.range, operand_bank::vector, 1);
    for (unsigned i=0;i<2;++i) {
        shape(b.reads[i].descriptor.range, operand_bank::scalar, 4, 4);
        shape(b.reads[i].lane_offset.range, operand_bank::vector, i==0 ? 2:1);
    }
}

inline void wide_reads(writer& w, const reduction_tail_bindings& b, const kernel_configuration& config) {
    const std::array stages{register_name{staging_names[0], b.values_a}, register_name{staging_names[1], b.values_b}};
    for (unsigned side=0;side<2;++side) {
        const auto& read=b.reads[side];
        const unsigned width=config.global_read_width[side]/2;
        const auto op=width==2 ? "buffer_load_dwordx2":"buffer_load_dwordx4";
        w.comment("Update M0 for DTLDS");
        w.block(side==0 ? "Tail global read A":"Tail global read B");
        for (unsigned i=0;i<read.lane_offset.range.width;++i)
            w.memory({0, true}, "G -> Reg 0_0_"+std::to_string(i)+"_0", op,
                range(stages[side], i*width, width), named(read.lane_offset, i, 1, true),
                named(read.descriptor, 0, 4), 0);
        w.blank();
    }
}

inline void bounds(writer& w, const kernel_configuration& config, const reduction_tail_bindings& b,
    const packed_tail_repair& r) {
    const auto slot=r.slot, k=r.tail_size, valid=r.valid_bytes, subtile=r.attempts;
    const auto high=r.odd_mask.part(0), k_tiles=r.last_mask.part(0);
    const auto macro=config.tile[0], width=config.global_read_width[0];
    constexpr std::string_view remain="Calculate the remaining dimension along I/J direction.";
    w.comment("find the last element location for a");
    w.assembly.sections.emplace_back(reference_comment{"Calculate SizeI % MacroTile0", reference_comment_style::line});
    w.op(std::string(remain), "s_mul_i32", slot, named(r.mapped_m), macro);
    w.op(std::string(remain), "s_sub_u32", slot, named(r.size_m), slot);
    w.op("In bytes", "s_mul_i32", slot, slot, 2);
    w.op("Calculate the remaining dimension along L direction.", "s_and_b32", k, named(b.size_l), config.depth_u-1);
    w.op("Divided by lsc("+std::to_string(config.depth_u)+")", "s_lshr_b32", k_tiles, k, hex(std::countr_zero(config.depth_u)));
    w.op("Calculate total number of valid elements.", "s_mul_hi_u32", high, slot, k);
    w.op("Calculate total number of valid elements.", "s_mul_i32", valid, slot, k);
    w.op("", "s_cmp_gt_u32", high, 0);
    w.op("If valid elements > max(U32), set the value to max", "s_cmov_b32", valid, hex(0xffffffff));
    w.op("sLoadTileIdx starts from 0", "s_sub_u32", k, named(r.size_m), 1);
    w.assembly.sections.emplace_back(reference_comment{"Calculate SizeI - 1 % MacroTile0", reference_comment_style::line});
    const auto text=[](register_operand reg) { return "s"+std::to_string(reg.first); };
    w.op(text(subtile)+" = "+text(k)+" / "+std::to_string(macro), "s_lshr_b32", subtile, k, std::countr_zero(macro));
    w.op(text(subtile)+" = "+text(k)+" % "+std::to_string(macro), "s_and_b32", subtile, macro-1, k);
    w.assembly.sections.emplace_back(reference_comment{"Calculate "+std::to_string(subtile.first)+" % (nlp * lsp)", reference_comment_style::line});
    w.op(text(slot)+" = "+text(subtile)+" / "+std::to_string(macro), "s_lshr_b32", slot, subtile, std::countr_zero(macro));
    w.op(text(slot)+" = "+text(subtile)+" % "+std::to_string(macro), "s_and_b32", slot, macro-1, subtile);
    w.op("Divide lsp to get the load tile index", "s_lshr_b32", slot, slot, hex(std::countr_zero(2*width)));
    w.op("Multiply nlc", "s_mul_i32", slot, slot, 1);
    w.op("", "s_add_i32", slot, slot, k_tiles);
    w.op("s"+std::to_string(k.first)+" = s["+std::string(r.size_sum.name)+"+0] % "+std::to_string(config.depth_u),
        "s_and_b32", k, config.depth_u-1, named(r.size_sum, 0, 1, true));
    w.op("sLoadNum = (SizesSum+0 mod DU) & glvw", "s_and_b32", k, k, width-1);
    w.op("", "s_and_b32", high, k, hex(1));
    w.block("find the last element location for b");
    w.op("Set loop count = 0", "s_mov_b32", subtile, 0);
}

inline void repair_a(writer& w, const reduction_tail_bindings& b, const packed_tail_repair& r) {
    const auto& read=b.reads[0];
    const register_name stage{staging_names[0], b.values_a};
    // Writer labels keep string views, so their storage must outlive the fragment.
    constexpr std::string_view labels[2][2][3]{
        {{"label_LOAD_A0", "label_LOAD_A0_K1", "label_LOAD_A0_K3"}, {"label_LOAD_A1", "label_LOAD_A1_K1", "label_LOAD_A1_K3"}},
        {{"label_MERGE_A0", "label_MERGE_A0_K1", "label_MERGE_A0_K3"}, {"label_MERGE_A1", "label_MERGE_A1_K1", "label_MERGE_A1_K3"}},
    };
    for (bool merge:{false, true}) {
        const std::string_view join=merge ? "label_CheckOtherLoadA":"label_MergeA";
        w.block(merge ? "merge single element for A":"load single element for A");
        w.label(merge ? "label_MergeA":"label_LoadA");
        w.op("Valid loading size per thread is multiples of 4 bytes", "s_cmp_eq_u32", r.odd_mask.part(0), 0);
        w.op(merge ? "Skip mergeing A":"Skip loading A", "s_cbranch_scc1", join);
        w.op("", "s_cmp_eq_u32", r.slot, 1);
        w.branch("s_cbranch_scc1", merge ? "label_MERGE_A1":"label_LOAD_A1");
        for (unsigned slot=0;slot<2;++slot) {
            w.label(labels[merge][slot][0]);
            for (unsigned word=0;word<2;++word) {
                const auto count=2*word+1;
                w.label(labels[merge][slot][word+1]);
                w.op("", "s_cmp_ge_u32", r.tail_size, count);
                w.branch("s_cbranch_scc0", join);
                if (merge) {
                    auto part=named(stage, 2*slot, 1, true);
                    std::get<symbolic_register>(part.format).extra_offset=word;
                    part.value=stage.range.part(2*slot+word);
                    w.op("", "s_waitcnt", "vmcnt(0)");
                    w.op("HasEccHalf: pack", "v_or_b32", part, part, r.components.part(word));
                } else {
                    w.comment("g2l="+std::to_string(2*slot)+", load component "+std::to_string(2*word));
                    w.memory({4*word, true}, "load one buffer value", "buffer_load_short_d16", r.components.part(word),
                        named(read.lane_offset, slot, 1, true), named(read.descriptor, 0, 4), 0);
                }
            }
            w.branch("s_branch", join);
        }
    }
}

inline void repair_retry(writer& w, const reduction_tail_bindings& b, const packed_tail_repair& r, const kernel_configuration& config) {
    const auto& read=b.reads[0];
    const auto odd=r.odd_mask.part(0), p=r.predicate, l=r.last_mask;
    const auto start=r.components.part(0), end=r.components.part(1);
    const unsigned bytes=2*config.global_read_width[0];
    w.block("reload loop for a: check if there's other load range need to be reloaded");
    w.label("label_CheckOtherLoadA");
    w.op("Noneed to load single element fo A?", "s_cmp_eq_u32", odd, 0);
    w.branch("s_cbranch_scc1", "label_TailGlobalLoadEnd");
    w.op("", "s_add_u32", r.attempts, r.attempts, 1);
    w.op("Have reloaded all subtiles?", "s_cmp_eq_u32", r.attempts, read.lane_offset.range.width);
    w.branch("s_cbranch_scc1", "label_TailGlobalLoadEnd");
    w.op("Check the upper subtile", "s_sub_i32", r.slot, r.slot, 1);
    w.op("", "s_cmp_lt_i32", r.slot, 0);
    w.op("Back to the last subtile", "s_cselect_b32", p.part(0), read.lane_offset.range.width, 0);
    w.op("If currently reload the first subtile,                                   check the last subtile next.", "s_add_i32", r.slot, r.slot, p.part(0));
    w.op("", "s_cmp_eq_u32", r.slot, 1);
    w.branch("s_cbranch_scc1", "label_A1");
    w.label("label_A0");
    w.op("", "v_mov_b32", start, named(read.lane_offset, 0, 1, true));
    w.branch("s_branch", "label_CheckAddrA");
    w.label("label_A1");
    w.op("", "v_mov_b32", start, named(read.lane_offset, 1, 1, true));
    w.label("label_CheckAddrA");
    w.op("sub prepad", "v_sub_u32", start, start, bytes);
    w.op("Calculate load range per thread", "v_add_u32", end, start, bytes-1);
    w.op("If loading start address < total valid bytes?", "v_cmp_lt_i32", p, start, r.valid_bytes);
    w.op("If loading end address >= total valid bytes?", "v_cmp_ge_i32", l, end, r.valid_bytes);
    for (unsigned i=0;i<2;++i)
        w.op(i==0 ? "Find threads which access the last element":"Find thread that access the last element",
            "s_and_b32", p.part(i), p.part(i), l.part(i));
    w.op("Find thread that access the last element", "s_add_u32", p.part(0), p.part(0), p.part(1));
    w.op("Have threads access the last element?", "s_cmp_lg_u32", p.part(0), 0);
    w.op("Reload A", "s_cbranch_scc1", std::string_view("label_LoadA"));
    w.block("reload loop for b: check if there's other load range need to be reloaded");
    w.label("label_CheckOtherLoadB");
    w.block("global read for tail done");
    w.label("label_TailGlobalLoadEnd");
}

inline void one_wave_barrier_note(writer& w, const kernel_configuration& config, std::string_view suffix={}) {
    w.assembly.sections.emplace_back(reference_comment{"Skip barrier: NumThreads="+
        std::to_string(config.workgroup.threads())+std::string(suffix), reference_comment_style::line});
}

inline void write_staging(writer& w, const reduction_tail_bindings& b, const kernel_configuration& config,
    const packed_tail_lds& lds) {
    const std::array stages{register_name{staging_names[0], b.values_a}, register_name{staging_names[1], b.values_b}};
    for (unsigned side=0;side<2;++side) {
        const unsigned width=config.global_read_width[side]/2;
        w.block(side==0 ? "local write a":"local write b");
        for (unsigned i=0;i<b.reads[side].lane_offset.range.width;++i) {
            const unsigned offset=i*lds.a_write_step;
            auto desc=std::string(side==0 ? "lwoA":"lwoB")+"_0_0_"+std::to_string(i)+"_0 = ";
            desc+= side==0 ? "(0*LSCA)*(MT0I+PAD) + ("+std::to_string(i)+"*LSPA)"
                           : "(0*LSCB) + (0*LSPB)(*MT1J+PAD)";
            w.memory({offset}, desc+" = "+std::to_string(offset)+" sync LDS0",
                width==2 ? "ds_write_b64":"ds_write_b128",
                named(b.local_write[side], 0, 1, true), range(stages[side], i*width, width));
        }
    }
}

inline void read_operands(writer& w, const reduction_tail_bindings& b, const reduction_operand_pairs& p,
    const kernel_configuration& config) {
    const auto comment=[&](unsigned component) {
        return "L -> Reg lro=0 swapByteOffset=0 ti="+std::to_string(config.tile[1])+
            " vIdx=0 eIdx=0 rIdx="+std::to_string(component)+" oIdx=0 buffer=0 iui=0 sync LDS0";
    };
    w.block("local read a");
    w.memory({0}, comment(0), "ds_read_b64", range(p.a, 0, 2), named(b.local_read[0], 0, 1, true));
    w.block("local read b");
    for (unsigned i=0;i<4;++i)
        w.memory({2*config.tile[1]*i}, comment(i), i%2 ? "ds_read_u16_d16_hi":"ds_read_u16",
            named(i%2 ? p.b_high:p.b, i/2, 1, true), named(b.local_read[1], 0, 1, true));
}

} // namespace packed_tail_detail

inline kernel_assembly emit_packed_tail_setup(const reduction_tail_bindings& b) {
    using namespace packed_tail_detail;
    writer w;
    w.block("Tail: add ValuA/B vgpr buffer ["+std::to_string(b.values_a.first)+"..."+
            std::to_string(b.packed_b_high.first+b.packed_b_high.width)+") to pool");
    w.block("Tail: add address/G2L vgpr [18...26) to pool");
    w.blank();
    w.assembly.sections.emplace_back(reference_banner{"Tail Loop"});
    for (unsigned i=0;i<2;++i) {
        const auto address=named(b.local_write[i]);
        w.block(i==0 ? "local write reset offsets a":"local write reset offsets b");
        w.op("reset to Red", "v_and_b32", address, hex(0xf00fff), address);
    }
    w.comment("Check out VGPR (numG2LA,numG2LB,numG2LMXSA,numG2LMXSB,numG2LMetadata) = (4,4,0,0,0)");
    reduction_tail_detail::tail_staging(w, {b.values_a, b.values_b});
    w.blank();
    return std::move(w.assembly);
}

inline kernel_assembly emit_packed_reduction_tail(const reduction_tail_bindings& b, const packed_tail_repair& repair,
    const packed_tail_lds& lds, const kernel_configuration& config) {
    using namespace packed_tail_detail;
    validate(config, b, repair);
    writer w;
    wide_reads(w, b, config);
    w.comment("release sgprs that will not be used");
    for (auto name:repair.retired_read_aliases) w.assembly.sections.emplace_back(reference_alias_undef{name});
    w.blank();
    bounds(w, config, b, repair);
    repair_a(w, b, repair);
    repair_retry(w, b, repair, config);
    w.op("2wait for global read", "s_waitcnt", "vmcnt(0)");
    one_wave_barrier_note(w, config);
    write_staging(w, b, config, lds);
    w.block("Recalc local read offsets");
    w.wait("5wait for local write");
    one_wave_barrier_note(w, config, "Tail loop LW->LR, sync LDS0");
    for (unsigned i=0;i<staging_bases.size();++i) {
        w.assembly.sections.emplace_back(reference_alias_undef{staging_bases[i]});
        w.assembly.sections.emplace_back(reference_alias_undef{staging_names[i]});
    }
    reduction_tail_detail::lds_aliases(w, b, false);
    for (unsigned i=0;i<2;++i) {
        w.block(i==0 ? "Tail: local read reset offsets a":"Tail: local read reset offsets b");
        w.block("localReadResetOffsets");
        w.comment("handled internally");
        const auto address=named(b.local_read[i], 0, 1, true);
        w.op("reset Red,Blk -> Red", "v_and_b32", address, hex(0xfff), address);
    }
    for (unsigned i=0;i<2;++i) {
        w.block(i==0 ? "Tail: local read init pointers a":"Tail: local read init pointers b");
        w.block("localReadInitPointers");
    }
    w.block("tail loop: macs");
    w.assembly.sections.emplace_back(reference_alignment{16});
    w.label(reduction_tail_detail::tail_begin);
    const auto p=reduction_tail_detail::mfma_operands(b, 0);
    read_operands(w, b, p, config);
    const unsigned a_inc=2*config.mfma.k, b_inc=2*config.mfma.k*config.tile[1];
    for (unsigned i=0;i<2;++i) {
        w.block(i==0 ? "local read inc a":"local read inc b");
        if (i) w.comment("Adding additional "+std::to_string(lds.b_read_pad)+
            " pad since cumulative inc has reached "+std::to_string(lds.b_pad_interval));
        w.op("inc", "s_mov_b32", b.lds_increment, i==0 ? a_inc:b_inc+lds.b_read_pad);
        const auto address=named(b.local_read[i], 0, 1, true);
        w.op(i==0 ? "lrA += "+std::to_string(a_inc)+" (bpeDS)"
                  : "lrB += "+std::to_string(b_inc)+" ((MT+PAD)*bpeDS)",
            "v_add_co_u32", address, "vcc", b.lds_increment, address);
    }
    w.wait("4wait for local read");
    reduction_detail::pack_b(w, p);
    reduction_tail_detail::mask_tail_operands(w, b, p);
    w.op("", "s_nop", 1);
    reduction_detail::mfma(w, p, b.accumulator, 2, config.mfma, config.operand_order);
    w.block("closeLoop loopL finalLoop=1 tailLoop=1");
    const auto loop=named(b.loop_counter), orig=named(b.original_loop_counter);
    w.op("dec counterL (tailLoop)", "s_sub_i32", loop, loop, hex(config.mfma.k));
    w.op("inc counterL", "s_add_u32", orig, orig, hex(config.mfma.k));
    w.op("counterL<=0", "s_cmp_le_i32", loop, hex(0));
    w.op("restart LoopL", "s_cbranch_scc0", reduction_tail_detail::tail_begin);
    w.label("label_TailLoopEndL");
    w.label(reduction_tail_detail::tail_skip);
    reduction_tail_detail::lds_aliases(w, b, true);
    w.block("Tail: add MISC Vgpr [0...6) to pool");
    w.block("Tail: add LocalReadAddrA Vgpr ["+std::to_string(b.local_read[0].range.first)+"..."+
        std::to_string(b.local_read[0].range.first+1)+") to pool");
    return std::move(w.assembly);
}

} // namespace tensilelite::codegen
