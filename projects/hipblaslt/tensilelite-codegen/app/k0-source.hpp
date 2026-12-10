// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "../reference-assembly.hpp"

namespace tensilelite::app {

enum class K0SourceProfile { historical, product };

struct K0Region {
    std::string_view owner,name;
    std::size_t begin,end; // Byte interval in the generated assembly.
};

class K0Source {
    std::ostream& stream;
    std::vector<K0Region>* regions;

public:
    K0Source(std::ostream& out,std::vector<K0Region>* record) : stream(out),regions(record) {}

    template<class Emit>
    void write(std::string_view owner,std::string_view name,Emit emit) {
        if (!regions) {
            emit(stream);
            return;
        }
        const auto begin=stream.tellp();
        emit(stream);
        const auto end=stream.tellp();
        if (begin<0 || end<=begin)
            throw std::runtime_error("K0 region produced no assembly: "+std::string(name));
        regions->push_back({owner,name,static_cast<std::size_t>(begin),static_cast<std::size_t>(end)});
    }

    void append(std::string_view owner,std::string_view name,const codegen::KernelAssembly& assembly) {
        write(owner,name,[&](std::ostream& out) { out << codegen::render_reference_assembly(assembly); });
    }
};

} // namespace tensilelite::app
