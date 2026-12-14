// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-external-arguments.hpp"
#include "descriptor.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
constexpr std::string_view symbol="external_arguments_probe";

void save(const std::filesystem::path& path, std::string_view bytes) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << bytes;
}

unsigned scalar_count(std::initializer_list<const c::kernel_assembly*> fragments) {
    unsigned used=0;
    for (const auto* fragment:fragments)
        for (const auto& section:fragment->sections)
            if (const auto* instructions=std::get_if<c::reference_instructions>(&section))
                used=std::max(used, c::resources(instructions->sequence, 0, 0).scalar);
    return used;
}

} // namespace

int main(int argc, char** argv) {
    if (argc!=2 && argc!=3) return 2;
    try {
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto r=app::resolve_k0_grouped_registers(entry.bindings);
        const auto selection=c::emit_grouped_selection(entry.bindings,
            {app::k0_packed_record.record_bytes(), app::k0_external_record.record_bytes}, r.selection, app::k0_grouped_labels);
        const auto named=app::k0_external_registers(r.packed.fields);
        const auto external=c::emit_external_arguments(selection, selection.table_base, app::k0_external_record, named);
        const auto owned=c::render_reference_assembly(external.instructions);
        if (argc==2) {
            const std::filesystem::path out=argv[1];
            if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
            save(out/"1.s", owned);
            return 0;
        }

        const auto packed=c::emit_grouped_arguments(selection, app::k0_packed_record, r.packed);
        const auto usage=scalar_count({&selection.instructions, &packed.instructions, &external.instructions});
        const c::kernel_descriptor descriptor{symbol, {usage, 1, 4, 0}, {}};
        std::ostringstream declarations;
        c::emit_descriptor(declarations, descriptor, app::k0_launch_argument_layout);
        const auto command=std::string_view(argv[1]);
        if (command=="--emit-declarations") {
            save(argv[2], declarations.str());
            return 0;
        }
        if (command!="--emit-external-arguments-probe") return 2;

        c::kernel_assembly aliases;
        const auto& e=entry.bindings;
        for (const auto alias:{e.argument_base, e.workgroups, e.arg_type, e.gsu, named.d, named.c, named.a, named.b,
                named.stride_d, named.stride_c, named.stride_a, named.stride_b, named.alpha})
            aliases.sections.emplace_back(c::reference_alias{alias.name, alias.range});
        std::ostringstream assembly;
        assembly << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(aliases)
            // Model the scalar route state supplied by the entry prologue.
            << "s_mov_b32 " << e.gemm_count << ", 2\ns_mov_b32 " << e.arg_type.range << ", 2\n"
            << "s_mov_b32 " << e.gsu.range << ", 1\n"
            << c::render_reference_assembly(selection.instructions)
            << c::render_reference_assembly(packed.instructions) << owned
            // The wait before the common consumer belongs to TL-07.
            << "s_waitcnt lgkmcnt(0)\n"
            << c::render_reference_assembly(c::emit_grouped_route_join(selection.labels))
            << "s_endpgm\n.size " << symbol << ", .-" << symbol << '\n' << declarations.str();
        save(argv[2], assembly.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
