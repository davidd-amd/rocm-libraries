// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "descriptor.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
int main(int argc,char** argv) {
    using tensilelite::codegen::Argument;
    using tensilelite::codegen::KernelDescriptor;
    using tensilelite::codegen::ResourceUsage;
    using tensilelite::codegen::Sequence;
    using tensilelite::codegen::Value;
    using tensilelite::codegen::emit_descriptor;
    using tensilelite::codegen::emit_kernel;
    using tensilelite::app::k0_launch_argument_layout;
    using tensilelite::codegen::make_packed_launch_argument_layout;
    using tensilelite::codegen::v;
    if(argc!=2) return 2;
    const auto output=std::string(argv[1]);
    Sequence body;
    body.emit("v_mov_b32",{v(0),std::int64_t(0)});
    body.emit("s_endpgm");
    const ResourceUsage usage{5,1,4,0};
    const KernelDescriptor ordinary{"descriptor_ordinary_probe",usage};
    std::ofstream full(output+"/descriptor-ordinary.s");
    emit_kernel(full,body,k0_launch_argument_layout,ordinary);
    assert(full);
    constexpr std::array<Argument,2> arguments{{{"count",Value::U32},{"data",Value::F32Pointer}}};
    constexpr auto small=make_packed_launch_argument_layout(arguments);
    const KernelDescriptor alternate{"descriptor_alternate_probe",usage,{true,false,false,0},256,64,64};
    std::ofstream other(output+"/descriptor-alternate.s");
    emit_kernel(other,body,small,alternate);
    assert(other);
    std::ostringstream independent;
    emit_descriptor(independent,ordinary,k0_launch_argument_layout);
    assert(independent.str().find("v_mov_b32")==std::string::npos);
    unsigned rejected=0;
    const auto reject=[&](auto action) {
        std::ostringstream text;
        try { action(text); } catch(const std::invalid_argument&) { ++rejected; assert(text.str().empty()); return; }
        throw std::logic_error("invalid descriptor accepted");
    };
    for(const auto symbol:{"", "bad\nname", "7bad", "bad'name"}) {
        auto bad=ordinary;bad.symbol=symbol;
        reject([&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    }
    auto bad=ordinary;bad.registers.scalar=4;
    reject([&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.registers.vector=0;
    reject([&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.registers.accumulator_offset=2;
    reject([&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.registers.accumulator_offset=128;bad.registers.accumulator_count=1;
    reject([&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.entry.workitem_id=3;
    reject([&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    for(unsigned size:{0u,257u}) {
        bad=ordinary;bad.max_workgroup_size=size;
        reject([&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    }
    auto layout=k0_launch_argument_layout;layout.slots[8].offset+=4;
    reject([&](auto& text){emit_kernel(text,body,layout,ordinary);});
    layout=k0_launch_argument_layout;layout.segment_bytes=172;
    reject([&](auto& text){emit_kernel(text,body,layout,ordinary);});
    for(const auto name:{"", "bad\nname", "bad'name", "Gemm info"}) {
        auto invalid=k0_launch_argument_layout;invalid.slots[8].argument.name=name;
        reject([&](auto& text){emit_kernel(text,body,invalid,ordinary);});
    }
    Sequence too_large;too_large.emit("v_mov_b32",{v(2),std::int64_t(0)});
    reject([&](auto& text){emit_kernel(text,too_large,k0_launch_argument_layout,ordinary);});
    assert(rejected==18);
    std::cout<<"descriptor_profiles=2 rejection_checks="<<rejected<<'\n';
}
