// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-address-setup.hpp"
#include "../reduction-main-loop.hpp"

namespace tensilelite::app {

struct K1ReductionSchedule {
    codegen::KernelAssembly staging;
    codegen::ReductionMainLoop loop;
    codegen::KernelAssembly no_load;
};

inline K1ReductionSchedule emit_k1_reduction_schedule(const K0Front& front,const K1AddressSetup& setup) {
    using namespace codegen;
    constexpr auto& cfg=grouped_gfx950;
    constexpr auto threads=unsigned(cfg.workgroup.threads());
    constexpr bool priority=k1_entry_inputs.store_priority.has_value();
    constexpr ReductionReadLayout local_reads{{16,256},{32,640},32,cfg.tile[0]};
    constexpr std::array<unsigned,2> write_pitch{544,0};
    constexpr unsigned buffer_select=0x1000;
    constexpr std::array staging{RegisterName{"vgprG2LA",v(18,4)},RegisterName{"vgprG2LB",v(22,4)}};
    constexpr std::array local_read{RegisterName{"vgprLocalReadAddrA",v(26)},RegisterName{"vgprLocalReadAddrB",v(5)}};
    constexpr std::array local_write{RegisterName{"vgprLocalWriteAddrA",v(3)},RegisterName{"vgprLocalWriteAddrB",v(4)}};
    constexpr std::array operand_pairs{
        ReductionOperandPairs{{"vgprValuA_X0_I0",v(6,2)},{"vgprValuB_X0_I0",v(10,2)},{"vgprValuB_X0_I0_D1",v(14,2)}},
        ReductionOperandPairs{{"vgprValuA_X1_I0",v(8,2)},{"vgprValuB_X1_I0",v(12,2)},{"vgprValuB_X1_I0_D1",v(16,2)}}};
    constexpr AccumulatorRange acc{0,4};
    constexpr ReductionPrefetchLabels prefetch_labels{"label_ShadowInitStart","label_PrefetchGlobalLastIterEnd",
        "label_NoBranch_0","label_skipPGR2_1","label_skipPGR2_2","label_openLoopL","label_toPGR1",
        "label_LoopEndL","label_LoopBeginL"};
    constexpr ReductionMainLoopLabels loop_labels{prefetch_labels.loop_begin,prefetch_labels.loop_end,
        prefetch_labels.one_step,"label_GSU_3","label_OptNLL_End","label_toPGR1end_OptNLL"};
    const auto count=setup.partition.loop.count.remaining;
    const auto& f=front.route.fields;
    const auto& mapped=setup.partition.mapped;
    const ReductionPrefetchRegisters prefetch_regs{setup.batch.reads,local_write,local_read,staging,
        {operand_pairs[0].a,operand_pairs[1].a},{operand_pairs[0].b,operand_pairs[1].b},
        {operand_pairs[0].b_high,operand_pairs[1].b_high},count,s(66,2),s(68)};
    const ReductionMainLoopRegisters loop_regs{setup.batch.reads,local_write,local_read,staging,
        operand_pairs,count,front.entry.gsu,{"sgprAlpha",f.alpha},{"sgprBeta",f.beta},
        {"sgprSizeI",f.m},{"sgprSizeJ",f.n},{"sgprSizesSum",f.k},
        front.tiles_x,front.tiles_y,mapped.x,mapped.y,s(8),s(66,2),cfg.mfma,cfg.operand_order,
        local_reads,write_pitch,cfg.tile,cfg.depth_u,threads,buffer_select,priority};

    auto prefetch=emit_reduction_prefetch(prefetch_regs,prefetch_labels,
        {write_pitch,local_reads.step_bytes,local_reads.b_lane_bytes,buffer_select,local_reads.step_elements,
         local_reads.macro_tile,threads,priority},acc);
    auto loop=emit_reduction_main_loop(loop_regs,loop_labels,acc);

    reduction_detail::Writer no_load;
    no_load.label(loop_labels.opt_nll_end);
    no_load.label(loop_labels.gsu_three);
    no_load.blank();
    no_load.assembly.sections.emplace_back(ReferenceBanner{"Ord. NoLoadLoop - Begin"});
    reduction_detail::drain_prefetched_loop(no_load,loop_regs,acc);
    no_load.label("label_toPGR1end_OrdNLL");
    no_load.label(prefetch_labels.last_iter);
    return {std::move(prefetch.staging),std::move(loop),std::move(no_load.assembly)};
}

// Ends with the optimized one-step schedule at line 2051. The first
// output banner, "Stores for OptNLL", is owned by output setup.
inline void append_k1_reduction_prefix(K0Source& out,const K1AddressSetup& addresses,const K1ReductionSchedule& reduction) {
    const auto& stagger=addresses.partition.stagger;
    out.append("TL-07","reduction_prefetch_and_open_loop",reduction.staging);
    out.append("TL-08b","scheduled_main_loop_advance",stagger.scheduled_advance[0]);
    out.append("TL-07","reduction_main_loop",reduction.loop.main);
    out.append("TL-08b","scheduled_no_load_advance",stagger.scheduled_advance[1]);
    out.append("TL-07","reduction_no_load_and_optimized_guard",reduction.loop.ordinary_no_load);
}

} // namespace tensilelite::app
