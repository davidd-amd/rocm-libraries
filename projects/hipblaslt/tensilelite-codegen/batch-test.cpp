// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <map>
struct Machine {
    std::array<std::uint32_t,128> regs{};
    std::map<std::uint64_t,std::uint64_t> memory;
    bool carry=false;
    unsigned loads=0;
    std::uint64_t pair(tensilelite::codegen::Reg r) const { return regs.at(r.first)|(std::uint64_t(regs.at(r.first+1))<<32); }
    void pair(tensilelite::codegen::Reg r,std::uint64_t x) { regs.at(r.first)=x; regs.at(r.first+1)=x>>32; }
    std::uint32_t read(const tensilelite::codegen::Operand& x) const {
        if(const auto* r=std::get_if<tensilelite::codegen::Reg>(&x)) return regs.at(r->first);
        return std::uint32_t(std::get<std::int64_t>(x));
    }
    void run(const tensilelite::codegen::Sequence& program) {
        for(const auto& node:program.nodes()) {
            const auto& instruction=std::get<tensilelite::codegen::Instruction>(node);
            const auto& a=instruction.operands;
            const auto& op=instruction.opcode;
            if(op=="s_waitcnt") continue;
            const auto dest=std::get<tensilelite::codegen::Reg>(a.at(0));
            if(op=="s_mov_b32") regs.at(dest.first)=read(a.at(1));
            else if(op=="s_lshl_b64") pair(dest,pair(std::get<tensilelite::codegen::Reg>(a.at(1)))<<read(a.at(2)));
            else if(op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=std::uint64_t(read(a.at(1)))+read(a.at(2))+(op=="s_addc_u32"?carry:0);
                regs.at(dest.first)=sum; carry=sum>>32;
            } else if(op=="s_mul_i32" || op=="s_mul_hi_u32") {
                const auto product=std::uint64_t(read(a.at(1)))*read(a.at(2));
                regs.at(dest.first)=op=="s_mul_hi_u32"?product>>32:product;
            } else if(op=="s_load_dwordx2") {
                pair(dest,memory.at(pair(std::get<tensilelite::codegen::Reg>(a.at(1)))+read(a.at(2)))); ++loads;
            } else throw std::logic_error("unsupported batch test instruction");
        }
    }
};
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
