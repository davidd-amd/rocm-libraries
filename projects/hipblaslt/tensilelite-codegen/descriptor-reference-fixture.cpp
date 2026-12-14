// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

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
    try {
        const auto& descriptor=app::k0_reference_descriptor;
        const auto& layout=app::k0_launch_argument_layout;
        std::ostringstream descriptor_text, metadata_text;
        c::emit_launch_descriptor(descriptor_text, descriptor, layout);
        c::emit_launch_metadata(metadata_text, descriptor, layout);
        if (argc==2) {
            const std::filesystem::path out=argv[1];
            if (!std::filesystem::create_directory(out)) throw std::runtime_error("output already exists");
            save(out/"1.s", descriptor_text.str());
            save(out/"2.s", metadata_text.str());
        } else if (argc==3 && std::string_view(argv[1])=="--emit-descriptor-reference-probe") {
            const auto symbol=descriptor.symbol;
            const c::kernel_assembly header{{c::reference_heading{descriptor.target, symbol}}};
            std::ostringstream source;
            source << c::render_reference_assembly(header) << descriptor_text.str() << ".text\n"
                << metadata_text.str() << symbol << ":\n  s_endpgm\n.size " << symbol << ", .-" << symbol << '\n';
            save(argv[2], source.str());
        } else {
            return 2;
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
