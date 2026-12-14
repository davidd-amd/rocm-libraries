// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "grouped-arguments.hpp"

namespace tensilelite::codegen {

enum class external_field {
    m, n, batch, k, d, c, a, b, stride_d, stride_c, stride_a, stride_b, alpha, beta,
    scale_alpha_vec, bias, bias_type, reserved, activation_alpha, activation_beta,
    activation_type, count
};

struct external_byte_range { unsigned offset, bytes; };

struct external_record_layout {
    unsigned record_bytes;
    std::array<argument_slot, static_cast<unsigned>(external_field::count)> fields;

    constexpr argument_slot slot(external_field field) const { return fields.at(static_cast<unsigned>(field)); }

    // Both epilogue read sites use these same runs of contiguous fields.
    constexpr std::array<external_byte_range, 4> epilogue_loads() const {
        using enum external_field;
        return {{{slot(scale_alpha_vec).offset, 16}, {slot(bias_type).offset, 8},
            {slot(activation_alpha).offset, 8}, {slot(activation_type).offset, 4}}};
    }
};

constexpr void validate_external_record_layout(const external_record_layout& layout) {
    unsigned end=0;
    for (std::size_t i=0;i<layout.fields.size();++i) {
        const auto& slot=layout.fields[i];
        using field_id=external_field;
        const auto field=static_cast<field_id>(i);
        const auto width=bytes(slot.argument.type);
        const bool wide=(field>=field_id::d && field<=field_id::stride_b) || field==field_id::scale_alpha_vec || field==field_id::bias;
        if (slot.argument.name.empty() || width!=(wide ? 8u : 4u) || slot.offset%4 ||
            slot.offset<end || slot.offset>layout.record_bytes || width>layout.record_bytes-slot.offset)
            throw std::invalid_argument("external record field width or bounds");
        if (field<=field_id::k && slot.offset!=i*4)
            throw std::invalid_argument("external dimensions must fill the record prefix");
        end=slot.offset+width;
    }
    using enum external_field;
    if (layout.record_bytes%4 || layout.slot(bias).offset!=layout.slot(scale_alpha_vec).offset+8 ||
        layout.slot(reserved).offset!=layout.slot(bias_type).offset+4 ||
        layout.slot(activation_beta).offset!=layout.slot(activation_alpha).offset+4)
        throw std::invalid_argument("external epilogue load ranges");
}

struct external_load_registers {
    // Pointer and stride destinations are disjoint even aligned SGPR pairs.
    // Alpha and beta are disjoint single SGPRs. None clobber the dimensions,
    // selected index, address, local workgroup or other live entry state.
    register_name d, c, a, b, stride_d, stride_c, stride_a, stride_b, alpha;
    register_operand beta;
};

inline routed_arguments emit_external_arguments(const grouped_selection& selection,
    register_name external_records, const external_record_layout& layout, const external_load_registers& r) {
    validate_external_record_layout(layout);
    if (layout.record_bytes!=selection.strides.external)
        throw std::invalid_argument("external loader stride must agree with selection");
    const auto dims=selection.dimensions, index=selection.problem_index, base=external_records.range;
    // This is the external array used by selection. The packed route instead
    // interprets its incoming base as a table followed by packed records.
    grouped_detail::binding(base, selection.table_base.range);
    const std::array destinations{r.d, r.c, r.a, r.b, r.stride_d, r.stride_c, r.stride_a, r.stride_b, r.alpha};
    const auto live=grouped_detail::live_entry(selection.entry);
    for (std::size_t i=0;i<destinations.size();++i) {
        const auto dest=destinations[i].range;
        grouped_detail::disjoint(dest, live);
        grouped_detail::disjoint(dest, std::array{dims, index, r.beta});
        for (std::size_t j=0;j<i;++j)
            grouped_detail::disjoint(dest, std::array{destinations[j].range});
    }
    grouped_detail::disjoint(r.beta, live);
    grouped_detail::disjoint(r.beta, std::array{dims, index});

    using entry_detail::named;
    entry_detail::writer w;
    const auto lo=base.part(0), hi=base.part(1);
    w.label(selection.labels.load_external);
    w.comment("Grouped Gemm: offset address from args_start to gemm_start");
    w.instruction("s_mul_i32", {index, index, std::int64_t(layout.record_bytes)});
    w.instruction("s_add_u32", {lo, lo, index}, {named(external_records), named(external_records), {}});
    w.instruction("s_addc_u32", {hi, hi, 0L}, {named(external_records, 1), named(external_records, 1), {}});
    using enum external_field;
    constexpr std::array loaded{d, c, a, b, stride_d, stride_c, stride_a, stride_b, alpha};
    for (std::size_t i=0;i<loaded.size();++i) {
        const auto dest=destinations[i];
        w.assembly.sections.emplace_back(reference_instructions{
            load_argument(layout.slot(loaded[i]), dest.range, base),
            {{{named(dest), named(external_records), integer_style::hexadecimal}, {}}}});
    }
    w.assembly.sections.emplace_back(reference_comment{"Read Beta", reference_comment_style::line});
    const auto beta_slot=layout.slot(beta);
    w.assembly.sections.emplace_back(reference_instructions{
        load_argument(beta_slot, r.beta, base), {{{{}, named(external_records), {}}, std::to_string(beta_slot.offset)}}});
    w.label(selection.labels.load_end);
    return {std::move(w.assembly), argument_form::external,
        {dims.part(0), dims.part(1), dims.part(2), dims.part(3),
            r.a.range, r.b.range, r.c.range, r.d.range, r.stride_a.range, r.stride_b.range, r.stride_c.range, r.stride_d.range,
            r.alpha.range, r.beta},
        routed_grouped_problem{index, layout.record_bytes, selection.local_workgroup, external_records}, std::nullopt};
}

} // namespace tensilelite::codegen
