// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-batch-transport.hpp"

#include <iostream>

int main() {
    namespace cg=tensilelite::codegen;
    const auto entry=cg::emit_kernel_entry(cg::k0::entry_inputs(),cg::k0::entry_registers);
    auto arguments=cg::k0::emit_grouped_route(entry.bindings).packed_arguments;
    arguments.route=cg::ArgumentRoute::Ordinary;
    const cg::BatchReadScratch scratch{cg::s(16,2),cg::s(18,2),cg::s(20),cg::v(12)};
    const auto batch=cg::k0::emit_batch_addresses(arguments,entry.bindings,scratch);
    const auto aliases=cg::k0::batch_read_aliases();
    std::cout<<".text\n";
    cg::render_reference_aliases(std::cout,aliases);
    for(std::size_t index=0;index<batch.programs.size();++index) {
        if(index==2 || index==3) {
            cg::ReferenceProgram stub;
            stub.emit("s_mov_b64",{scratch.split_and_address,std::int64_t{0}});
            cg::render_reference_program(std::cout,stub,aliases);
        }
        std::cout<<"tl05_span_"<<index<<"_begin:\n";
        cg::render_reference_program(std::cout,batch.programs[index],aliases);
        std::cout<<"tl05_span_"<<index<<"_end:\n";
    }
    std::cout<<"s_endpgm\n";
    return !std::cout.good();
}
