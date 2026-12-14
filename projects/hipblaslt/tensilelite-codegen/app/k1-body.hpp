// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../k1-reduction-tail.hpp"
#include "k1-output-regions.hpp"
#include "k1-reduction-schedule.hpp"

namespace tensilelite::app {

inline void emit_k1_body(k0_source& source, const k0_front& front, const k0_reference_layout_data& layout) {
    using namespace codegen;
    const auto addresses=emit_k1_address_setup(front);
    const auto reduction=emit_k1_reduction_schedule(front, addresses);
    constexpr accumulator_range accumulators{0, 4};
    const auto output=emit_k1_output_regions(addresses.workspace.c_descriptor, addresses.workspace.d_descriptor,
        addresses.workspace.partition.packed_gsu, accumulators);

    append_k1_address_prefix(source, addresses, layout);
    append_k1_reduction_prefix(source, addresses, reduction);
    source.append("TL-07a", "optimized_output_banner", kernel_assembly{{reference_comment{"Stores for OptNLL"}}});
    source.append("TL-07a", "optimized_vector_output", output.optimized);
    source.append("TL-07", "ordinary_no_load_loop", reduction.no_load);

    const auto& remaining=addresses.partition.loop.count.remaining;
    const reduction_tail_bindings tail{addresses.batch.reads,
        {{{"vgprLocalReadAddrA", make_vector_register_operand(register_index{26})}, {"vgprLocalReadAddrB", make_vector_register_operand(register_index{5})}}},
        {{{"vgprLocalWriteAddrA", make_vector_register_operand(register_index{3})}, {"vgprLocalWriteAddrB", make_vector_register_operand(register_index{4})}}},
        remaining, k0_original_loop_counter, {"sgprSizeL", front.route.fields.k},
        {"vgprSerial", front.entry.serial.range}, make_vector_register_operand(register_index{6}, register_count{4}), make_vector_register_operand(register_index{10}, register_count{4}), make_vector_register_operand(register_index{14}, register_count{4}), make_scalar_register_operand(register_index{8}), make_scalar_register_operand(register_index{28}, register_count{2}), make_scalar_register_operand(register_index{30}),
        make_vector_register_operand(register_index{18}), make_vector_register_operand(register_index{19}), make_vector_register_operand(register_index{20}, register_count{2}), accumulators};
    const packed_tail_repair repair{addresses.partition.mapped.x, {"sgprSizeI", front.route.fields.m},
        {"sgprSizesSum", front.route.fields.k}, make_scalar_register_operand(register_index{8}), make_scalar_register_operand(register_index{28}, register_count{2}), make_scalar_register_operand(register_index{30}), make_scalar_register_operand(register_index{32}), make_scalar_register_operand(register_index{34}), make_scalar_register_operand(register_index{40}, register_count{2}), make_scalar_register_operand(register_index{56}, register_count{2}), make_vector_register_operand(register_index{14}, register_count{2}),
        {"sgprWGM", "sgprAddressA", "sgprAddressB", "sgprStridesA", "sgprStridesB", "sgprStaggerUIter",
         "sgprShadowLimitA", "sgprShadowLimitB", "sgprWrapUA", "sgprWrapUB", "sgprGlobalReadIncsA", "sgprGlobalReadIncsB"}};
    source.append("TL-07", "tail_setup", emit_packed_tail_setup(tail));
    source.append("TL-09", "resolve_split_tail", addresses.partition.loop.tail);
    source.append("TL-07", "tail_guard", emit_reduction_tail_guard(tail));
    source.append("TL-08b", "restore_stagger_for_tail", addresses.partition.stagger.tail_restore);
    source.append("TL-07", "packed_tail", emit_packed_reduction_tail(tail, repair, {544, 128, 128}, grouped_gfx950));
    source.append("TL-07a", "ordinary_vector_output", output.ordinary);
}

} // namespace tensilelite::app
