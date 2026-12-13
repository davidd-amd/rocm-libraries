// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "descriptor-probe.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("A descriptor can be emitted without kernel instructions", "[descriptor]") {
    using namespace tensilelite;
    std::ostringstream independent;
    codegen::emit_descriptor(independent,test::ordinary_descriptor_probe,app::k0_launch_argument_layout);
    REQUIRE(independent.str().find("v_mov_b32")==std::string::npos);
}

TEST_CASE("Kernel emission rejects invalid descriptors before writing", "[descriptor]") {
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
        reject("kernel symbol", [&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    }
    auto bad=ordinary;bad.registers.scalar=4;
    reject("scalar register count", [&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.registers.vector=0;
    reject("vector register count", [&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.registers.accumulator_offset=2;
    reject("accumulator offset", [&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.registers.accumulator_offset=128;bad.registers.accumulator_count=1;
    reject("accumulator register range", [&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    bad=ordinary;bad.entry.workitem_id=3;
    reject("workitem ID register", [&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    for(unsigned size:{0u,257u}) {
        bad=ordinary;bad.max_workgroup_size=size;
        CAPTURE(size);
        reject("maximum workgroup size", [&](auto& text){emit_kernel(text,body,k0_launch_argument_layout,bad);});
    }
    auto layout=k0_launch_argument_layout;layout.slots[8].offset+=4;
    reject("launch argument offset", [&](auto& text){emit_kernel(text,body,layout,ordinary);});
    layout=k0_launch_argument_layout;layout.segment_bytes=172;
    reject("launch segment size", [&](auto& text){emit_kernel(text,body,layout,ordinary);});
    for(const auto name:{"", "bad\nname", "bad'name", "Gemm info"}) {
        auto invalid=k0_launch_argument_layout;invalid.slots[8].argument.name=name;
        CAPTURE(name);
        reject("launch argument name", [&](auto& text){emit_kernel(text,body,invalid,ordinary);});
    }
    instruction_sequence too_large;too_large.emit("v_mov_b32",{make_vector_register_operand(register_index{2}),std::int64_t(0)});
    reject("kernel body register exceeds declared usage",
           [&](auto& text){emit_kernel(text,too_large,k0_launch_argument_layout,ordinary);});
    REQUIRE(rejected==18);
}
