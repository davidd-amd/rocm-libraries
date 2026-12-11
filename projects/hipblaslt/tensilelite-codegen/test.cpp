// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "batch.hpp"
#include <cassert>
#include <limits>
#include <random>
#include <iostream>
namespace {
struct Machine {
    std::array<std::uint32_t,128> scalar{},vector{};
    bool carry=false;
    std::uint32_t read(const tensilelite::codegen::Operand& value) const {
        if(const auto* reg=std::get_if<tensilelite::codegen::Reg>(&value))
            return reg->bank==tensilelite::codegen::Bank::Scalar?scalar.at(reg->first):vector.at(reg->first);
        return static_cast<std::uint32_t>(std::get<std::int64_t>(value));
    }
    void run(const tensilelite::codegen::Sequence& program) {
        for(const auto& node:program.nodes()) {
            const auto& instruction=std::get<tensilelite::codegen::Instruction>(node);
            const auto& a=instruction.operands;
            const auto destination=std::get<tensilelite::codegen::Reg>(a.at(0));
            std::uint32_t result=0;
            if(instruction.opcode=="v_mov_b32") result=read(a.at(1));
            else if(instruction.opcode=="v_mul_lo_u32") result=std::uint64_t(read(a.at(1)))*read(a.at(2));
            else if(instruction.opcode=="v_mul_hi_u32") result=(std::uint64_t(read(a.at(1)))*read(a.at(2)))>>32;
            else if(instruction.opcode=="v_add_co_u32" || instruction.opcode=="v_addc_co_u32") {
                const auto sum=std::uint64_t(read(a.at(2)))+read(a.at(3))+
                    (instruction.opcode=="v_addc_co_u32"?carry:0);
                result=std::uint32_t(sum); carry=sum>>32;
            } else if(instruction.opcode=="v_lshlrev_b64") {
                const auto source=std::get<tensilelite::codegen::Reg>(a.at(2));
                const auto value=(std::uint64_t(vector.at(source.first+1))<<32)|vector.at(source.first);
                const auto shifted=value<<read(a.at(1));
                vector.at(destination.first)=std::uint32_t(shifted);
                vector.at(destination.first+1)=std::uint32_t(shifted>>32);
                continue;
            } else throw std::logic_error("unimplemented CPU test instruction");
            vector.at(destination.first)=result;
        }
    }
};
}
int main() {

    unsigned checks=0;
    auto reject=[&](auto action) {
        bool rejected=false; try { action(); } catch(const std::exception&) { rejected=true; }
        assert(rejected); ++checks;
    };
    reject([] { (void)tensilelite::codegen::load_argument(tensilelite::app::k0_launch_argument_layout.find("A"),tensilelite::codegen::v(0,2),tensilelite::codegen::s(0,2)); });
    reject([] { (void)tensilelite::codegen::load_argument(tensilelite::app::k0_launch_argument_layout.find("A"),tensilelite::codegen::s(16,2),tensilelite::codegen::s(1,2)); });
    reject([] { (void)tensilelite::codegen::load_argument(tensilelite::app::k0_launch_argument_layout.find("A"),tensilelite::codegen::s(0,2),tensilelite::codegen::s(0,2)); });
    reject([] { (void)tensilelite::codegen::Reg{tensilelite::codegen::Bank::Vector,std::numeric_limits<unsigned>::max(),2}.part(1); });
    reject([] { (void)tensilelite::codegen::tensor_address(tensilelite::codegen::v(4,2),tensilelite::codegen::s(16,2),{{tensilelite::codegen::v(4),tensilelite::codegen::s(20)}},2,tensilelite::codegen::v(6,2)); });
    reject([] { (void)tensilelite::codegen::tensor_address(tensilelite::codegen::v(4,2),tensilelite::codegen::s(16,2),{{tensilelite::codegen::v(6),tensilelite::codegen::s(20)}},2,tensilelite::codegen::v(6,2)); });
    reject([] { (void)tensilelite::codegen::tensor_address(tensilelite::codegen::v(4,2),tensilelite::codegen::s(16,2),{{tensilelite::codegen::v(1),tensilelite::codegen::s(20)}},2,tensilelite::codegen::v(5,2)); });
    reject([] { (void)tensilelite::codegen::tensor_address(tensilelite::codegen::v(4,2),tensilelite::codegen::s(16,2),{{tensilelite::codegen::v(1),tensilelite::codegen::s(20)},{tensilelite::codegen::v(7),tensilelite::codegen::s(21)}},2,tensilelite::codegen::v(6,2)); });
    constexpr auto a=tensilelite::app::k0_launch_argument_layout.find("A");
    static_assert(a.argument.type==tensilelite::codegen::Value::F16Pointer);
    static_assert(tensilelite::codegen::bytes(a.argument.type)==8 && a.offset==32);
    static_assert([] {
        tensilelite::codegen::validate_argument_load(tensilelite::app::k0_launch_argument_layout.find("A"),
            tensilelite::codegen::s(24,2),tensilelite::codegen::s(0,2));
        return true;
    }());
    std::ostringstream k0_load;
    k0_load<<tensilelite::codegen::load_argument(a,tensilelite::codegen::s(24,2),tensilelite::codegen::s(0,2));
    assert(k0_load.str()=="  s_load_dwordx2 s[24:25], s[0:1], 32\n");

    constexpr std::array<tensilelite::codegen::Argument,2> arguments{{
        {"count",tensilelite::codegen::Value::U32}, {"data",tensilelite::codegen::Value::F32Pointer}
    }};
    constexpr auto layout=tensilelite::codegen::make_packed_launch_argument_layout(arguments);
    static_assert(layout.find("data").offset==4 && layout.payload_bytes==12);
    static_assert(layout.segment_bytes==16 && layout.segment_alignment==8);
    auto short_layout=layout;
    short_layout.payload_bytes=11;
    std::ostringstream invalid_output;
    reject([&] { tensilelite::codegen::argument_metadata(invalid_output,short_layout); });
    assert(invalid_output.str().empty());
    std::ostringstream metadata;
    tensilelite::codegen::argument_metadata(metadata,layout);
    assert(metadata.str()==
        "    .args:\n"
        "      - .name: 'count'\n"
        "        .size: 4\n"
        "        .offset: 0\n"
        "        .value_kind: by_value\n"
        "        .value_type: u32\n"
        "      - .name: 'data'\n"
        "        .size: 8\n"
        "        .offset: 4\n"
        "        .value_kind: global_buffer\n"
        "        .value_type: f32\n"
        "        .address_space: generic\n");
    reject([&] { (void)layout.find("A"); });
    reject([] {
        (void)tensilelite::codegen::make_packed_launch_argument_layout(std::array{tensilelite::codegen::Argument{"x",tensilelite::codegen::Value::U32},tensilelite::codegen::Argument{"x",tensilelite::codegen::Value::U64}});
    });

    std::ostringstream descriptor;
    tensilelite::codegen::emit_descriptor(descriptor,tensilelite::codegen::KernelDescriptor{"synthetic_probe",{5,1,4,0}},layout);
    assert(descriptor.str().find("  .amdhsa_kernarg_size 16\n")!=std::string::npos);
    assert(descriptor.str().find(metadata.str())!=std::string::npos);

    std::ostringstream batch;
    batch<<tensilelite::codegen::pointer_array_base(tensilelite::codegen::s(0,2),tensilelite::codegen::s(2,2),tensilelite::codegen::s(4),tensilelite::codegen::s(6,2));
    assert(batch.str()==
        "  s_mul_i32 s6, s4, 8\n"
        "  s_mov_b32 s7, 0\n"
        "  s_add_u32 s6, s6, s0\n"
        "  s_addc_u32 s7, s7, s1\n"
        "  s_load_dwordx2 s[0:1], s[6:7], 0\n"
        "  s_waitcnt lgkmcnt(0)\n"
        "  s_add_u32 s0, s0, s2\n"
        "  s_addc_u32 s1, s1, s3\n");
    reject([] { (void)tensilelite::codegen::pointer_array_base(tensilelite::codegen::s(0,2),tensilelite::codegen::s(2,2),tensilelite::codegen::s(4),tensilelite::codegen::s(4,2)); });
    std::mt19937 random(950);
    for(unsigned bytes:{2,4}) {
        const auto program=tensilelite::codegen::tensor_address(tensilelite::codegen::v(4,2),tensilelite::codegen::s(16,2),{{tensilelite::codegen::v(1),tensilelite::codegen::s(20)},{tensilelite::codegen::v(2),tensilelite::codegen::s(21)}},bytes,tensilelite::codegen::v(6,2));
        for(unsigned i=0;i<10000;++i) {
            Machine machine;
            const auto base=(std::uint64_t(random())<<32)|random();
            const std::uint32_t x=random(),y=random(),sx=random(),sy=random();
            machine.scalar[16]=std::uint32_t(base); machine.scalar[17]=std::uint32_t(base>>32);
            machine.scalar[20]=sx; machine.scalar[21]=sy; machine.vector[1]=x; machine.vector[2]=y;
            machine.run(program);
            const auto actual=(std::uint64_t(machine.vector[5])<<32)|machine.vector[4];
            const auto expected=base+(std::uint64_t(x)*sx+std::uint64_t(y)*sy)*bytes;
            assert(actual==expected); ++checks;
        }
    }
    for(const auto& slot : tensilelite::app::k0_launch_argument_layout.slots)
        std::cout<<slot.argument.name<<'\t'<<slot.offset<<'\t'<<tensilelite::codegen::bytes(slot.argument.type)<<'\n';
    std::cerr<<"checks="<<checks<<'\n';
}
