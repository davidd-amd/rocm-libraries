// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-address-setup.hpp"

namespace tensilelite::app {

struct k1_reduction_schedule {
    codegen::kernel_assembly staging;
    codegen::reduction_main_loop loop;
    codegen::kernel_assembly no_load;
};

inline k1_reduction_schedule emit_k1_reduction_schedule(const k0_front& front, const k1_address_setup& setup) {
    using namespace codegen;
    using namespace k1_schedule_detail;
    const auto loop_regs=bind_k1_reduction_loop(front.route.fields, front.entry.gsu, front.tiles_x, front.tiles_y,
        setup.partition.mapped, setup.batch.reads, setup.partition.loop.count.remaining);
    auto prefetch=emit_reduction_prefetch(bind_k1_prefetch_registers(loop_regs), prefetch_labels,
        bind_k1_prefetch_layout(loop_regs), accumulators);
    auto loop=emit_reduction_main_loop(loop_regs, loop_labels, accumulators);

    reduction_detail::writer no_load;
    no_load.label(loop_labels.opt_nll_end);
    no_load.label(loop_labels.gsu_three);
    no_load.blank();
    no_load.assembly.sections.emplace_back(reference_banner{"Ord. NoLoadLoop - Begin"});
    reduction_detail::drain_prefetched_loop(no_load, loop_regs, accumulators);
    no_load.label("label_toPGR1end_OrdNLL");
    no_load.label(prefetch_labels.last_iter);
    return {std::move(prefetch.staging), std::move(loop), std::move(no_load.assembly)};
}

// Ends with the optimized one-step schedule at line 2051. The first
// output banner, "Stores for OptNLL", is owned by output setup.
inline void append_k1_reduction_prefix(k0_source& out, const k1_address_setup& addresses, const k1_reduction_schedule& reduction) {
    const auto& stagger=addresses.partition.stagger;
    out.append("TL-07", "reduction_prefetch_and_open_loop", reduction.staging);
    out.append("TL-08b", "scheduled_main_loop_advance", stagger.scheduled_advance[0]);
    out.append("TL-07", "reduction_main_loop", reduction.loop.main);
    out.append("TL-08b", "scheduled_no_load_advance", stagger.scheduled_advance[1]);
    out.append("TL-07", "reduction_no_load_and_optimized_guard", reduction.loop.ordinary_no_load);
}

} // namespace tensilelite::app
