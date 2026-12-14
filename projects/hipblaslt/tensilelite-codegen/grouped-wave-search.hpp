// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "batch-transport.hpp"

#include <algorithm>
#include <bit>

namespace tensilelite::codegen {

struct grouped_wave_search {
    static constexpr unsigned lanes=64, rows=4, row_lanes=lanes/rows, chunks=5, max_chunks=6, dimension_words=4;
    static constexpr unsigned temporary_words=5;
    register_operand scratch; // Active dimension blocks followed by lane id, offset, count, prefix and temporary.
    std::array<unsigned, 2> macro_tile{32, 32};
    unsigned active_chunks=chunks;

    static constexpr unsigned scratch_words(unsigned active) { return active*dimension_words+temporary_words; }
};

struct grouped_wave_labels {
    std::string_view one, loop, loads_done, has_tile;
    std::array<std::string_view, grouped_wave_search::max_chunks> last, hit, select;
};

namespace grouped_wave_detail {

using batch_detail::writer;
using batch_detail::hex;
using batch_detail::named;
using shape=grouped_wave_search;

inline constexpr std::string_view product_mask_comment="mask ArgType domain (bits 8+ are internal flags)";

inline void validate(const kernel_entry_bindings& entry, const grouped_selection_registers& scalar,
    const grouped_labels& routes, const grouped_wave_search& wave, const grouped_wave_labels& labels) {
    if (!wave.active_chunks || wave.active_chunks>shape::max_chunks)
        throw std::invalid_argument("grouped wave chunk count exceeds scratch capacity or is zero");
    batch_detail::shape(wave.scratch, operand_bank::vector, shape::scratch_words(wave.active_chunks), shape::dimension_words);
    batch_detail::shape(entry.serial.range, operand_bank::vector, 1);
    grouped_detail::disjoint(wave.scratch, std::array{entry.serial.range});
    const auto remainder=scalar.remainder;
    if (remainder.first%2) throw std::invalid_argument("grouped wave mask must start at an even SGPR");
    const auto high=make_scalar_register_operand(register_index{remainder.first+1});
    high.validate();
    grouped_detail::disjoint(high, grouped_detail::live_entry(entry));
    grouped_detail::disjoint(high, std::array{scalar.walk_base, scalar.prefetched_dimensions, scalar.position,
        scalar.route, scalar.stride, scalar.walk_offset, scalar.cumulative, scalar.problem_tiles, scalar.tiles_n});
    for (auto tile:wave.macro_tile)
        if (!std::has_single_bit(tile)) throw std::invalid_argument("grouped wave tile must be a power of two");
    std::array<std::string_view, 4+3*shape::max_chunks> names{
        labels.one, labels.loop, labels.loads_done, labels.has_tile};
    std::copy(labels.last.begin(), labels.last.end(), names.begin()+4);
    std::copy(labels.hit.begin(), labels.hit.end(), names.begin()+4+shape::max_chunks);
    std::copy(labels.select.begin(), labels.select.end(), names.begin()+4+2*shape::max_chunks);
    const std::array route_names{routes.entry, routes.external_valid, routes.external_valid_end,
        routes.loop, routes.last, routes.found, routes.load_external, routes.load_end, routes.route_join};
    for (auto name:names) {
        if (name.empty() || std::count(names.begin(), names.end(), name)!=1)
            throw std::invalid_argument("invalid grouped wave search label");
        if (std::find(route_names.begin(), route_names.end(), name)!=route_names.end())
            throw std::invalid_argument("grouped wave search label also used by route: "+std::string(name));
    }
}

struct scratch {
    register_operand vectors, mask;
    unsigned active_chunks;
    unsigned staged_words() const { return active_chunks*shape::dimension_words; }
    register_operand lane() const { return vectors.part(staged_words()); }
    register_operand address() const { return vectors.part(staged_words()+1); }
    register_operand tiles() const { return vectors.part(staged_words()+2); }
    register_operand prefix() const { return vectors.part(staged_words()+3); }
    register_operand temporary() const { return vectors.part(staged_words()+4); }
    register_operand dimensions(unsigned chunk) const {
        return make_vector_register_operand(register_index{vectors.part(chunk*shape::dimension_words).first}, register_count{shape::dimension_words});
    }
};

inline void locate_chunk_lane(writer& w, const kernel_entry_bindings& e, const grouped_selection_registers& r,
    const scratch& vg, unsigned chunk) {
    const auto addr=vg.address();
    w.op("gemm index", "v_add_u32", addr, r.position, vg.lane());
    if (chunk) w.op("", "v_add_u32", addr, chunk*shape::lanes, addr);
    w.op("index < gemm count", "v_cmp_gt_u32", vg.mask, e.gemm_count, addr);
}

inline void prefetch_chunks(writer& w, const kernel_entry_bindings& e, const grouped_selection_registers& r,
    const scratch& vg, const grouped_wave_labels& l) {
    const auto addr=vg.address();
    for (unsigned chunk=0;chunk<vg.active_chunks;++chunk) {
        if (chunk) {
            w.op("", "s_add_u32", r.problem_tiles, r.position, chunk*shape::lanes);
            w.op("chunk "+std::to_string(chunk)+" past the last gemm?", "s_cmp_ge_u32", r.problem_tiles, e.gemm_count);
            w.branch("s_cbranch_scc1", l.loads_done);
        }
        locate_chunk_lane(w, e, r, vg, chunk);
        // Inactive lanes read a valid address, and are masked before counting tiles.
        w.op("out-of-range lanes read gemm 0", "v_cndmask_b32", addr, 0, addr, vg.mask);
        w.op("gemm index * arg stride", "v_mul_lo_u32", addr, addr, r.stride);
        w.op("+ offset of the first gemm", "v_add_u32", addr, r.walk_offset, addr);
        w.op("chunk "+std::to_string(chunk)+": load M, N, B, K", "global_load_dwordx4", vg.dimensions(chunk), addr, r.walk_base);
    }
    w.label(l.loads_done);
    w.op("", "s_waitcnt", std::string_view("vmcnt(0)"));
}

inline void count_tiles(writer& w, const kernel_entry_bindings& e, const grouped_selection_registers& r,
    const scratch& vg, const std::array<unsigned, 2>& macro_tile, unsigned chunk) {
    const auto dims=vg.dimensions(chunk);
    const auto ceil_tiles=[&](register_operand dst, register_operand rem, register_operand size, unsigned tile) {
        w.op("", "v_lshrrev_b32", dst, std::countr_zero(tile), size);
        w.op("", "v_and_b32", rem, tile-1, size);
        w.op("", "v_cmp_lt_u32", std::string_view("vcc"), 0, rem);
        w.op("ceil(size / MT)", "v_addc_co_u32", dst, std::string_view("vcc"), dst, 0, std::string_view("vcc"));
    };
    ceil_tiles(vg.tiles(), vg.temporary(), dims.part(0), macro_tile[0]);
    ceil_tiles(vg.temporary(), vg.address(), dims.part(1), macro_tile[1]);
    const auto count=vg.tiles();
    w.op("", "v_mul_lo_u32", count, count, vg.temporary());
    w.op("* batch", "v_mul_lo_u32", count, count, dims.part(2));
    w.op("Restore GSU", "s_and_b32", r.problem_tiles, named(e.gsu), hex(0xfff));
    w.op("* GSU", "v_mul_lo_u32", count, count, r.problem_tiles);
    w.op("out-of-range lanes own no tiles", "v_cndmask_b32", count, 0, count, vg.mask);
}

inline void inclusive_prefix(writer& w, const grouped_selection_registers& r, const scratch& vg) {
    const auto prefix=vg.prefix(), tmp=vg.temporary(), row_base=vg.address();
    w.comment("inclusive scan within each row of "+std::to_string(shape::row_lanes)+" lanes");
    w.op("", "v_mov_b32", prefix, vg.tiles());
    for (unsigned shift=1;shift<shape::row_lanes;shift*=2) {
        w.op("", "v_mov_b32", tmp, 0);
        w.op("VALU write -> DPP read", "s_nop", 1);
        w.op("", "v_mov_b32", tmp, prefix);
        auto& style=std::get<reference_instructions>(w.assembly.sections.back()).styles.back();
        style.modifier=reference_dpp_row_shift{shift};
        w.op("", "v_add_u32", prefix, prefix, tmp);
    }
    w.op("", "s_nop", 1);
    for (unsigned row=0;row<shape::rows;++row)
        w.op("row "+std::to_string(row)+" total", "v_readlane_b32", r.prefetched_dimensions.part(row), prefix,
            (row+1)*shape::row_lanes-1);
    w.op("", "s_nop", 4);
    for (unsigned row=0;row<shape::rows;++row) {
        const auto total=r.prefetched_dimensions.part(row);
        const auto prior=row ? r.prefetched_dimensions.part(row-1) : r.cumulative;
        w.op(row ? "tiles through row "+std::to_string(row) : "", "s_add_u32", total, total, prior);
    }
    w.op("tiles before this lane's row", "v_mov_b32", row_base, r.cumulative);
    for (unsigned row=0;row+1<shape::rows;++row) {
        w.op("", "v_mov_b32", tmp, r.prefetched_dimensions.part(row));
        w.op("", "v_cmp_lt_u32", vg.mask, (row+1)*shape::row_lanes-1, vg.lane());
        w.op("", "v_cndmask_b32", row_base, row_base, tmp, vg.mask);
    }
    w.op("inclusive tile prefix", "v_add_u32", prefix, prefix, row_base);
}

inline void check_chunks(writer& w, const kernel_entry_bindings& e, const grouped_selection_registers& r,
    const grouped_wave_search& config, const scratch& vg, const grouped_wave_labels& labels) {
    const auto flat=named(e.workgroups);
    for (unsigned chunk=0;chunk<vg.active_chunks;++chunk) {
        w.comment("chunk "+std::to_string(chunk));
        locate_chunk_lane(w, e, r, vg, chunk);
        count_tiles(w, e, r, vg, config.macro_tile, chunk);
        inclusive_prefix(w, r, vg);
        w.op("wg < prefix", "v_cmp_lt_u32", vg.mask, flat, vg.prefix());
        w.op("", "s_or_b32", r.problem_tiles, vg.mask.part(0), vg.mask.part(1));
        w.branch("s_cbranch_scc1", labels.hit[chunk]);
        w.op("", "s_mov_b32", r.cumulative, r.prefetched_dimensions.part(shape::rows-1));
        w.op("", "s_add_u32", r.problem_tiles, r.position, (chunk+1)*shape::lanes);
        w.op("last chunk?", "s_cmp_ge_u32", r.problem_tiles, e.gemm_count);
        w.branch("s_cbranch_scc1", labels.last[chunk]);
    }
}

inline void select_hits(writer& w, const grouped_selection_registers& r, const scratch& vg,
    const grouped_wave_labels& labels, std::string_view found) {
    const auto high=r.problem_tiles, first=r.tiles_n;
    for (unsigned chunk=0;chunk<vg.active_chunks;++chunk) {
        w.label(labels.last[chunk]);
        w.op("past the last tile of every gemm: no work", "s_endpgm");
        w.label(labels.hit[chunk]);
        w.op("ff1(cmp_hi)", "s_ff1_i32_b32", high, vg.mask.part(1));
        w.op("", "s_add_u32", high, high, 32);
        w.op("ff1(cmp_lo)", "s_ff1_i32_b32", first, vg.mask.part(0));
        w.op("", "s_cmp_eq_i32", first, -1);
        w.op("", "s_cselect_b32", first, high, first);
        w.label(labels.select[chunk]);
        for (unsigned i=0;i<shape::dimension_words;++i)
            w.op("", "v_readlane_b32", r.prefetched_dimensions.part(i), vg.dimensions(chunk).part(i), first);
        w.op("tiles of the gemm", "v_readlane_b32", r.problem_tiles, vg.tiles(), first);
        w.op("inclusive tile prefix", "v_readlane_b32", r.cumulative, vg.prefix(), first);
        w.op("", "s_add_u32", r.position, r.position, first);
        w.op("gemm index + 1", "s_add_u32", r.position, r.position, chunk*shape::lanes+1);
        w.op("", "s_nop", 4);
        w.branch("s_branch", found);
    }
}

} // namespace grouped_wave_detail

inline grouped_selection emit_grouped_wave_selection(const kernel_entry_bindings& entry, grouped_strides strides,
    const grouped_selection_registers& r, const grouped_labels& labels, const grouped_wave_search& config,
    const grouped_wave_labels& wave) {
    using namespace grouped_wave_detail;
    grouped_detail::validate_selection(entry, r, strides, labels);
    validate(entry, r, labels, config, wave);
    const scratch vg{config.scratch, make_scalar_register_operand(register_index{r.remainder.first}, register_count{2}), config.active_chunks};
    writer w;
    grouped_detail::begin_selection(w, entry, strides, r, labels, product_mask_comment);
    w.op("if gemm_count is 1?", "s_cmpk_eq_u32", entry.gemm_count, 1);
    w.op("one gemm: the scalar path below", "s_cbranch_scc1", wave.one);
    w.block("Grouped Gemm:: wave-parallel search, "+std::to_string(shape::lanes)+" gemms per chunk, "+
        std::to_string(vg.active_chunks)+" chunks per load");
    w.wait({});
    w.op("lane id", "v_and_b32", vg.lane(), shape::lanes-1, named(entry.serial));
    w.op("first gemm of the load", "s_mov_b32", r.position, 0);
    w.op("tiles before the chunk", "s_mov_b32", r.cumulative, 0);
    w.label(wave.loop);
    prefetch_chunks(w, entry, r, vg, wave);
    check_chunks(w, entry, r, config, vg, wave);
    w.op("", "s_add_u32", r.position, r.position, shape::lanes*vg.active_chunks);
    w.branch("s_branch", wave.loop);
    select_hits(w, r, vg, wave, labels.found);

    w.label(wave.one);
    w.block("Grouped Gemm:: prefetch 1 arg load");
    w.op("", "s_mov_b32", r.position, 1);
    w.op("", "s_mov_b32", r.cumulative, 0);
    w.op("", "s_load_dwordx4", r.prefetched_dimensions, r.walk_base, r.walk_offset);
    w.block("Grouped Gemm:: noLoadLoop");
    w.label(labels.last);
    grouped_detail::emit_group_tiles(w, entry, r, r.walk_base.part(0), config.macro_tile);
    w.op("wg < tiles of every gemm?", "s_cmp_lt_u32", named(entry.workgroups), r.cumulative);
    w.branch("s_cbranch_scc1", wave.has_tile);
    w.op("past the last tile of every gemm: no work", "s_endpgm");
    w.label(wave.has_tile);
    return grouped_detail::finish_selection(w, entry, strides, r, labels, product_mask_comment);
}

} // namespace tensilelite::codegen
