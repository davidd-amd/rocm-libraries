// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "routing.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <map>
#include <random>
namespace {
struct scalar_machine {
    std::array<std::uint32_t, 128> scalar{};
    bool condition=false;
    std::uint32_t read(const tensilelite::codegen::instruction_operand& operand) const {
        if(const auto* reg=std::get_if<tensilelite::codegen::register_operand>(&operand)) return scalar.at(reg->first);
        return std::uint32_t(std::get<std::int64_t>(operand));
    }
    void run(const tensilelite::codegen::instruction_sequence& program) {
        std::map<std::string, std::size_t> labels;
        for(std::size_t i=0;i<program.nodes().size();++i)
            if(const auto* label=std::get_if<tensilelite::codegen::assembly_label>(&program.nodes()[i])) labels.emplace(label->name, i);
        for(std::size_t ip=0;ip<program.nodes().size();++ip) {
            if(std::holds_alternative<tensilelite::codegen::assembly_label>(program.nodes()[ip])) continue;
            const auto& instruction=std::get<tensilelite::codegen::assembly_instruction>(program.nodes()[ip]);
            const auto& a=instruction.operands; const auto& op=instruction.opcode;
            if(op=="s_cbranch_scc1" || op=="s_cbranch_scc0") {
                if(condition==(op=="s_cbranch_scc1")) ip=labels.at(std::get<std::string>(a[0]));
                continue;
            }
            if(op=="s_cmp_lg_u32") { condition=read(a[0])!=read(a[1]); continue; }
            if(op=="s_cmp_ge_u32") { condition=read(a[0])>=read(a[1]); continue; }
            if(op=="s_cmp_ge_i32") { condition=std::int32_t(read(a[0]))>=std::int32_t(read(a[1])); continue; }
            const auto destination=std::get<tensilelite::codegen::register_operand>(a[0]);
            std::uint32_t value=0;
            if(op=="s_mov_b32") value=read(a[1]);
            else if(op=="s_lshr_b32") value=read(a[1])>>(read(a[2])&31);
            else if(op=="s_lshl_b32") value=read(a[1])<<(read(a[2])&31);
            else if(op=="s_and_b32") value=read(a[1])&read(a[2]);
            else if(op=="s_or_b32") value=read(a[1])|read(a[2]);
            else if(op=="s_sub_u32" || op=="s_sub_i32") value=read(a[1])-read(a[2]);
            else if(op=="s_addc_u32") value=read(a[1])+read(a[2])+condition;
            else throw std::logic_error("unsupported scalar test instruction");
            scalar.at(destination.first)=value;
        }
    }
};
}
TEST_CASE("Scalar division rejects a vector or multiword operand",
          "[isolated-unit][division-binding]") {
    namespace c=tensilelite::codegen;
    using c::make_scalar_register_operand;
    using c::register_index;
    using c::register_count;
    const auto slot=[](unsigned i) { return make_scalar_register_operand(register_index{i}); };
    c::division_registers roles{slot(0), slot(1), slot(2), slot(3), slot(4), slot(5), slot(6)};
    SECTION("A vector denominator cannot drive a scalar comparison") {
        roles.denominator=c::make_vector_register_operand(register_index{1});
    }
    SECTION("A two word carry does not fit the scalar instruction operand") {
        roles.carry=make_scalar_register_operand(register_index{6}, register_count{2});
    }
    REQUIRE_THROWS_MATCHES(c::divide_u32(roles, "division"), std::invalid_argument,
                           Catch::Matchers::Message("division role shape"));
}
TEST_CASE("Scalar unsigned division matches CPU quotient and remainder", "[isolated-unit]") {
    using tensilelite::codegen::divide_u32;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    const auto division=divide_u32({make_scalar_register_operand(register_index{0}), make_scalar_register_operand(register_index{1}), make_scalar_register_operand(register_index{2}), make_scalar_register_operand(register_index{3}), make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{5}), make_scalar_register_operand(register_index{6})}, "test");
    for(const std::uint32_t numerator:{0u, 1u, 2u, 0x7fffffffu, 0x80000000u, 0xfffffffeu, 0xffffffffu})
        for(const std::uint32_t denominator:{1u, 2u, 3u, 0x7fffffffu, 0x80000000u, 0xffffffffu}) {
            scalar_machine machine; machine.scalar[0]=numerator; machine.scalar[1]=denominator;
            machine.run(division);
            CAPTURE(numerator, denominator);            REQUIRE(machine.scalar[2]==numerator/denominator);            REQUIRE(machine.scalar[3]==numerator%denominator);
        }
    std::mt19937 random(950);
    for(unsigned i=0;i<10000;++i) {
        const std::uint32_t numerator=random();
        const std::uint32_t generated=random(), denominator=generated?generated:1;
        scalar_machine machine; machine.scalar[0]=numerator; machine.scalar[1]=denominator;
        machine.run(division);
        CAPTURE(numerator, denominator);        REQUIRE(machine.scalar[2]==numerator/denominator);        REQUIRE(machine.scalar[3]==numerator%denominator);
    }
}

TEST_CASE("Flat workgroup routing recovers row, column, and batch", "[isolated-unit]") {
    using tensilelite::codegen::decode_flat_workgroups;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    const auto flat=decode_flat_workgroups({make_scalar_register_operand(register_index{0}), make_scalar_register_operand(register_index{10}), make_scalar_register_operand(register_index{11}), make_scalar_register_operand(register_index{2}), make_scalar_register_operand(register_index{3}), make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{12}), make_scalar_register_operand(register_index{13}), make_scalar_register_operand(register_index{14}), make_scalar_register_operand(register_index{15}), make_scalar_register_operand(register_index{16}), make_scalar_register_operand(register_index{17}), make_scalar_register_operand(register_index{18})}, "flat");
    for(unsigned m:{1, 31, 32, 33, 64, 65}) for(unsigned n:{1, 31, 32, 33, 64, 65})
        for(unsigned batch=0;batch<3;++batch) {
            const auto groups_m=(m+31)/32, groups_n=(n+31)/32;
            for(unsigned id=0;id<groups_m*groups_n;++id) {
                scalar_machine machine;
                machine.scalar[0]=id+batch*groups_m*groups_n; machine.scalar[10]=m; machine.scalar[11]=n;
                machine.run(flat);
                CAPTURE(m, n, id, batch);
                REQUIRE(machine.scalar[2]==id%groups_m);
                REQUIRE(machine.scalar[3]==id/groups_m);
                REQUIRE(machine.scalar[4]==batch);
            }
        }
}
