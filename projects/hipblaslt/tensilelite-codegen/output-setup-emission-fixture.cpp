// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-composition.hpp"
#include "app/k0-descriptor.hpp"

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
    if (argc!=2 && request!="--emit-output-setup-probe" && request!="--emit-output-setup-composition")
        return 2;
    try {
        using c::make_vector_register_operand;
        using c::register_index;
        using c::register_count;
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto& e=entry.bindings;
        const auto route=app::k0_ordinary_routed_arguments(e, c::argument_form::pointer_array);
        const auto batch=app::k0_batch_inputs(e);
        const auto batch_registers=app::resolve_k0_batch_registers();
        const auto tiles=app::k0_reduction_index_registers().tile_count;
        const c::raw_grid raw{{}, batch.mapped_x, batch.mapped_y, batch.batch_index};
        const auto traversal=app::emit_k0_split_traversal(e, route, raw, tiles[0], tiles[1], batch_registers,
            app::allocate_k0_reduction_accumulators());
        const auto output=app::emit_k0_output_setup(e, route, traversal, batch);
        const auto optimized=c::render_reference_assembly(output.optimized.instructions)
            +c::render_reference_assembly(output.optimized_staging.instructions)
            +c::render_reference_assembly(output.optimized_stores);
        const auto ordinary=c::render_reference_assembly(output.ordinary.instructions);
        const auto staging=c::render_reference_assembly(output.ordinary_staging.instructions);
        if (argc==2) {
            const fs::path out=argv[1];
            if (!fs::create_directory(out)) throw std::runtime_error("output already exists");
            save(out/"1.s", optimized);
            save(out/"2.s", ordinary);
            save(out/"3.s", staging);
            return 0;
        }

        const auto free_sizes=app::k0_reduction_index_inputs(e).free_sizes;
        const auto workspace=app::emit_k0_workspace(traversal, route, batch, tiles[0], tiles[1], free_sizes,
            output.ordinary.lanes);
        const auto stores=c::render_reference_assembly(workspace.stores);
        if (request=="--emit-output-setup-composition") {
            const fs::path out=argv[2];
            if (!fs::create_directory(out)) throw std::runtime_error("output already exists");
            fs::create_directory(out/"correct");
            fs::create_directory(out/"wrong");
            save(out/"correct"/"ordinary.s", ordinary+stores+staging);
            auto wrong=staging;
            constexpr std::string_view bias="ds_write_b32 v8, v4 offset:0";
            constexpr std::string_view scale="ds_write_b32 v8, v5 offset:1024";
            const auto bias_pos=wrong.find(bias), scale_pos=wrong.find(scale);
            if (bias_pos==wrong.npos || scale_pos==wrong.npos || bias_pos>=scale_pos)
                throw std::runtime_error("missing bias or scale write for order mutation");
            wrong.replace(scale_pos, scale.size(), bias);
            wrong.replace(bias_pos, bias.size(), scale);
            save(out/"wrong"/"ordinary.s", ordinary+stores+wrong);
            return 0;
        }

        auto aliases=app::k0_batch_aliases(route, batch, batch_registers);
        const auto bind=[&](c::register_name name) {
            aliases.sections.emplace_back(c::reference_alias{name.name, name.range});
        };
        for (const auto& role:{e.serial, tiles[0], tiles[1], c::register_name{"vgprValuC", make_vector_register_operand(register_index{0}, register_count{26})},
                output.ordinary.epilogue.scale_srd, output.ordinary.epilogue.bias_srd})
            bind(role);
        for (const auto& role:output.ordinary.epilogue.arguments()) bind(role);
        constexpr std::string_view symbol="output_setup_probe";
        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(aliases) << optimized << ordinary << stores << staging
            << "label_KernelEnd:\ns_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        save(argv[2], source.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
