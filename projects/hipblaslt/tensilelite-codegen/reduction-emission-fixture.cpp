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

void save(const std::filesystem::path& path, std::string_view contents) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit|std::ios::badbit);
    file << contents;
}

} // namespace

int main(int argc, char** argv) {
    if (argc!=2 && (argc!=3 || std::string_view(argv[1])!="--emit-reduction-probe")) return 2;
    try {
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto route=app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::pointer_array);
        const auto batch=c::emit_batch_addresses(route, app::k0_batch_inputs(entry.bindings),
            app::resolve_k0_batch_registers());
        const auto reduction=app::emit_k0_reduction(entry.bindings, route, batch, app::allocate_k0_reduction_accumulators());
        if (argc==2) {
            const std::filesystem::path out=argv[1];
            if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
            for (std::size_t i=0;i<reduction.spans.size();++i)
                save(out/(std::to_string(i+1)+".s"), c::render_reference_assembly(reduction.spans[i]));
            return 0;
        }

        constexpr std::string_view symbol="reduction_probe";
        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(reduction.aliases);
        // This object checks syntax and bytes. The full generator supplies the
        // intervening workgroup, input-address, split and stagger stages.
        for (const auto& span:reduction.spans) source << c::render_reference_assembly(span);
        source << "s_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        save(argv[2], source.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
