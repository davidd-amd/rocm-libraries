// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include "batch-test-machine.hpp"
int main(int argc,char** argv) {
    using tensilelite::codegen::BatchTensor;
    using tensilelite::codegen::pointer_array_base;
    using tensilelite::codegen::s;
    using tensilelite::codegen::strided_batch_bases;
    using tensilelite::codegen::v;
    if(argc!=2) return 2;
    std::ifstream fixture(argv[1]); assert(fixture);
    std::uint64_t general,enabled,base,stride,batch,bytes,offset,matrix,expected;
    unsigned checks=0;
    while(fixture>>general>>enabled>>base>>stride>>batch>>bytes>>offset>>matrix>>expected) {
        Machine machine;
        machine.pair(s(0,2),base); machine.pair(s(2,2),offset);
        machine.regs[4]=batch; machine.regs[5]=stride;
        if(general) {
            if(enabled) {
                machine.memory.emplace(base+std::uint32_t(batch*8),matrix);
                machine.run(pointer_array_base(s(0,2),s(2,2),s(4),s(6,2)));
            }
        } else {
            const std::array tensors{BatchTensor{s(0,2),s(5),unsigned(bytes)}};
            machine.run(strided_batch_bases(tensors,s(4),s(6,2)));
        }
        assert(machine.pair(s(0,2))==expected);
        assert(machine.loads==(general && enabled?1u:0u));
        assert(machine.pair(s(2,2))==offset && machine.regs[4]==batch && machine.regs[5]==stride);
        ++checks;
    }
    assert(fixture.eof() && checks==192);
    unsigned rejections=0;
    for(const auto bad:{s(0,2),s(2,2),s(4,2),s(7,2),v(6,2),s(6)}) {
        try { (void)pointer_array_base(s(0,2),s(2,2),s(4),bad); }
        catch(const std::invalid_argument&) { ++rejections; }
    }
    assert(rejections==6);
    std::cerr<<"batch_fixture_checks="<<checks<<" alias_shape_rejections="<<rejections<<'\n';
    std::cout<<pointer_array_base(s(0,2),s(2,2),s(4),s(6,2));
}
