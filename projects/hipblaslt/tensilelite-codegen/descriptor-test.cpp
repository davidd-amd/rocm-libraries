// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "descriptor-probe.hpp"
#include "entry.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

TEST_CASE("A descriptor can be emitted without kernel instructions", "[isolated-unit][descriptor]") {
    using namespace tensilelite;
    std::ostringstream independent;
    codegen::emit_descriptor(independent, test::ordinary_descriptor_probe, app::k0_launch_argument_layout);
    REQUIRE(independent.str().find("v_mov_b32")==std::string::npos);
}

TEST_CASE("Descriptor validation enforces the gfx950 workgroup limit", "[isolated-unit][descriptor]") {
    using namespace tensilelite;
    auto descriptor=test::ordinary_descriptor_probe;
    constexpr unsigned largest_workgroup=256;
    const auto& layout=test::alternate_descriptor_layout;

    SECTION("The maximum workgroup size can be represented") {
        descriptor.max_workgroup_size=largest_workgroup;
        REQUIRE_NOTHROW(codegen::validate_descriptor(descriptor, layout));
    }
    SECTION("The first larger workgroup is rejected") {
        descriptor.max_workgroup_size=largest_workgroup+1;
        REQUIRE_THROWS_MATCHES(codegen::validate_descriptor(descriptor, layout), std::invalid_argument,
            Catch::Matchers::Message("prototype workgroup bound"));
    }
}

TEST_CASE("Kernel emission never writes a body with an undeclared register", "[isolated-unit][descriptor]") {
    namespace c=tensilelite::codegen;
    const auto descriptor=tensilelite::test::ordinary_descriptor_probe;
    const auto& layout=tensilelite::test::alternate_descriptor_layout;
    c::instruction_sequence body;
    std::ostringstream out;
    SECTION("The last declared register fits") {
        body.emit("v_mov_b32", {c::make_vector_register_operand(c::register_index{0}), 0L});
        c::emit_kernel(out, body, layout, descriptor);
        REQUIRE(out.str().find("v_mov_b32 v0, 0")!=std::string::npos);
    }
    SECTION("The first undeclared register is rejected before writing") {
        body.emit("v_mov_b32", {c::make_vector_register_operand(c::register_index{1}), 0L});
        REQUIRE_THROWS_MATCHES(c::emit_kernel(out, body, layout, descriptor), std::invalid_argument,
            Catch::Matchers::Message("body exceeds declared register resources"));
        REQUIRE(out.str().empty());
    }
}

TEST_CASE("Kernel emission rejects invalid descriptors before writing", "[isolated-unit][descriptor]") {
    using tensilelite::codegen::instruction_sequence;
    using tensilelite::codegen::emit_kernel;
    using tensilelite::app::k0_launch_argument_layout;
    using tensilelite::codegen::make_vector_register_operand;
    using tensilelite::codegen::register_index;
    using tensilelite::codegen::register_count;

    const auto body=tensilelite::test::make_descriptor_probe_body();
    const auto& ordinary=tensilelite::test::ordinary_descriptor_probe;
    unsigned rejected=0;
    const auto reject=[&](std::string_view description, auto action) {
        INFO(description);
        std::ostringstream text;
        REQUIRE_THROWS_AS(action(text), std::invalid_argument);
        REQUIRE(text.str().empty());
        ++rejected;
    };
    for(const auto symbol:{"", "bad\nname", "7bad", "bad'name"}) {
        auto bad=ordinary;bad.symbol=symbol;
        CAPTURE(symbol);
        reject("kernel symbol", [&](auto& text){emit_kernel(text, body, k0_launch_argument_layout, bad);});
    }
    auto bad=ordinary;bad.registers.scalar=4;
    reject("scalar register count", [&](auto& text){emit_kernel(text, body, k0_launch_argument_layout, bad);});
    bad=ordinary;bad.registers.vector=0;
    reject("vector register count", [&](auto& text){emit_kernel(text, body, k0_launch_argument_layout, bad);});
    bad=ordinary;bad.registers.accumulator_offset=2;
    reject("accumulator offset", [&](auto& text){emit_kernel(text, body, k0_launch_argument_layout, bad);});
    bad=ordinary;bad.registers.accumulator_offset=128;bad.registers.accumulator_count=1;
    reject("accumulator register range", [&](auto& text){emit_kernel(text, body, k0_launch_argument_layout, bad);});
    bad=ordinary;bad.entry.workitem_id=3;
    reject("workitem ID register", [&](auto& text){emit_kernel(text, body, k0_launch_argument_layout, bad);});
    for(unsigned size:{0u, 257u}) {
        bad=ordinary;bad.max_workgroup_size=size;
        CAPTURE(size);
        reject("maximum workgroup size", [&](auto& text){emit_kernel(text, body, k0_launch_argument_layout, bad);});
    }
    auto layout=k0_launch_argument_layout;layout.slots[8].offset+=4;
    reject("launch argument offset", [&](auto& text){emit_kernel(text, body, layout, ordinary);});
    layout=k0_launch_argument_layout;layout.segment_bytes=172;
    reject("launch segment size", [&](auto& text){emit_kernel(text, body, layout, ordinary);});
    for(const auto name:{"", "bad\nname", "bad'name", "Gemm info"}) {
        auto invalid=k0_launch_argument_layout;invalid.slots[8].argument.name=name;
        CAPTURE(name);
        reject("launch argument name", [&](auto& text){emit_kernel(text, body, invalid, ordinary);});
    }
    instruction_sequence too_large;too_large.emit("v_mov_b32", {make_vector_register_operand(register_index{2}), std::int64_t(0)});
    reject("kernel body register exceeds declared usage",
           [&](auto& text){emit_kernel(text, too_large, k0_launch_argument_layout, ordinary);});
    REQUIRE(rejected==18);
}

TEST_CASE("Probe declarations use the requested symbol, argument layout, and register usage",
          "[isolated-unit][descriptor]") {
    namespace c=tensilelite::codegen;
    using namespace tensilelite::test;
    std::ostringstream out;
    auto usage=descriptor_probe_usage;
    const auto body=make_descriptor_probe_body();

    SECTION("The selected export appears in both the body and launch descriptor") {
        c::declarations(out, "unit_probe", body, alternate_descriptor_layout, usage);
        CHECK(out.str().find(".globl unit_probe\n")!=std::string::npos);
        CHECK(out.str().find("unit_probe:\n  v_mov_b32 v0, 0\n")!=std::string::npos);
        CHECK(out.str().find(".amdhsa_kernel unit_probe\n")!=std::string::npos);
        CHECK(out.str().find(".kernarg_segment_size: 16")!=std::string::npos);
    }
    SECTION("Insufficient vector registers reject the body before writing") {
        usage.vector=0;
        REQUIRE_THROWS_MATCHES(c::declarations(out, "unit_probe", body, alternate_descriptor_layout, usage),
            std::invalid_argument, Catch::Matchers::Message("descriptor register resources"));
        CHECK(out.str().empty());
    }
}
