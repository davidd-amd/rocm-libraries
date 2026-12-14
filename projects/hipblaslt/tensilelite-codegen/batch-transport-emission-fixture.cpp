// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"
#include "app/k0-descriptor.hpp"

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
    if (argc!=2 && (argc!=3 || std::string_view(argv[1])!="--emit-batch-transport-probe")) return 2;
    try {
        const auto entry=c::emit_kernel_entry(app::k0_entry_inputs, app::k0_entry_registers);
        const auto args=app::k0_ordinary_routed_arguments(entry.bindings, c::argument_form::pointer_array);
        const auto in=app::k0_batch_inputs(entry.bindings);
        const auto registers=app::resolve_k0_batch_registers();
        const auto batch=c::emit_batch_addresses(args, in, registers);
        const std::array fragments{&batch.prepad, &batch.a_tile, &batch.a_descriptor_b_tile,
            &batch.b_descriptor_offsets, &batch.cd};
        std::array<std::string, fragments.size()> spans;
        for (std::size_t i=0;i<fragments.size();++i)
            spans[i]=c::render_reference_assembly(*fragments[i]);
        if (argc==2) {
            const std::filesystem::path out=argv[1];
            if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
            for (std::size_t i=0;i<spans.size();++i)
                save(out/(std::to_string(i+1)+".s"), spans[i]);
            return 0;
        }

        constexpr std::string_view symbol="batch_transport_probe";
        constexpr auto split_fixture="s_mov_b64 s[16:17], 0 // Split offset supplied by TL-09\n";
        std::ostringstream source;
        source << ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n.text\n.globl " << symbol
            << "\n.p2align 8\n.type " << symbol << ",@function\n" << symbol << ":\n"
            << c::render_reference_assembly(app::k0_batch_aliases(args, in, registers))
            << spans[0] << spans[1] << split_fixture << spans[2] << split_fixture << spans[3]
            << spans[4] << "s_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
        const c::kernel_descriptor descriptor{symbol, app::k0_reference_descriptor.registers};
        c::emit_descriptor(source, descriptor, app::k0_launch_argument_layout);
        save(argv[2], source.str());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
