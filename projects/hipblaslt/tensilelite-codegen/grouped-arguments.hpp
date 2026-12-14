// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "host-argument-policy.hpp"
#include "kernel-entry.hpp"

#include <bit>
#include <optional>

#include <span>

namespace tensilelite::codegen {

struct packed_record_layout {
    static constexpr unsigned table_entry_bytes=sizeof(std::uint32_t);
    argument_layout<25> fields;
    // There is no padding between records, even though Layout also tracks
    // the padded size for use in an ordinary launch argument segment.
    constexpr unsigned record_bytes() const { return fields.payload_bytes; }
};

struct grouped_strides {
    unsigned packed, external;
};

struct grouped_labels {
    std::string_view entry, external_valid, external_valid_end;
    std::string_view loop, last, found, load_external, load_end, route_join;
};

struct grouped_scalar_selection_policy {
    argument_type_bit_layout argument_bits = argument_type_bit_layout::tdm_wave_id;
    std::optional<std::string_view> has_tile = std::nullopt;
};

struct grouped_selection_registers {
    // All roles are disjoint scalar registers, except for the intentional
    // reuse of the (even aligned) walk base: its low half becomes split
    // scratch in the final iteration and then the prior workgroup count;
    // its high half becomes the selected problem index.
    register_operand walk_base, prefetched_dimensions; // 2 and 4 dwords, respectively.
    register_operand position, route, stride, walk_offset, cumulative, problem_tiles, tiles_n, remainder;
};

struct grouped_selection {
    kernel_assembly instructions;
    kernel_entry_bindings entry;
    grouped_strides strides;
    grouped_labels labels;
    register_operand problem_index, local_workgroup, dimensions;
    register_name table_base; // An external route uses this as its array base.
};

struct routed_argument_fields {
    // Dimensions and coefficients are scalars. Matrix pointers are even
    // aligned scalar pairs. Each stride range holds two independent dwords.
    register_operand m, n, batch, k;
    register_operand a, b, c, d;
    register_operand stride_a, stride_b, stride_c, stride_d;
    register_operand alpha, beta;
};

struct pointer_array_offset_table {
    // The ordinary route has already advanced past its launch header.
    // Load each offset into scratch immediately before applying it.
    register_name argument_base;
    argument_slot d, c, a, b;
};

struct routed_grouped_problem {
    // The load path overwrites the index with index * record_stride. This
    // binding holds the 32-bit displacement from the first record; the
    // selected address pair has already advanced past any table prefix.
    register_operand record_displacement;
    unsigned record_stride;
    register_operand local_workgroup;
    register_name record_base;
};

struct routed_arguments {
    // The route's own load block; compose it after the selection block
    // when that route has one. Producers do not emit a wait for these loads.
    kernel_assembly instructions;
    argument_form form;
    routed_argument_fields fields;
    std::optional<routed_grouped_problem> grouped;
    std::optional<pointer_array_offset_table> pointer_array_offsets;
};

struct packed_load_registers {
    // The four dimensions alias the selection results and stay live. The
    // other destinations are disjoint from each other and live entry state.
    // The selected index serves as offset scratch; no new scratch is needed.
    routed_argument_fields fields;
};

namespace grouped_detail {

inline constexpr std::array dimensions{
    launch_argument{"SizesFree0", argument_type::u32}, launch_argument{"SizesFree1", argument_type::u32},
    launch_argument{"SizesFree2", argument_type::u32}, launch_argument{"SizesSum0", argument_type::u32}
};

struct packed_field {
    std::string_view name;
    unsigned dwords;
    register_operand routed_argument_fields::*binding=nullptr;
    // A stride pair binds once, at its first dword; the next slot reuses it.
    unsigned binding_dwords=dwords;
};

inline constexpr std::array packed_fields{
    packed_field{"A", 2, &routed_argument_fields::a}, packed_field{"B", 2, &routed_argument_fields::b},
    packed_field{"strideA0", 1, &routed_argument_fields::stride_a, 2}, packed_field{"strideA1", 1},
    packed_field{"strideB0", 1, &routed_argument_fields::stride_b, 2}, packed_field{"strideB1", 1},
    packed_field{"alpha", 1, &routed_argument_fields::alpha}, packed_field{"beta", 1, &routed_argument_fields::beta},
    packed_field{"D", 2, &routed_argument_fields::d}, packed_field{"C", 2, &routed_argument_fields::c},
    packed_field{"strideD0", 1, &routed_argument_fields::stride_d, 2}, packed_field{"strideD1", 1},
    packed_field{"strideC0", 1, &routed_argument_fields::stride_c, 2}, packed_field{"strideC1", 1}
};

constexpr void validate_layout(const packed_record_layout& layout) {
    validate_argument_layout(layout.fields);
    unsigned offset=0;
    for (const auto& field:dimensions) {
        const auto slot=layout.fields.find(field.name);
        if (slot.offset!=offset || slot.argument.type!=field.type)
            throw std::invalid_argument("grouped dimensions must occupy the record prefix");
        offset+=sizeof(std::uint32_t);
    }
    for (const auto& field:packed_fields) {
        const auto slot=layout.fields.find(field.name);
        if (slot.offset!=offset || bytes(slot.argument.type)!=sizeof(std::uint32_t)*field.dwords)
            throw std::invalid_argument("packed fields must fit the two contiguous load ranges");
        offset+=bytes(slot.argument.type);
    }
}

inline auto live_entry(const kernel_entry_bindings& entry) {
    return std::array{entry.argument_base.range, entry.workgroups.range, entry.gemm_count,
        entry.arg_type.range, entry.gsu.range, entry.stagger.range, entry.wgm.range};
}

inline void disjoint(register_operand reg, const auto& live) {
    for (const auto other:live)
        if (entry_detail::overlaps(reg, other)) throw std::invalid_argument("grouped scalar roles overlap");
}

inline void validate_selection(const kernel_entry_bindings& entry,
    const grouped_selection_registers& r, grouped_strides strides, const grouped_labels& l) {
    const auto live=live_entry(entry);
    const std::array widths{2u, 3u, 1u, 1u, 1u, 1u, 1u};
    const std::array writes{r.walk_base, r.prefetched_dimensions, r.position, r.route,
        r.stride, r.walk_offset, r.cumulative, r.problem_tiles, r.tiles_n, r.remainder};
    for (std::size_t i=0;i<live.size();++i) {
        entry_detail::scalar(live[i], widths[i]);
        disjoint(live[i], std::span(live).first(i));
    }
    for (std::size_t i=0;i<writes.size();++i) {
        entry_detail::scalar(writes[i], i==0 ? 2 : i==1 ? 4 : 1);
        disjoint(writes[i], live);
        disjoint(writes[i], std::span(writes).first(i));
    }
    if (entry.argument_base.range.first%2 || r.walk_base.first%2 || r.prefetched_dimensions.first%4)
        throw std::invalid_argument("grouped register range alignment");
    for (const auto stride:{strides.packed, strides.external})
        if (stride<16 || stride%packed_record_layout::table_entry_bytes)
            throw std::invalid_argument("grouped record stride");
    std::array labels{l.entry, l.external_valid, l.external_valid_end, l.loop, l.last,
        l.found, l.load_external, l.load_end, l.route_join};
    std::sort(labels.begin(), labels.end());
    if (labels.front().empty() || std::adjacent_find(labels.begin(), labels.end())!=labels.end())
        throw std::invalid_argument("grouped route labels must be nonempty and distinct");
}

inline std::string scalar_comment(register_operand dest, register_operand source, std::string_view op, unsigned tile) {
    return "s"+std::to_string(dest.first)+" = s"+std::to_string(source.first)+std::string(op)+std::to_string(tile);
}

inline void emit_group_tiles(entry_detail::writer& w, const kernel_entry_bindings& entry,
    const grouped_selection_registers& r, register_operand split, std::array<unsigned, 2> tile) {
    const auto m=r.prefetched_dimensions.part(0), n=r.prefetched_dimensions.part(1);
    w.wait({});
    const auto ceil_tiles=[&](register_operand tiles, register_operand extent, unsigned width) {
        w.instruction("s_lshr_b32", {tiles, extent, std::int64_t(std::countr_zero(width))}, {}, scalar_comment(tiles, extent, " / ", width));
        // AND sets SCC iff the remainder is nonzero. The add consumes it.
        w.instruction("s_and_b32", {r.remainder, std::int64_t(width-1), extent}, {}, scalar_comment(r.remainder, extent, " % ", width));
        w.instruction("s_addc_u32", {tiles, tiles, 0L});
    };
    ceil_tiles(r.problem_tiles, m, tile[0]);
    ceil_tiles(r.tiles_n, n, tile[1]);
    w.instruction("s_mul_i32", {r.problem_tiles, r.problem_tiles, r.tiles_n});
    w.instruction("s_mul_i32", {r.problem_tiles, r.problem_tiles, r.prefetched_dimensions.part(2)});
    w.instruction("s_and_b32", {split, entry.gsu.range, 0xfffL},
        {{}, entry_detail::named(entry.gsu), integer_style::hexadecimal}, "Restore GSU");
    w.instruction("s_mul_i32", {r.problem_tiles, r.problem_tiles, split});
    w.instruction("s_add_u32", {r.cumulative, r.cumulative, r.problem_tiles});
}

inline constexpr std::string_view historical_mask_comment="mask ArgType domain (bits 8+ = TDM wave id)";
inline constexpr std::string_view product_mask_comment="mask ArgType domain (bits 8+ are internal flags)";

inline void guard_surplus_workgroup(entry_detail::writer& w, register_name grid, register_operand total,
    std::string_view has_tile) {
    w.instruction("s_cmp_lt_u32", {grid.range.part(0), total}, {entry_detail::named(grid), {}},
        "wg < tiles of every gemm?");
    w.branch("s_cbranch_scc1", has_tile);
    w.instruction("s_endpgm", {}, {}, "past the last tile of every gemm: no work");
    w.label(has_tile);
}

inline void route_external(entry_detail::writer& w, register_operand route, register_name arg_type,
    std::string_view label, std::string_view mask_comment=historical_mask_comment) {
    w.comment("Check if custom structure pointer is null");
    w.instruction("s_and_b32", {route, arg_type.range, 0xffL}, {{}, entry_detail::named(arg_type), integer_style::hexadecimal},
        std::string(mask_comment));
    w.instruction("s_cmp_eq_u32", {route, 2L}, {}, "ArgType == 2 ?");
    w.instruction("s_cbranch_scc1", {std::string(label)}, {}, "branch if ArgType == 2");
}

inline void begin_selection(entry_detail::writer& w, const kernel_entry_bindings& entry,
    grouped_strides strides, const grouped_selection_registers& r, const grouped_labels& l,
    std::string_view mask_comment) {
    const auto base=entry.argument_base;
    const auto count=entry.gemm_count;
    const auto table_bytes=std::int64_t(packed_record_layout::table_entry_bytes);
    const auto set_base=[&] { w.instruction("s_mov_b64", {r.walk_base, base.range},
        {{}, entry_detail::named(base)}); };
    w.label(l.entry);
    w.blank();
    route_external(w, r.route, entry.arg_type, l.external_valid, mask_comment);
    w.instruction("s_mov_b32", {r.stride, std::int64_t(strides.packed)}, {}, "KernArgAddressOffset");
    w.instruction("s_mul_i32", {r.walk_offset, count, table_bytes});
    set_base();
    w.branch("s_branch", l.external_valid_end);
    w.label(l.external_valid);
    w.instruction("s_mov_b32", {r.stride, std::int64_t(strides.external)});
    w.instruction("s_mov_b32", {r.walk_offset, 0L});
    set_base();
    w.label(l.external_valid_end);
}

inline grouped_selection finish_selection(entry_detail::writer& w, const kernel_entry_bindings& entry,
    grouped_strides strides, const grouped_selection_registers& r, const grouped_labels& l,
    std::string_view mask_comment) {
    const auto base=entry.argument_base, workgroups=entry.workgroups;
    const auto flat=workgroups.range.part(0), index=r.walk_base.part(1), prior=r.walk_base.part(0);
    w.block("Grouped Gemm:: gemmIndex found");
    w.label(l.found);
    w.instruction("s_sub_u32", {index, r.position, 1L});
    w.instruction("s_sub_u32", {prior, r.cumulative, r.problem_tiles});
    w.instruction("s_sub_u32", {flat, flat, prior}, {entry_detail::named(workgroups), entry_detail::named(workgroups), {}});
    route_external(w, r.route, entry.arg_type, l.load_external, mask_comment);
    w.blank();
    return {std::move(w.assembly), entry, strides, l, index, flat, r.prefetched_dimensions, base};
}

inline void binding(register_operand actual, register_operand expected) {
    entry_detail::scalar(actual, expected.width);
    if (actual.first!=expected.first) throw std::invalid_argument("packed destination is not in its load range");
}

} // namespace grouped_detail

// A grouped launch has at least one record. Individual records may be empty.
// The optional final guard ends surplus workgroups before any argument loads
// for the selected record. The prefetch reads dimensions, not table entries.
inline grouped_selection emit_grouped_selection(const kernel_entry_bindings& entry,
    grouped_strides strides, const grouped_selection_registers& r, const grouped_labels& l,
    std::array<unsigned, 2> tile={32, 32}, grouped_scalar_selection_policy policy={}) {
    using namespace grouped_detail;
    if (!std::has_single_bit(tile[0]) || !std::has_single_bit(tile[1]))
        throw std::invalid_argument("grouped scan requires power-of-two macro tiles");
    validate_selection(entry, r, strides, l);
    const std::array route_labels{l.entry, l.external_valid, l.external_valid_end, l.loop, l.last,
        l.found, l.load_external, l.load_end, l.route_join};
    if (policy.has_tile && (policy.has_tile->empty() || std::ranges::find(route_labels, *policy.has_tile) != route_labels.end()))
        throw std::invalid_argument("grouped surplus guard label must be nonempty and distinct");
    const auto mask_comment = policy.argument_bits == argument_type_bit_layout::internal_flags
        ? product_mask_comment : historical_mask_comment;
    entry_detail::writer w;
    const auto workgroups=entry.workgroups;
    const auto flat=workgroups.range.part(0), prior=r.walk_base.part(0);
    const auto count=entry.gemm_count;
    const auto prefetch=[&] {
        w.instruction("s_load_dwordx4", {r.prefetched_dimensions, r.walk_base, r.walk_offset});
    };

    begin_selection(w, entry, strides, r, l, mask_comment);
    w.block("Grouped Gemm:: prefetch 1 arg load");
    w.instruction("s_mov_b32", {r.position, 1L});
    w.instruction("s_mov_b32", {r.cumulative, 0L});
    prefetch();
    w.instruction("s_cmpk_eq_u32", {count, 1L}, {}, "if gemm_count is 1?");
    w.branch("s_cbranch_scc1", l.last);

    w.block("Grouped Gemm:: accumulate numTiles for each gemm");
    w.comment("Grouped Gemm:: loop start");
    w.label(l.loop);
    emit_group_tiles(w, entry, r, r.tiles_n, tile);
    w.instruction("s_cmp_lt_u32", {flat, r.cumulative}, {entry_detail::named(workgroups), {}});
    w.branch("s_cbranch_scc1", l.found);
    w.instruction("s_add_u32", {r.walk_offset, r.walk_offset, r.stride});
    prefetch();
    w.instruction("s_add_u32", {r.position, r.position, 1L});
    w.instruction("s_cmp_lt_u32", {r.position, count});
    w.branch("s_cbranch_scc1", l.loop);

    w.block("Grouped Gemm:: noLoadLoop");
    w.label(l.last);
    emit_group_tiles(w, entry, r, prior, tile);
    if (policy.has_tile)
        guard_surplus_workgroup(w, workgroups, r.cumulative, *policy.has_tile);
    return finish_selection(w, entry, strides, r, l, mask_comment);
}

inline routed_arguments emit_grouped_arguments(const grouped_selection& selection,
    const packed_record_layout& layout, const packed_load_registers& registers) {
    using namespace grouped_detail;
    validate_layout(layout);
    if (layout.record_bytes()!=selection.strides.packed)
        throw std::invalid_argument("packed loader stride must agree with selection");
    const auto& fields=registers.fields;
    const auto dims=selection.dimensions, index=selection.problem_index;
    const auto base=selection.table_base;
    const auto first=layout.fields.find("A").offset;
    const auto tail=layout.fields.find("strideC0").offset;
    const auto packed=make_scalar_register_operand(register_index{fields.a.first}, register_count{16}), tail_regs=fields.stride_c;
    const auto live=live_entry(selection.entry);
    unsigned dimension=0;
    for (const auto reg:{fields.m, fields.n, fields.batch, fields.k})
        binding(reg, dims.part(dimension++));
    if (packed.first%4 || tail_regs.first%2) throw std::invalid_argument("packed load alignment");
    for (const auto range:{packed, tail_regs}) {
        range.validate();
        disjoint(range, live);
        disjoint(range, std::array{dims, index});
    }
    disjoint(tail_regs, std::array{packed});
    for (const auto& field:packed_fields) {
        if (!field.binding) continue;
        const auto offset=layout.fields.find(field.name).offset;
        const auto range=offset<tail ? packed : tail_regs;
        const auto start=offset<tail ? first : tail;
        binding(fields.*field.binding, make_scalar_register_operand(register_index{range.first+(offset-start)/static_cast<unsigned>(sizeof(std::uint32_t))}, register_count{field.binding_dwords}));
    }

    entry_detail::writer w;
    const auto lo=base.range.part(0), hi=base.range.part(1);
    const auto symbolic_lo=entry_detail::named(base), symbolic_hi=entry_detail::named(base, 1);
    const auto add_carry=[&] { w.instruction("s_addc_u32", {hi, hi, 0L}, {symbolic_hi, symbolic_hi, {}}); };
    w.comment("Grouped Gemm: offset argument address to gemm");
    w.comment("Grouped Gemm: offset address from wg_table_start to args_start");
    static_assert(packed_record_layout::table_entry_bytes==4);
    w.instruction("s_lshl2_add_u32", {lo, selection.entry.gemm_count, lo}, {symbolic_lo, {}, symbolic_lo});
    add_carry();
    w.comment("Grouped Gemm: offset address from args_start to gemm_start");
    w.instruction("s_mul_i32", {index, index, std::int64_t(layout.record_bytes())}, {}, "KernArgAddressOffset");
    w.instruction("s_add_u32", {lo, lo, index}, {symbolic_lo, symbolic_lo, {}});
    add_carry();
    w.block("Load Kernel Args");
    const auto symbolic_base=entry_detail::named(base);
    w.instruction("s_load_dwordx16", {packed, base.range, std::int64_t(first)}, {{}, symbolic_base, {}}, std::to_string(first));
    w.assembly.sections.emplace_back(reference_instructions{
        load_argument({{"strideC01", argument_type::u64}, tail}, tail_regs, base.range),
        {{{{}, symbolic_base, {}}, std::to_string(tail)}}});
    w.branch("s_branch", selection.labels.load_end);
    return {std::move(w.assembly), argument_form::grouped_packed, fields,
        routed_grouped_problem{index, layout.record_bytes(), selection.local_workgroup, base}, std::nullopt};
}

inline kernel_assembly emit_grouped_route_join(const grouped_labels& labels) {
    return {{reference_label{labels.route_join, {}}}};
}

} // namespace tensilelite::codegen
