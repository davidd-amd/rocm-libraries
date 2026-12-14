// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-descriptor.hpp"
#include "app/k0-composition.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
namespace fs=std::filesystem;

void save(const fs::path& path, std::string_view contents) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << contents;
}

std::string render(std::initializer_list<const c::kernel_assembly*> span_list) {
    std::string out;
    for (auto span:span_list) out+=c::render_reference_assembly(*span);
    return out;
}

struct composition {
    std::string grid, preload, tail, wrong_grid;
};

composition windows(const app::k0_split_traversal& traversal) {
    const auto& [p, batch, reduction]=traversal;
    return {
        render({&p.coordinates.instructions, &p.mapped.instructions}),
        render({&batch.a_tile, &p.loop.start_offsets[0], &batch.a_descriptor_b_tile, &p.loop.start_offsets[1],
            &batch.b_descriptor_offsets, &p.loop.read_increments, &p.loop.full_count, &p.stagger.initialize}),
        render({&p.loop.tail, &reduction.spans[8], &p.stagger.tail_restore, &reduction.spans[9]}),
        render({&p.mapped.instructions, &p.coordinates.instructions}),
    };
}

void save_windows(const fs::path& out, const composition& composition) {
    if (!fs::create_directory(out)) throw std::runtime_error("output already exists");
    const auto correct=out/"correct", wrong=out/"wrong";
    fs::create_directory(correct);
    fs::create_directory(wrong);
    save(correct/"grid.s", composition.grid);
    save(wrong/"grid.s", composition.wrong_grid);
    for (const auto& dir:{correct, wrong}) {
        save(dir/"read-setup.s", composition.preload);
        save(dir/"tail.s", composition.tail);
    }
}

} // namespace

int main(int argc, char** argv) {
    const auto request=argc==3 ? std::string_view(argv[1]) : std::string_view{};
    if (argc!=2 && request!="--emit-gsu-partition-probe" && request!="--emit-gsu-partition-composition")
        return 2;
    try {
        using c::make_scalar_register_operand;
        using c::register_index;
        using c::register_count;
        using c::make_vector_register_operand;
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto& e=entry.bindings;
        const auto route=app::k0_ordinary_routed_arguments(e, c::argument_form::pointer_array);
        const auto batch_inputs=app::k0_batch_inputs(e);
        const auto batch_registers=app::resolve_k0_batch_registers();
        const auto& x=batch_inputs.mapped_x;
        const auto& y=batch_inputs.mapped_y;
        const auto& batch=batch_inputs.batch_index;
        const auto tiles=app::k0_reduction_index_registers().tile_count;
        const auto raw=c::emit_grid_decode({x, tiles[0], tiles[1], e.gsu}, make_scalar_register_operand(register_index{17}),
            {x, y, batch, make_scalar_register_operand(register_index{16}), make_vector_register_operand(register_index{12}, register_count{2})}, c::ordinary_grid_exit{"label_MultiGemmEnd"});
        const auto traversal=app::emit_k0_split_traversal(e, route, raw, tiles[0], tiles[1], batch_registers,
            app::allocate_k0_reduction_accumulators());
        const auto& [p, addresses, reduction]=traversal;
        if (argc==2) {
            const fs::path out=argv[1];
            if (!fs::create_directory(out)) throw std::runtime_error("output already exists");
            const std::array spans{&p.coordinates.instructions, &p.loop.start_offsets[0], &p.loop.start_offsets[1],
                &p.loop.read_increments, &p.loop.full_count, &p.loop.tail};
            for (std::size_t i=0;i<spans.size();++i)
                save(out/(std::to_string(i+1)+".s"), render({spans[i]}));
            return 0;
        }

        const auto composition=windows(traversal);
        if (request=="--emit-gsu-partition-composition") {
            save_windows(argv[2], composition);
            return 0;
        }
        auto aliases=app::k0_batch_aliases(route, batch_inputs, batch_registers);
        std::set<std::string_view> seen;
        for (const auto& section:aliases.sections) seen.insert(std::get<c::reference_alias>(section).name);
        for (const auto& section:reduction.aliases.sections)
            if (seen.insert(std::get<c::reference_alias>(section).name).second) aliases.sections.push_back(section);
        for (const auto& role:{e.wgm, e.stagger, p.coordinates.index_pair, p.stagger.wrap_target,
                p.loop.increments[0], p.loop.increments[1], c::register_name{"sgprWrapUA", make_scalar_register_operand(register_index{60}, register_count{2})},
                c::register_name{"sgprWrapUB", make_scalar_register_operand(register_index{62}, register_count{2})}})
            aliases.sections.emplace_back(c::reference_alias{role.name, role.range});

        // Join these windows for the CPU assembler. Other main-loop and
        // output regions are supplied by the full-kernel composition.
        constexpr std::string_view symbol="gsu_partition_probe";
        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(aliases) << composition.grid << composition.preload << composition.tail
            << "s_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        save(argv[2], source.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
