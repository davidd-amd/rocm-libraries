// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "batch.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <fstream>
#include <map>

namespace {
struct instruction_machine {
    std::array<std::uint32_t, 128> regs{};
    std::map<std::uint64_t, std::uint64_t> memory;
    bool carry=false;
    unsigned loads=0;
    std::uint64_t pair(tensilelite::codegen::register_operand r) const { return regs.at(r.first)|(std::uint64_t(regs.at(r.first+1))<<32); }
    void pair(tensilelite::codegen::register_operand r, std::uint64_t x) { regs.at(r.first)=x; regs.at(r.first+1)=x>>32; }
    std::uint32_t read(const tensilelite::codegen::instruction_operand& x) const {
        if(const auto* r=std::get_if<tensilelite::codegen::register_operand>(&x)) return regs.at(r->first);
        return std::uint32_t(std::get<std::int64_t>(x));
    }
    void run(const tensilelite::codegen::instruction_sequence& program) {
        for(const auto& node:program.nodes()) {
            const auto& instruction=std::get<tensilelite::codegen::assembly_instruction>(node);
            const auto& a=instruction.operands;
            const auto& op=instruction.opcode;
            if(op=="s_waitcnt") continue;
            const auto dest=std::get<tensilelite::codegen::register_operand>(a.at(0));
            if(op=="s_mov_b32") regs.at(dest.first)=read(a.at(1));
            else if(op=="s_lshl_b64") pair(dest, pair(std::get<tensilelite::codegen::register_operand>(a.at(1)))<<read(a.at(2)));
            else if(op=="s_add_u32" || op=="s_addc_u32") {
                const auto sum=std::uint64_t(read(a.at(1)))+read(a.at(2))+(op=="s_addc_u32"?carry:0);
                regs.at(dest.first)=sum; carry=sum>>32;
            } else if(op=="s_mul_i32" || op=="s_mul_hi_u32") {
                const auto product=std::uint64_t(read(a.at(1)))*read(a.at(2));
                regs.at(dest.first)=op=="s_mul_hi_u32"?product>>32:product;
            } else if(op=="s_load_dwordx2") {
                pair(dest, memory.at(pair(std::get<tensilelite::codegen::register_operand>(a.at(1)))+read(a.at(2)))); ++loads;
            } else throw std::logic_error("unsupported batch test instruction");
        }
    }
};
}

TEST_CASE("Batch pointer arithmetic matches the saved cases", "[integration][batch]") {
    using tensilelite::codegen::batch_tensor;
    using tensilelite::codegen::pointer_array_base;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::strided_batch_bases;
    CAPTURE(TL_BATCH_CASES_PATH);
    std::ifstream fixture(TL_BATCH_CASES_PATH);
    REQUIRE(fixture.is_open());
    std::uint64_t general, enabled, base, stride, batch, bytes, offset, matrix, expected;
    unsigned checks=0;
    while(fixture>>general>>enabled>>base>>stride>>batch>>bytes>>offset>>matrix>>expected) {
        CAPTURE(checks, general, enabled, batch);
        instruction_machine machine;
        machine.pair(make_scalar_register_operand(register_index{0}, register_count{2}), base); machine.pair(make_scalar_register_operand(register_index{2}, register_count{2}), offset);
        machine.regs[4]=batch; machine.regs[5]=stride;
        if(general) {
            if(enabled) {
                machine.memory.emplace(base+std::uint32_t(batch*8), matrix);
                machine.run(pointer_array_base(make_scalar_register_operand(register_index{0}, register_count{2}), make_scalar_register_operand(register_index{2}, register_count{2}), make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{6}, register_count{2})));
            }
        } else {
            const std::array tensors{batch_tensor{make_scalar_register_operand(register_index{0}, register_count{2}), make_scalar_register_operand(register_index{5}), unsigned(bytes)}};
            machine.run(strided_batch_bases(tensors, make_scalar_register_operand(register_index{4}), make_scalar_register_operand(register_index{6}, register_count{2})));
        }
        REQUIRE(machine.pair(make_scalar_register_operand(register_index{0}, register_count{2}))==expected);
        REQUIRE(machine.loads==(general && enabled?1u:0u));
        REQUIRE(machine.pair(make_scalar_register_operand(register_index{2}, register_count{2}))==offset);
        REQUIRE(machine.regs[4]==batch);
        REQUIRE(machine.regs[5]==stride);
        ++checks;
    }
    REQUIRE(fixture.eof());
    REQUIRE(checks==192);
}

TEST_CASE("Batch pointer loads reject invalid scratch registers", "[isolated-unit][batch]") {
    using tensilelite::codegen::pointer_array_base;
    using tensilelite::codegen::make_scalar_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;
    using tensilelite::codegen::make_vector_register_operand;
    for(const auto bad:{make_scalar_register_operand(register_index{0}, register_count{2}), make_scalar_register_operand(register_index{2}, register_count{2}), make_scalar_register_operand(register_index{4}, register_count{2}), make_scalar_register_operand(register_index{7}, register_count{2}), make_vector_register_operand(register_index{6}, register_count{2}), make_scalar_register_operand(register_index{6})}) {
        CAPTURE(bad.first, bad.width);
        REQUIRE_THROWS_AS((void)pointer_array_base(make_scalar_register_operand(register_index{0}, register_count{2}), make_scalar_register_operand(register_index{2}, register_count{2}), make_scalar_register_operand(register_index{4}), bad), std::invalid_argument);
    }
}

TEST_CASE("Strided batch bases reject scratch and tensor bindings that can clobber inputs",
    "[isolated-unit][batch]") {
    namespace c=tensilelite::codegen;
    using Catch::Matchers::Message;
    const auto batch=c::make_scalar_register_operand(c::register_index{4});
    auto scratch=c::make_scalar_register_operand(c::register_index{6}, c::register_count{2});
    std::array tensors{c::batch_tensor{
        c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}),
        c::make_scalar_register_operand(c::register_index{5}), 2}};
    const auto emit=[&] { return c::strided_batch_bases(tensors, batch, scratch); };
    SECTION("Scratch must start at an even register") {
        scratch=c::make_scalar_register_operand(c::register_index{7}, c::register_count{2});
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch address roles"));
    }
    SECTION("An address needs two scalar registers") {
        tensors.front().base=tensors.front().base.part(0);
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch tensor shape"));
    }
    SECTION("Scratch cannot overwrite the batch index or the stride") {
        scratch=c::make_scalar_register_operand(c::register_index{4}, c::register_count{2});
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("batch scratch or input overlap"));
    }
}
