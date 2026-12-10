// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "k0-batch-transport.hpp"
#include "kernel-configurations.hpp"
#include "../probe.hpp"
#include "../reduction-indices.hpp"
#include "../reduction-prefetch.hpp"
#include "../reduction-tail.hpp"

namespace tensilelite::app {

struct K0Reduction {
    std::array<codegen::KernelAssembly,10> spans;
    codegen::KernelAssembly aliases;
    codegen::AccumulatorRange accumulators;
    codegen::RegisterName tiles_x,tiles_y;
};

inline constexpr codegen::RegisterName k0_loop_counter{"sgprLoopCounterL",codegen::s(12)};
inline constexpr codegen::RegisterName k0_original_loop_counter{"sgprOrigLoopCounter",codegen::s(13)};

inline codegen::AccumulatorRange allocate_k0_reduction_accumulators() {
    using namespace codegen;
    const auto pins=reference_probe_register_pins(ComputeProbeMode::compute);
    const auto found=std::find_if(pins.begin(),pins.end(),[](const auto& pin) {
        return pin.role==ProbeRegisterRole::accumulators;
    });
    if (found==pins.end()) throw std::invalid_argument("K0 reduction has no accumulator pin");
    constexpr auto pool=k0_entry_inputs.agpr_pool;
    if (found->first!=pool.first) throw std::invalid_argument("K0 accumulator pin disagrees with entry pool");
    const std::array roles{RegisterRole{"accumulators",RegisterBank::agpr,pool.count,4,{0,1},found->first}};
    return allocate_registers(roles,{102,128,128}).accumulator("accumulators");
}

inline K0Reduction emit_k0_reduction(const codegen::KernelEntryBindings& entry,
    const codegen::RoutedArguments& route,const codegen::BatchAddresses& batch,
    codegen::AccumulatorRange accumulators,codegen::RegisterName count=k0_loop_counter,
    codegen::RegisterName original_count=k0_original_loop_counter,
    const codegen::KernelConfiguration& config=ordinary_gfx950) {
    using namespace codegen;
    const auto index_inputs=configure_indices(k0_reduction_index_inputs(entry),config);
    const auto index_registers=k0_reduction_index_registers();
    auto ordinary=emit_reduction_indices(index_inputs,index_registers,false);
    auto grouped=emit_reduction_indices(index_inputs,index_registers,true);
    const std::array read{ordinary.read_a,ordinary.read_b};
    const std::array write{ordinary.write_a,ordinary.write_b};
    constexpr std::array staging{RegisterName{"vgprG2LA",v(18,4)},RegisterName{"vgprG2LB",v(22,4)}};
    constexpr std::array operands{
        ReductionOperandPairs{{"vgprValuA_X0_I0",v(6,2)},{"vgprValuB_X0_I0",v(10,2)},{"vgprValuB_X0_I0_D1",v(14,2)}},
        ReductionOperandPairs{{"vgprValuA_X1_I0",v(8,2)},{"vgprValuB_X1_I0",v(12,2)},{"vgprValuB_X1_I0_D1",v(16,2)}}};
    constexpr ReductionPrefetchLabels prefetch_labels{"label_ShadowInitStart","label_PrefetchGlobalLastIterEnd",
        "label_NoBranch_0","label_skipPGR2_1","label_skipPGR2_2","label_openLoopL","label_toPGR1",
        "label_LoopEndL","label_LoopBeginL"};
    constexpr ReductionMainLoopLabels main_labels{prefetch_labels.loop_begin,prefetch_labels.loop_end,
        prefetch_labels.one_step,"label_GSU_3","label_OptNLL_End","label_toPGR1end_OptNLL"};
    const ReductionPrefetchRegisters prefetch_regs{batch.reads,write,read,staging,
        {operands[0].a,operands[1].a},{operands[0].b,operands[1].b},{operands[0].b_high,operands[1].b_high},
        count,s(72,2),s(74)};
    const auto& fields=route.fields;
    const ReductionMainLoopRegisters loop_regs{batch.reads,write,read,staging,operands,count,entry.gsu,
        {"sgprAlpha",fields.alpha},{"sgprBeta",fields.beta},{"sgprSizeI",fields.m},{"sgprSizeJ",fields.n},
        {"sgprSizesSum",fields.k},ordinary.tile_count_x,ordinary.tile_count_y,
        {"sgprWorkGroup0",entry.workgroups.range.part(0)},{"sgprWorkGroup1",entry.workgroups.range.part(1)},
        s(8),s(72,2),config.mfma,config.operand_order};
    const ReductionTailBindings tail_regs{batch.reads,read,write,count,original_count,{"sgprSizeL",fields.k},
        entry.serial,v(6,4),v(10,4),v(14,4),s(8),s(72,2),s(74),v(18),v(19),v(20,2),accumulators};
    auto prefetch=emit_reduction_prefetch(prefetch_regs,prefetch_labels,{{544,576},{32,1152},64,0x2000},accumulators);
    auto loop=emit_reduction_main_loop(loop_regs,main_labels,accumulators);
    auto no_load=emit_reduction_no_load(tail_regs);
    auto tail_guard=emit_reduction_tail_guard(tail_regs);
    auto tail=emit_reduction_tail(tail_regs);

    KernelAssembly aliases;
    const auto bind=[&](const RegisterName& item) {
        aliases.sections.emplace_back(ReferenceAlias{item.name,item.range});
    };
    for (const auto& role:{entry.serial,index_inputs.free_sizes,count,original_count,
            loop_regs.gsu,loop_regs.alpha,loop_regs.beta,loop_regs.m,loop_regs.n,loop_regs.k,
            loop_regs.tile_count_x,loop_regs.tile_count_y,loop_regs.mapped_x,loop_regs.mapped_y,tail_regs.size_l})
        bind(role);
    for (unsigned input=0;input<2;++input) {
        const auto& incoming=batch.reads[input];
        for (const auto& role:{incoming.descriptor,incoming.lane_offset,incoming.scalar_offsets,
                read[input],write[input],staging[input],operands[input].a,operands[input].b,operands[input].b_high})
            bind(role);
        const auto tile=index_inputs.macro_tile[input];
        aliases.sections.emplace_back(ReferenceAlias{tile.name,ReferenceInteger{tile.value}});
    }
    return {{{std::move(ordinary.instructions),std::move(grouped.instructions),std::move(prefetch.first_load),
        std::move(prefetch.shadow_entry),std::move(prefetch.staging),std::move(loop.main),std::move(loop.ordinary_no_load),
        std::move(no_load),std::move(tail_guard),std::move(tail)}},
        std::move(aliases),accumulators,ordinary.tile_count_x,ordinary.tile_count_y};
}

} // namespace tensilelite::app
