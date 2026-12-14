// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-descriptor.hpp"
#include "app/k0-composition.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
namespace fs=std::filesystem;

void save(const fs::path& path, std::string_view contents) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << contents;
}

} // namespace

int main(int argc, char** argv) {
    const auto request=argc==3 ? std::string_view(argv[1]) : std::string_view{};
    if (argc!=2 && request!="--emit-gsu-workspace-probe" && request!="--emit-gsu-workspace-input") return 2;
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
        const auto index_regs=app::k0_reduction_index_registers();
        const auto& tiles=index_regs.tile_count;
        const c::raw_grid raw{{}, batch_inputs.mapped_x, batch_inputs.mapped_y, batch_inputs.batch_index};
        const auto traversal=app::emit_k0_split_traversal(e, route, raw, tiles[0], tiles[1], batch_registers,
            app::allocate_k0_reduction_accumulators());
        // The next emitter supplies these coordinates at the output setup
        // seam. The host replay supplies the lane values in the CPU model.
        const c::output_lanes lanes{make_vector_register_operand(register_index{0}), make_vector_register_operand(register_index{1}), make_vector_register_operand(register_index{2}), make_vector_register_operand(register_index{3})};
        const auto free_sizes=app::k0_reduction_index_inputs(e).free_sizes;
        const auto workspace=app::emit_k0_workspace(traversal, route, batch_inputs, tiles[0], tiles[1], free_sizes, lanes);
        const auto upstream=c::render_reference_assembly(traversal.addresses.cd);
        if (request=="--emit-gsu-workspace-input") {
            save(argv[2], upstream);
            return 0;
        }
        const auto address=c::render_reference_assembly(workspace.slice.instructions);
        const auto stores=c::render_reference_assembly(workspace.stores);
        if (argc==2) {
            const fs::path out=argv[1];
            if (!fs::create_directory(out)) throw std::runtime_error("output already exists");
            save(out/"1.s", address);
            save(out/"2.s", stores);
            return 0;
        }
        auto aliases=app::k0_batch_aliases(route, batch_inputs, batch_registers);
        for (const auto& role:{free_sizes, tiles[0], tiles[1], traversal.partition.coordinates.index_pair,
                c::register_name{"vgprValuC", make_vector_register_operand(register_index{0}, register_count{11})}})
            aliases.sections.emplace_back(c::reference_alias{role.name, role.range});
        constexpr std::string_view symbol="gsu_workspace_probe";
        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(aliases) << upstream << address << stores
            << "label_KernelEnd:\ns_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        save(argv[2], source.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
