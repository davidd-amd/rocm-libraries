// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-grouped.hpp"
#include "pinned-host-record.hpp"

#include <cassert>
#include <cstring>
#include <sstream>

namespace codegen=tensilelite::codegen;

namespace {
using Field=codegen::ExternalField;
constexpr auto external=codegen::k0::external_layout;
using HostRecord=pinned_host::DeviceUserArguments<float>;

constexpr std::array expected_ordinary_offsets{
    0u,4u,8u,12u,16u,20u,24u,28u,32u,40u,48u,52u,56u,60u,64u,68u,72u,
    80u,88u,92u,96u,100u,104u,112u,120u,124u,128u,132u,136u,140u,148u,156u,164u};
constexpr auto ordinary=tensilelite::app::k0_launch_argument_layout;
static_assert(expected_ordinary_offsets.size()==ordinary.slots.size());
static_assert([] {
    for(std::size_t i=0;i<ordinary.slots.size();++i)
        if(ordinary.slots[i].offset!=expected_ordinary_offsets[i]) return false;
    return ordinary.segment_bytes==176;
}());
static_assert(external.stride==228 && sizeof(HostRecord)==196);
static_assert(external.field_address(1,Field::a)==260 && external.field_address(1,Field::beta)==324);
static_assert(external.field(Field::a).offset==32 && external.field(Field::b).offset==40);
static_assert(external.field(Field::alpha).offset==80 && external.field(Field::beta).offset==96);
static_assert(external.field(Field::scale_alpha_vector).offset==144 && external.field(Field::bias).offset==152);
static_assert(external.field(Field::bias_type).offset==160 && external.field(Field::stride_bias).offset==164);
static_assert(external.field(Field::activation_alpha).offset==184 && external.field(Field::activation_beta).offset==188);
static_assert(external.field(Field::activation_type).offset==192);

template<class Operation>
void rejects(Operation operation) {
    try {
        operation();
        assert(false && "invalid external loader input was accepted");
    } catch(const std::invalid_argument&) {
    }
}

void check_record_address() {
    constexpr std::uint64_t first=0x123456789abcdef0, second=0x23456789abcdef01;
    constexpr std::uint32_t first_beta=0x3f800000, second_beta=0x40000000;
    std::array<unsigned char,456> bytes{};
    std::memcpy(bytes.data()+32,&first,sizeof(first));
    std::memcpy(bytes.data()+260,&second,sizeof(second));
    std::memcpy(bytes.data()+96,&first_beta,sizeof(first_beta));
    std::memcpy(bytes.data()+324,&second_beta,sizeof(second_beta));

    for(unsigned index:{0u,1u}) {
        std::uint64_t pointer=0;
        std::uint32_t beta=0;
        std::memcpy(&pointer,bytes.data()+external.field_address(index,Field::a),sizeof(pointer));
        std::memcpy(&beta,bytes.data()+external.field_address(index,Field::beta),sizeof(beta));
        assert(pointer==(index==0 ? first : second));
        assert(beta==(index==0 ? first_beta : second_beta));
    }
    std::uint64_t wrong=0;
    std::memcpy(&wrong,bytes.data()+sizeof(HostRecord)+32,sizeof(wrong));
    assert(wrong!=second);
    rejects([&] { external.field_address(1u<<31,Field::a); });
}

void check_ordinary_pointer_array() {
    constexpr std::array<std::string_view,4> names{"batchOffsetD","batchOffsetC","batchOffsetA","batchOffsetB"};
    constexpr std::array offsets{140u,148u,156u,164u};
    for(std::size_t i=0;i<offsets.size();++i) {
        const auto slot=ordinary.slots[ordinary.slots.size()-offsets.size()+i];
        assert(slot.argument.name==names[i] && slot.offset==offsets[i]);
        assert(slot.argument.type==codegen::Value::U64);
    }
}

void check_loader() {
    const codegen::GroupedSelection selected{
        {},codegen::s(64),codegen::s(6),codegen::s(12,2),codegen::s(7),codegen::s(8,4)};
    const auto external_records=codegen::s(20,2);
    const codegen::ExternalLoadRegisters registers{
        codegen::s(24,2),codegen::s(65),
        {codegen::s(30,2)},{codegen::s(32,2)},{codegen::s(34,2)},{codegen::s(36,2)},
        {codegen::s(38,2)},{codegen::s(40,2)},{codegen::s(42,2)},{codegen::s(44,2)},
        {codegen::s(46)},codegen::s(47)};
    auto layout=external;
    layout.stride=232;
    layout.slots[static_cast<unsigned>(Field::beta)].offset=100;
    const auto names=codegen::k0::grouped_names();
    const auto route=codegen::emit_external_arguments(selected,external_records,layout,registers,names);
    assert(route.route==codegen::ArgumentRoute::GroupedExternal);
    assert(route.record_base.first==24 && route.local_workgroup.first==6);
    assert(!route.batch_byte_offsets && route.live_problem_index->first==64);
    const auto& field=route.fields;
    const std::array actual{field.m.first,field.n.first,field.batch_count.first,field.k.first,
        field.a.first,field.b.first,field.c.first,field.d.first,field.alpha.first,field.beta.first,
        field.stride_a0.first,field.stride_a1.first,field.stride_b0.first,field.stride_b1.first,
        field.stride_c0.first,field.stride_c1.first,field.stride_d0.first,field.stride_d1.first};
    const std::array expected{8u,9u,10u,11u,34u,36u,32u,30u,46u,47u,
        42u,43u,44u,45u,40u,41u,38u,39u};
    assert(actual==expected);
    std::ostringstream text;
    const std::array<codegen::ReferenceAlias,1> aliases{{{names.table_base,registers.record_base}}};
    codegen::render_reference_program(text,route.instructions,aliases);
    const auto emitted=text.str();
    assert(emitted.find("s_mul_i32 s65, s64, 232\n")!=std::string::npos);
    assert(emitted.find("s_mov_b64 s[sgprKernArgAddress:sgprKernArgAddress+1], s[20:21]\n")!=std::string::npos);
    assert(emitted.find("s_load_dwordx2 s[34:35], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x20\n")!=std::string::npos);
    assert(emitted.find("s_load_dword s47, s[sgprKernArgAddress:sgprKernArgAddress+1], 100")!=std::string::npos);

    auto bad_layout=layout;
    bad_layout.stride=192;
    rejects([&] { codegen::emit_external_arguments(selected,external_records,bad_layout,registers,names); });
    bad_layout=layout;
    bad_layout.slots[static_cast<unsigned>(Field::a)].offset=34;
    rejects([&] { codegen::emit_external_arguments(selected,external_records,bad_layout,registers,names); });
    auto bad_registers=registers;
    bad_registers.record_base=codegen::s(8,2);
    rejects([&] { codegen::emit_external_arguments(selected,external_records,layout,bad_registers,names); });
    bad_registers=registers;
    bad_registers.a.reg=codegen::s(34);
    rejects([&] { codegen::emit_external_arguments(selected,external_records,layout,bad_registers,names); });
    bad_registers=registers;
    bad_registers.index_scratch=codegen::s(6);
    rejects([&] { codegen::emit_external_arguments(selected,external_records,layout,bad_registers,names); });
}
}

int main() {
    check_record_address();
    check_ordinary_pointer_array();
    check_loader();
}
