// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k1-address-setup.hpp"
#include "../reduction-main-loop.hpp"

namespace tensilelite::app {

struct k1_reduction_schedule {
    codegen::kernel_assembly staging;
    codegen::reduction_main_loop loop;
    codegen::kernel_assembly no_load;
};

inline k1_reduction_schedule emit_k1_reduction_schedule(const k0_front& front,const k1_address_setup& setup) {
    using namespace codegen;
    constexpr auto& cfg=grouped_gfx950;
    constexpr auto threads=unsigned(cfg.workgroup.threads());
    constexpr bool priority=k1_entry_inputs.store_priority.has_value();
    constexpr reduction_read_layout local_reads{{16,256},{32,640},32,cfg.tile};
    constexpr std::array<unsigned,2> write_pitch{544,0};
    constexpr unsigned buffer_select=0x1000;
    constexpr std::array staging{register_name{"vgprG2LA",make_vector_register_operand(register_index{18},register_count{4})},register_name{"vgprG2LB",make_vector_register_operand(register_index{22},register_count{4})}};
    constexpr std::array local_read{register_name{"vgprLocalReadAddrA",make_vector_register_operand(register_index{26})},register_name{"vgprLocalReadAddrB",make_vector_register_operand(register_index{5})}};
    constexpr std::array local_write{register_name{"vgprLocalWriteAddrA",make_vector_register_operand(register_index{3})},register_name{"vgprLocalWriteAddrB",make_vector_register_operand(register_index{4})}};
    constexpr std::array operand_pairs{
        reduction_operand_pairs{{"vgprValuA_X0_I0",make_vector_register_operand(register_index{6},register_count{2})},{"vgprValuB_X0_I0",make_vector_register_operand(register_index{10},register_count{2})},{"vgprValuB_X0_I0_D1",make_vector_register_operand(register_index{14},register_count{2})}},
        reduction_operand_pairs{{"vgprValuA_X1_I0",make_vector_register_operand(register_index{8},register_count{2})},{"vgprValuB_X1_I0",make_vector_register_operand(register_index{12},register_count{2})},{"vgprValuB_X1_I0_D1",make_vector_register_operand(register_index{16},register_count{2})}}};
    constexpr accumulator_range acc{0,4};
    constexpr reduction_prefetch_labels prefetch_labels{"label_ShadowInitStart","label_PrefetchGlobalLastIterEnd",
        "label_NoBranch_0","label_skipPGR2_1","label_skipPGR2_2","label_openLoopL","label_toPGR1",
        "label_LoopEndL","label_LoopBeginL"};
    constexpr reduction_main_loop_labels loop_labels{prefetch_labels.loop_begin,prefetch_labels.loop_end,
        prefetch_labels.one_step,"label_GSU_3","label_OptNLL_End","label_toPGR1end_OptNLL"};
    const auto count=setup.partition.loop.count.remaining;
    const auto& f=front.route.fields;
    const auto& mapped=setup.partition.mapped;
    const reduction_prefetch_registers prefetch_regs{setup.batch.reads,local_write,local_read,staging,
        {operand_pairs[0].a,operand_pairs[1].a},{operand_pairs[0].b,operand_pairs[1].b},
        {operand_pairs[0].b_high,operand_pairs[1].b_high},count,make_scalar_register_operand(register_index{66},register_count{2}),make_scalar_register_operand(register_index{68})};
    const reduction_main_loop_registers loop_regs{setup.batch.reads,local_write,local_read,staging,
        operand_pairs,count,front.entry.gsu,{"sgprAlpha",f.alpha},{"sgprBeta",f.beta},
        {"sgprSizeI",f.m},{"sgprSizeJ",f.n},{"sgprSizesSum",f.k},
        front.tiles_x,front.tiles_y,mapped.x,mapped.y,make_scalar_register_operand(register_index{8}),make_scalar_register_operand(register_index{66},register_count{2}),cfg.mfma,cfg.operand_order,
        local_reads,write_pitch,cfg.tile,cfg.depth_u,threads,buffer_select,priority};

    auto prefetch=emit_reduction_prefetch(prefetch_regs,prefetch_labels,
        {write_pitch,local_reads.step_bytes,local_reads.b_lane_bytes,buffer_select,local_reads.step_elements,
         local_reads.tile,threads,priority},acc);
    auto loop=emit_reduction_main_loop(loop_regs,loop_labels,acc);

    reduction_detail::writer no_load;
    no_load.label(loop_labels.opt_nll_end);
    no_load.label(loop_labels.gsu_three);
    no_load.blank();
    no_load.assembly.sections.emplace_back(reference_banner{"Ord. NoLoadLoop - Begin"});
    reduction_detail::drain_prefetched_loop(no_load,loop_regs,acc);
    no_load.label("label_toPGR1end_OrdNLL");
    no_load.label(prefetch_labels.last_iter);
    return {std::move(prefetch.staging),std::move(loop),std::move(no_load.assembly)};
}

// Ends with the optimized one-step schedule at line 2051. The first
// output banner, "Stores for OptNLL", is owned by output setup.
inline void append_k1_reduction_prefix(k0_source& out,const k1_address_setup& addresses,const k1_reduction_schedule& reduction) {
    const auto& stagger=addresses.partition.stagger;
    out.append("TL-07","reduction_prefetch_and_open_loop",reduction.staging);
    out.append("TL-08b","scheduled_main_loop_advance",stagger.scheduled_advance[0]);
    out.append("TL-07","reduction_main_loop",reduction.loop.main);
    out.append("TL-08b","scheduled_no_load_advance",stagger.scheduled_advance[1]);
    out.append("TL-07","reduction_no_load_and_optimized_guard",reduction.loop.ordinary_no_load);
}

} // namespace tensilelite::app
