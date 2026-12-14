// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-descriptor.hpp"
#include "app/k0-composition.hpp"
#include "stagger-traversal.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;

void save(const std::filesystem::path& path, std::string_view contents) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << contents;
}

void save_composed_windows(const std::filesystem::path& out, const app::k0_reduction& reduction,
    const c::stagger_traversal& stagger) {
    if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
    const auto correct=out/"correct", wrong=out/"wrong";
    std::filesystem::create_directory(correct);
    std::filesystem::create_directory(wrong);

    const auto first_read=c::render_reference_assembly(reduction.spans[2]);
    const auto shadow_init=c::render_reference_assembly(reduction.spans[3]);
    const auto first_advance=c::render_reference_assembly(stagger.first_advance);
    c::kernel_assembly setup_end;
    setup_end.sections.emplace_back(c::reference_banner{"End setupNewTile"});
    const auto banner=c::render_reference_assembly(setup_end);
    save(correct/"prefetch.s", first_read+first_advance+banner+shadow_init);
    save(wrong/"prefetch.s", first_read+shadow_init+first_advance+banner);

    const auto tail_guard=c::render_reference_assembly(reduction.spans[8]);
    const auto restore=c::render_reference_assembly(stagger.tail_restore);
    const auto tail_reads=c::render_reference_assembly(reduction.spans[9]);
    const auto tail=tail_guard+restore+tail_reads;
    save(correct/"tail.s", tail);
    save(wrong/"tail.s", tail);
}

} // namespace

int main(int argc, char** argv) {
    const auto request=argc==3 ? std::string_view(argv[1]) : std::string_view{};
    if (argc!=2 && request!="--emit-stagger-traversal-probe" && request!="--emit-stagger-traversal-composition")
        return 2;
    try {
        using c::make_scalar_register_operand;
        using c::register_index;
        using c::register_count;
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto& e=entry.bindings;
        const auto route=app::k0_ordinary_routed_arguments(e, c::argument_form::pointer_array);
        const auto batch_inputs=app::k0_batch_inputs(e);
        const auto batch=c::emit_batch_addresses(route, batch_inputs, app::resolve_k0_batch_registers());
        // Bind the TL-08a result and TL-09 counts without emitting their spans.
        const c::mapped_tile mapped{{},
            {"sgprWorkGroup0", e.workgroups.range.part(0)}, {"sgprWorkGroup1", e.workgroups.range.part(1)},
            {"sgprWorkGroup2", batch.batch_index}};
        const c::split_loop_count count{{"sgprLoopCounterL", make_scalar_register_operand(register_index{12})}, {"sgprOrigLoopCounter", make_scalar_register_operand(register_index{13})}};
        const c::stagger_labels labels{"label_beginStaggerUIter", "label_endStaggerUIter",
            {"label_StaggerUMapping", "label_StaggerUMapping_1", "label_StaggerUMapping_2", "label_StaggerUMapping_3"},
            "label_staggerInputEnd", {"label_Negative_2", "label_Negative_4"},
            {"label_MultiplyDone_3", "label_MultiplyDone_5"}};
        const c::stagger_inputs in{e.stagger, app::k0_reduction_index_registers().tile_count[0],
            {{{"sgprGlobalReadIncsA", make_scalar_register_operand(register_index{64})}, {"sgprGlobalReadIncsB", make_scalar_register_operand(register_index{65})}}}, batch.reads,
            batch_inputs.buffer_limit, labels, 2};
        const c::stagger_registers regs{{"sgprStaggerUIter", make_scalar_register_operand(register_index{47})},
            {{{"sgprWrapUA", make_scalar_register_operand(register_index{60}, register_count{2})}, {"sgprWrapUB", make_scalar_register_operand(register_index{62}, register_count{2})}}}, make_scalar_register_operand(register_index{16}, register_count{4}), make_scalar_register_operand(register_index{72}, register_count{2})};
        const auto result=c::emit_stagger_traversal(mapped, count, in, regs);
        if (request=="--emit-stagger-traversal-composition") {
            const auto reduction=app::emit_k0_reduction(e, route, batch, app::allocate_k0_reduction_accumulators());
            save_composed_windows(argv[2], reduction, result);
            return 0;
        }
        const std::array fragments{&result.initialize, &result.first_advance, &result.scheduled_advance[0],
            &result.scheduled_advance[1], &result.tail_restore};
        if (argc==2) {
            const std::filesystem::path out=argv[1];
            if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
            for (std::size_t i=0;i<fragments.size();++i)
                save(out/(std::to_string(i+1)+".s"), c::render_reference_assembly(*fragments[i]));
            return 0;
        }

        c::kernel_assembly aliases;
        const auto bind=[&](c::register_name role) {
            aliases.sections.emplace_back(c::reference_alias{role.name, role.range});
        };
        for (const auto& role:{mapped.x, mapped.y, mapped.batch, in.packed, in.tiles_x,
                count.remaining, count.original, regs.wrap_target}) bind(role);
        for (unsigned i=0;i<2;++i)
            for (const auto& role:{in.increments[i], in.reads[i].descriptor, in.reads[i].shadow_limit, regs.wrap[i]})
                bind(role);
        aliases.sections.emplace_back(c::reference_alias{in.buffer_limit.name, c::reference_integer{in.buffer_limit.value}});
        constexpr std::string_view symbol="stagger_traversal_probe";
        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(aliases);
        for (const auto* fragment:fragments) source << c::render_reference_assembly(*fragment);
        source << "s_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        save(argv[2], source.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
