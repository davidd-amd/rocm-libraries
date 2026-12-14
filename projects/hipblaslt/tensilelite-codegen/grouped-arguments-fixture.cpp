// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped-arguments.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;

void save(const std::filesystem::path& path, std::string_view bytes) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << bytes;
}

} // namespace

int main(int argc, char** argv) {
    if (argc!=2 && argc!=3) return 2;
    try {
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto registers=app::resolve_k0_grouped_registers(entry.bindings);
        constexpr unsigned k0_external_probe_stride=228; // TL-04a supplies the record layout.
        const auto grouped=c::emit_grouped_selection(entry.bindings,
            {app::k0_packed_record.record_bytes(), k0_external_probe_stride},
            registers.selection, app::k0_grouped_labels);
        const auto loaded=c::emit_grouped_arguments(grouped, app::k0_packed_record, registers.packed);
        const auto owned=c::render_reference_assembly(grouped.instructions)+c::render_reference_assembly(loaded.instructions);
        const auto join=c::render_reference_assembly(c::emit_grouped_route_join(grouped.labels));
        if (argc==3) {
            if (std::string_view(argv[1])!="--emit-grouped-arguments-probe") return 2;
            c::kernel_assembly aliases;
            const auto& r=entry.bindings;
            for (const auto named:{r.argument_base, r.workgroups, r.arg_type, r.gsu})
                aliases.sections.emplace_back(c::reference_alias{named.name, named.range});
            std::ostringstream assembly;
            assembly << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n"
                << ".globl grouped_arguments_probe\n.type grouped_arguments_probe,@function\ngrouped_arguments_probe:\n"
                << c::render_reference_assembly(aliases) << owned
                // The adjacent branch and wait have their own ticket-owned spans.
                << grouped.labels.load_external << ":\ns_endpgm\n"
                << grouped.labels.load_end << ":\ns_waitcnt lgkmcnt(0)\n"
                << join << "s_endpgm\n";
            save(argv[2], assembly.str());
            return 0;
        }
        const std::filesystem::path out=argv[1];
        if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
        save(out/"1.s", owned);
        save(out/"2.s", join);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
