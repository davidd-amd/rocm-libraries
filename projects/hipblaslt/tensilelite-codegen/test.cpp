// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "batch.hpp"
#include "output.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <limits>
#include <random>
namespace {
constexpr auto scalar(unsigned first, unsigned width=1) {
    return tensilelite::codegen::make_scalar_register_operand(
        tensilelite::codegen::register_index{first}, tensilelite::codegen::register_count{width});
}

constexpr auto vector(unsigned first, unsigned width=1) {
    return tensilelite::codegen::make_vector_register_operand(
        tensilelite::codegen::register_index{first}, tensilelite::codegen::register_count{width});
}

struct instruction_machine {
    std::array<std::uint32_t, 128> scalar{}, vector{};
    bool carry=false;
    std::uint32_t read(const tensilelite::codegen::instruction_operand& value) const {
        if(const auto* reg=std::get_if<tensilelite::codegen::register_operand>(&value))
            return reg->bank==tensilelite::codegen::operand_bank::scalar?scalar.at(reg->first):vector.at(reg->first);
        return static_cast<std::uint32_t>(std::get<std::int64_t>(value));
    }
    void run(const tensilelite::codegen::instruction_sequence& program) {
        for(const auto& node:program.nodes()) {
            const auto& instruction=std::get<tensilelite::codegen::assembly_instruction>(node);
            const auto& a=instruction.operands;
            const auto destination=std::get<tensilelite::codegen::register_operand>(a.at(0));
            std::uint32_t result=0;
            if(instruction.opcode=="v_mov_b32") result=read(a.at(1));
            else if(instruction.opcode=="v_mul_lo_u32") result=std::uint64_t(read(a.at(1)))*read(a.at(2));
            else if(instruction.opcode=="v_mul_hi_u32") result=(std::uint64_t(read(a.at(1)))*read(a.at(2)))>>32;
            else if(instruction.opcode=="v_add_co_u32" || instruction.opcode=="v_addc_co_u32") {
                const auto sum=std::uint64_t(read(a.at(2)))+read(a.at(3))+
                    (instruction.opcode=="v_addc_co_u32"?carry:0);
                result=std::uint32_t(sum); carry=sum>>32;
            } else if(instruction.opcode=="v_lshlrev_b64") {
                const auto source=std::get<tensilelite::codegen::register_operand>(a.at(2));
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

namespace c = tensilelite::codegen;
namespace app = tensilelite::app;

TEST_CASE("Argument loads reject invalid scalar register bindings", "[isolated-unit]") {
    constexpr auto slot=app::k0_launch_argument_layout.find("A");
    REQUIRE_THROWS_AS(c::load_argument(slot, c::make_vector_register_operand(c::register_index{0}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{0}, c::register_count{2})), std::exception);
    REQUIRE_THROWS_AS(c::load_argument(slot, c::make_scalar_register_operand(c::register_index{16}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{1}, c::register_count{2})), std::exception);
    REQUIRE_THROWS_AS(c::load_argument(slot, c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{0}, c::register_count{2})), std::exception);
    const auto overflow=c::make_vector_register_operand(
        c::register_index{std::numeric_limits<unsigned>::max()}, c::register_count{2});
    REQUIRE_THROWS_AS(overflow.part(1), std::exception);
}

TEST_CASE("Tensor address instructions reject overlapping registers", "[isolated-unit]") {
    const auto output=c::make_vector_register_operand(c::register_index{4}, c::register_count{2});
    const auto base=c::make_scalar_register_operand(c::register_index{16}, c::register_count{2});
    REQUIRE_THROWS_AS(c::tensor_address(output, base, {{c::make_vector_register_operand(c::register_index{4}), c::make_scalar_register_operand(c::register_index{20})}}, 2, c::make_vector_register_operand(c::register_index{6}, c::register_count{2})),
                      std::exception);
    REQUIRE_THROWS_AS(c::tensor_address(output, base, {{c::make_vector_register_operand(c::register_index{6}), c::make_scalar_register_operand(c::register_index{20})}}, 2, c::make_vector_register_operand(c::register_index{6}, c::register_count{2})),
                      std::exception);
    REQUIRE_THROWS_AS(c::tensor_address(output, base, {{c::make_vector_register_operand(c::register_index{1}), c::make_scalar_register_operand(c::register_index{20})}}, 2, c::make_vector_register_operand(c::register_index{5}, c::register_count{2})),
                      std::exception);
    REQUIRE_THROWS_AS(c::tensor_address(output, base, {{c::make_vector_register_operand(c::register_index{1}), c::make_scalar_register_operand(c::register_index{20})}, {c::make_vector_register_operand(c::register_index{7}), c::make_scalar_register_operand(c::register_index{21})}},
                                       2, c::make_vector_register_operand(c::register_index{6}, c::register_count{2})), std::exception);
}

TEST_CASE("Launch argument layout drives the K0 load, metadata, and descriptor", "[integration]") {
    constexpr auto a=app::k0_launch_argument_layout.find("A");
    static_assert(a.argument.type==c::argument_type::f16_pointer);
    static_assert(c::bytes(a.argument.type)==8 && a.offset==32);
    static_assert([] {
        c::validate_argument_load(app::k0_launch_argument_layout.find("A"),
            c::make_scalar_register_operand(c::register_index{24}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}));
        return true;
    }());
    std::ostringstream k0_load;
    k0_load<<c::load_argument(a, c::make_scalar_register_operand(c::register_index{24}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}));
    REQUIRE(k0_load.str()=="  s_load_dwordx2 s[24:25], s[0:1], 32\n");

    constexpr std::array<c::launch_argument, 2> arguments{{
        {"count", c::argument_type::u32}, {"data", c::argument_type::f32_pointer}
    }};
    constexpr auto layout=c::make_packed_launch_argument_layout(arguments);
    static_assert(layout.find("data").offset==4 && layout.payload_bytes==12);
    static_assert(layout.segment_bytes==16 && layout.segment_alignment==8);
    auto short_layout=layout;
    short_layout.payload_bytes=11;
    std::ostringstream invalid_output;
    REQUIRE_THROWS_AS(c::argument_metadata(invalid_output, short_layout), std::exception);
    REQUIRE(invalid_output.str().empty());
    std::ostringstream metadata;
    c::argument_metadata(metadata, layout);
    REQUIRE(metadata.str()==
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
    REQUIRE_THROWS_AS(layout.find("A"), std::exception);
    const std::array duplicate{c::launch_argument{"x", c::argument_type::u32}, c::launch_argument{"x", c::argument_type::u64}};
    REQUIRE_THROWS_AS(c::make_packed_launch_argument_layout(duplicate), std::exception);

    std::ostringstream descriptor;
    c::emit_descriptor(descriptor, c::kernel_descriptor{"synthetic_probe", {5, 1, 4, 0}}, layout);
    REQUIRE(descriptor.str().find("  .amdhsa_kernarg_size 16\n")!=std::string::npos);
    REQUIRE(descriptor.str().find(metadata.str())!=std::string::npos);
}

TEST_CASE("Pointer-array loads use the expected byte offset and honor scratch registers", "[isolated-unit]") {
    std::ostringstream batch;
    batch<<c::pointer_array_base(c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{2}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{4}), c::make_scalar_register_operand(c::register_index{6}, c::register_count{2}));
    REQUIRE(batch.str()==
        "  s_mul_i32 s6, s4, 8\n"
        "  s_mov_b32 s7, 0\n"
        "  s_add_u32 s6, s6, s0\n"
        "  s_addc_u32 s7, s7, s1\n"
        "  s_load_dwordx2 s[0:1], s[6:7], 0\n"
        "  s_waitcnt lgkmcnt(0)\n"
        "  s_add_u32 s0, s0, s2\n"
        "  s_addc_u32 s1, s1, s3\n");
    REQUIRE_THROWS_AS(c::pointer_array_base(c::make_scalar_register_operand(c::register_index{0}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{2}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{4}), c::make_scalar_register_operand(c::register_index{4}, c::register_count{2})),
                      std::exception);
}

TEST_CASE("Tensor address instructions match the CPU calculation", "[isolated-unit]") {
    std::mt19937 random(950);
    for(unsigned bytes:{2, 4}) {
        const auto program=c::tensor_address(c::make_vector_register_operand(c::register_index{4}, c::register_count{2}), c::make_scalar_register_operand(c::register_index{16}, c::register_count{2}),
            {{c::make_vector_register_operand(c::register_index{1}), c::make_scalar_register_operand(c::register_index{20})}, {c::make_vector_register_operand(c::register_index{2}), c::make_scalar_register_operand(c::register_index{21})}}, bytes, c::make_vector_register_operand(c::register_index{6}, c::register_count{2}));
        for(unsigned i=0;i<10000;++i) {
            instruction_machine machine;
            const auto base=(std::uint64_t(random())<<32)|random();
            const std::uint32_t x=random(), y=random(), sx=random(), sy=random();
            machine.scalar[16]=std::uint32_t(base); machine.scalar[17]=std::uint32_t(base>>32);
            machine.scalar[20]=sx; machine.scalar[21]=sy; machine.vector[1]=x; machine.vector[2]=y;
            machine.run(program);
            const auto actual=(std::uint64_t(machine.vector[5])<<32)|machine.vector[4];
            const auto expected=base+(std::uint64_t(x)*sx+std::uint64_t(y)*sy)*bytes;
            CAPTURE(bytes, i, base, x, y, sx, sy);
            REQUIRE(actual==expected);
        }
    }
}

TEST_CASE("Launch argument layout rejects undersized or unknown ABI values", "[isolated-unit][arguments]") {
    using Catch::Matchers::Message;
    constexpr c::argument_type pointer=c::argument_type::f32_pointer;
    constexpr std::array fields{c::launch_argument{"length", c::argument_type::u32},
        c::launch_argument{"data", pointer}};
    auto layout=c::make_packed_launch_argument_layout(fields);

    SECTION("A complete size and pointer pack into one aligned segment") {
        CHECK(layout.find("data").offset==4);
        CHECK(layout.segment_bytes==16);
        CHECK(layout.payload_bytes==12);
        REQUIRE_NOTHROW(c::validate_argument_layout(layout));
    }
    SECTION("Types outside the launch ABI do not have an encoded width") {
        constexpr auto unsupported=static_cast<c::argument_type>(static_cast<int>(c::argument_type::void_pointer)+1);
        REQUIRE_THROWS_MATCHES(c::bytes(unsupported), std::invalid_argument, Message("unsupported value type"));
    }
    SECTION("Looking up a missing argument cannot substitute another field") {
        REQUIRE_THROWS_MATCHES(layout.find("output"), std::invalid_argument, Message("unknown argument"));
    }
    SECTION("One byte fewer than the required pointer width is rejected") {
        layout.payload_bytes=11;
        REQUIRE_THROWS_MATCHES(c::validate_argument_layout(layout), std::invalid_argument, Message("kernel argument slots"));
    }
    SECTION("A four-byte aligned launch segment is too narrow for the pointer ABI") {
        layout.segment_alignment=4;
        REQUIRE_THROWS_MATCHES(c::validate_argument_layout(layout), std::invalid_argument, Message("kernel argument segment"));
    }
}

TEST_CASE("Pointer arguments require an aligned destination pair", "[isolated-unit][arguments]") {
    using Catch::Matchers::Message;
    constexpr c::argument_slot slot{{"data", c::argument_type::f32_pointer}, 4};
    SECTION("The final aligned pair in the file is valid") {
        std::ostringstream text;
        text<<c::load_argument(slot, scalar(126, 2), scalar(0, 2));
        CHECK(text.str()=="  s_load_dwordx2 s[126:127], s[0:1], 4\n");
    }
    SECTION("An odd pair in range is not an aligned destination") {
        REQUIRE_THROWS_MATCHES(c::load_argument(slot, scalar(125, 2), scalar(0, 2)),
            std::invalid_argument, Message("scalar pair alignment"));
    }
}

TEST_CASE("Tensor addresses reject scalar outputs and lane-dependent strides", "[isolated-unit][address]") {
    using Catch::Matchers::Message;
    auto destination=vector(4, 2);
    auto term=c::address_term{vector(1), scalar(20)};
    const auto emit=[&] { return c::tensor_address(destination, scalar(16, 2), {term}, 2, vector(6, 2)); };
    SECTION("A lane address requires a VGPR pair") {
        destination=scalar(4, 2);
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("tensor address register shape"));
    }
    SECTION("The stride binding must be uniform in a scalar register") {
        term.stride=vector(20);
        REQUIRE_THROWS_MATCHES(emit(), std::invalid_argument, Message("tensor address term register shape"));
    }
}

TEST_CASE("Flat memory instructions distinguish element width from address width", "[isolated-unit][address]") {
    using Catch::Matchers::Message;
    constexpr auto address=vector(126, 2), value=vector(125);
    SECTION("A half load uses a 64-bit address and a single destination") {
        std::ostringstream text;
        text<<c::flat_load(value, address, 2);
        CHECK(text.str()=="  flat_load_ushort v125, v[126:127]\n");
    }
    SECTION("A float store uses the entire address pair") {
        std::ostringstream text;
        text<<c::flat_store(address, value);
        CHECK(text.str()=="  flat_store_dword v[126:127], v125\n");
    }
    SECTION("Eight bytes are not a supported scalar load width") {
        REQUIRE_THROWS_MATCHES(c::flat_load(value, address, 8),
            std::invalid_argument, Message("flat load register shape"));
    }
    SECTION("A single register cannot hold a flat store address") {
        REQUIRE_THROWS_MATCHES(c::flat_store(address.part(0), value),
            std::invalid_argument, Message("flat store register shape"));
    }
}

TEST_CASE("Output emission preserves both saved lane masks and valid accumulator bounds",
    "[isolated-unit][output]") {
    using Catch::Matchers::Message;
    c::output_inputs inputs{
        vector(0), vector(1), scalar(3), scalar(20), scalar(21), scalar(34, 2), scalar(32, 2), scalar(37), scalar(36),
        scalar(30), scalar(31), scalar(38, 2), scalar(40, 2), scalar(42), scalar(43), scalar(4),
        scalar(46), scalar(44), scalar(45), scalar(69)
    };
    c::output_registers output{
        vector(6), vector(5), vector(7), vector(8, 2), vector(10, 2), vector(24), vector(25), vector(26), vector(27), vector(28),
        scalar(70, 2), scalar(72, 2), scalar(74), c::prototype_register_bound-4
    };
    SECTION("The last accumulator group can emit its final element") {
        std::ostringstream text;
        text<<c::output_element(inputs, output, 3, "edge");
        CHECK(text.str().find("v_accvgpr_read_b32 v24, acc127")!=std::string::npos);
    }
    SECTION("The saved execution mask must start in an even scalar pair") {
        output.exec_outer=scalar(75, 2);
        REQUIRE_THROWS_MATCHES(c::validate_output(inputs, output), std::invalid_argument,
            Message("output saved-exec role shape"));
    }
    SECTION("The batch bias scratch has room for one scalar") {
        output.scalar_scratch=scalar(74, 2);
        REQUIRE_THROWS_MATCHES(c::validate_output(inputs, output), std::invalid_argument,
            Message("output scalar scratch shape"));
    }
    SECTION("The bias address cannot use a misaligned scalar pair") {
        inputs.bias=scalar(41, 2);
        REQUIRE_THROWS_MATCHES(c::validate_output(inputs, output), std::invalid_argument,
            Message("output input role shape"));
    }
    SECTION("The first incomplete accumulator group is rejected") {
        ++output.accumulator_first;
        REQUIRE_THROWS_MATCHES(c::validate_output(inputs, output), std::invalid_argument,
            Message("prototype output accumulator bound"));
    }
}
