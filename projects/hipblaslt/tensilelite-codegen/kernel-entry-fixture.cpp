// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-entry.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

namespace app=tensilelite::app;
namespace c=tensilelite::codegen;

void assembly_probe(std::ostream& out, const c::kernel_entry& entry) {
    const auto& r=app::k0_entry_registers;
    c::kernel_assembly aliases;
    for (auto named : {r.kernarg, r.workgroups, r.wgm, r.stagger, r.gsu, r.arg_type, r.serial, r.grouped_n})
        aliases.sections.emplace_back(c::reference_alias{named.name, named.range});
    out << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n"
        << ".globl kernel_entry_probe\n.type kernel_entry_probe,@function\nkernel_entry_probe:\n"
        << c::render_reference_assembly(aliases)
        << c::render_reference_assembly(entry.legacy) << c::render_reference_assembly(entry.preload)
        << c::render_reference_assembly(entry.common) << c::render_reference_assembly(entry.dispatch);
    // Stub the adjacent ordinary and grouped bodies so both branch targets
    // resolve. Their real loads and waits are covered by later tickets.
    out << "s_endpgm\n" << app::k0_entry_inputs.labels.grouped << ":\n"
        << "s_mov_b32 " << r.grouped_n.range << ", 1\ns_waitcnt lgkmcnt(0)\n"
        << c::render_reference_assembly(entry.grouped_early_stop) << "s_endpgm\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc!=2) return 2;
    try {
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        if (std::string_view(argv[1])=="--assembly") {
            assembly_probe(std::cout, entry);
            return 0;
        }
        const std::filesystem::path dir=argv[1];
        if (!std::filesystem::create_directory(dir)) throw std::runtime_error("output already exists");
        const std::array spans{c::render_reference_assembly(entry.legacy)
                              +c::render_reference_assembly(entry.preload)
                              +c::render_reference_assembly(entry.common),
            c::render_reference_assembly(entry.dispatch), c::render_reference_assembly(entry.grouped_early_stop)};
        for (std::size_t i=0;i<spans.size();++i) {
            std::ofstream file(dir/(std::to_string(i+1)+".s"), std::ios::binary);
            file.exceptions(std::ios::failbit|std::ios::badbit);
            file << spans[i];
        }
    } catch (const std::exception& exc) {
        std::cerr << exc.what() << '\n';
        return 1;
    }
}
