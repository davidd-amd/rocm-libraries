// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-split-count.hpp"
#include "split-counts.hpp"

#include <cassert>
#include <stdexcept>

namespace cg = tensilelite::codegen;

int main() {
    const cg::SplitCountRequest request{
        {{cg::s(27),"k"},{cg::s(46),"gsu"},{cg::s(6,2),"split"},
         {cg::s(12),"count"},{cg::s(13),"saved"}},
        {32,{0xfff,0x4000,0x8000},"done","tail_coalesced","tail_done"},
        {cg::s(16),cg::v(6),cg::v(7),cg::s(72),cg::s(73),cg::s(74),cg::v(14),cg::v(15)}
    };
    const auto native_divider=cg::emit_full_split_division(request);
    const auto& native_instructions=native_divider.instructions.nodes();

    cg::llvm_split_count_input input{
        "split_count_kernel","s_mov_b32 s27, 320\n","s_mov_b32 s2, s13\ns_endpgm\n",
        32,0xfff,27,46,12,13,6,7,16,6,7,true
    };
    const auto original=cg::lower_llvm_split_count(input);
    assert(std::ranges::equal(original.opcodes,cg::native_split_count_opcodes));
    assert(original.divider_opcodes.size()==native_instructions.size());
    for(std::size_t i=0;i<native_instructions.size();++i)
        assert(original.divider_opcodes[i]==std::get<cg::Instruction>(native_instructions[i]).opcode);
    assert(original.ir.find("retained divider")==std::string::npos);
    assert(original.ir.find("call float @llvm.amdgcn.rcp.f32")!=std::string::npos);
    assert(original.ir.find("fptoui float")!=std::string::npos);
    assert(original.ir.find("call i64 @llvm.amdgcn.icmp")!=std::string::npos);
    assert(original.ir.find("call void @llvm.write_register.i64")!=std::string::npos);
    assert(original.ir.find("call i32 @llvm.amdgcn.set.inactive")!=std::string::npos);
    assert(original.ir.find("call i32 @llvm.amdgcn.readfirstlane")!=std::string::npos);
    assert(original.ir.find("define amdgpu_kernel void @split_count_kernel")!=std::string::npos);
    assert(original.ir.find("udiv i32 %effective_k, 32")!=std::string::npos);
    assert(original.ir.find("i32 %whole_tiles")!=std::string::npos);
    assert(original.ir.find("select i1 %receives_extra")!=std::string::npos);
    assert(original.ir.find("phi i32")!=std::string::npos);

    input.depth_u=64;
    input.vector_quotient=10;
    input.vector_remainder=11;
    const auto alternative=cg::lower_llvm_split_count(input);
    assert(std::ranges::equal(alternative.opcodes,cg::native_split_count_opcodes));
    assert(alternative.divider_opcodes==original.divider_opcodes);
    assert(alternative.ir.find("udiv i32 %effective_k, 64")!=std::string::npos);

    input.depth_u=48;
    try {
        static_cast<void>(cg::lower_llvm_split_count(input));
        assert(false);
    } catch(const std::invalid_argument&) {
    }
}
