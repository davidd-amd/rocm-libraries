// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reference-assembly.hpp"

namespace tensilelite::app {

enum class k0_source_profile { historical, product };

struct k0_region {
    std::string_view owner, name;
    std::size_t begin, end; // Byte interval in the generated assembly.
};

class k0_source {
    std::ostream& stream;
    std::vector<k0_region>* regions;

public:
    k0_source(std::ostream& out, std::vector<k0_region>* record) : stream(out), regions(record) {}

    template<class emitter_type>
    void write(std::string_view owner, std::string_view name, emitter_type emit) {
        if (!regions) {
            emit(stream);
            return;
        }
        const auto begin=stream.tellp();
        emit(stream);
        const auto end=stream.tellp();
        if (begin<0 || end<=begin)
            throw std::runtime_error("K0 region produced no assembly: "+std::string(name));
        regions->push_back({owner, name, static_cast<std::size_t>(begin), static_cast<std::size_t>(end)});
    }

    void append(std::string_view owner, std::string_view name, const codegen::kernel_assembly& assembly) {
        write(owner, name, [&](std::ostream& out) { out << codegen::render_reference_assembly(assembly); });
    }
};

} // namespace tensilelite::app
