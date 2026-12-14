// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "descriptor-probe.hpp"
#include "entry.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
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
    bad=ordinary;bad.registers.accumulator_offset=260;bad.registers.accumulator_count=1;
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

TEST_CASE("A descriptor encodes the target's wavefront and accumulator rules",
          "[isolated-unit][descriptor][target-architecture]") {
    namespace c = tensilelite::codegen;
    using namespace tensilelite::test;
    const auto [target, wavefront, offset, accs, next_vgpr, wave_selector] =
        GENERATE(table<std::string_view, unsigned, unsigned, unsigned, unsigned, std::string_view>({
            {"gfx803", 64, 0, 0, 5, ""},
            {"gfx908", 64, 0, 12, 12, ""},
            {"gfx942", 64, 8, 4, 12, ""},
            {"gfx950", 64, 8, 4, 12, ""},
            {"gfx1030", 32, 0, 0, 5, "1"},
            {"gfx1100", 64, 0, 0, 5, "0"},
            {"gfx1200", 32, 0, 0, 5, "1"},
            {"gfx1250-strict", 32, 0, 0, 5, ""},
        }));
    CAPTURE(target, wavefront);
    auto descriptor = ordinary_descriptor_probe;
    descriptor.target = c::amdgpu_target(target);
    descriptor.wavefront = wavefront;
    descriptor.registers = {8, 5, offset, accs};

    SECTION("A complete probe has the right target and resources") {
        std::ostringstream out;
        c::emit_kernel(out, make_descriptor_probe_body(), alternate_descriptor_layout, descriptor);
        const auto source = out.str();
        CHECK(source.starts_with(".amdgcn_target \"amdgcn-amd-amdhsa--" + std::string(target) + "\"\n.text\n"));
        CHECK(source.find(".amdhsa_next_free_vgpr " + std::to_string(next_vgpr) + "\n") != std::string::npos);
        CHECK(source.find(".wavefront_size: " + std::to_string(wavefront) + "\n") != std::string::npos);
        if (offset)
            CHECK(source.find(".amdhsa_accum_offset " + std::to_string(offset) + "\n") != std::string::npos);
        else
            CHECK(source.find(".amdhsa_accum_offset ") == std::string::npos);
        if (accs)
            CHECK(source.find(".agpr_count: " + std::to_string(accs) + "\n") != std::string::npos);
        else
            CHECK(source.find(".agpr_count: ") == std::string::npos);
        if (wave_selector.empty())
            CHECK(source.find(".amdhsa_wavefront_size32") == std::string::npos);
        else
            CHECK(source.find(".amdhsa_wavefront_size32 " + std::string(wave_selector) + "\n") != std::string::npos);
    }
    SECTION("The reference style explains the selector when the target implements it") {
        descriptor.style = c::declaration_style::tensile;
        std::ostringstream out;
        c::emit_launch_descriptor(out, descriptor, alternate_descriptor_layout);
        if (wave_selector.empty())
            CHECK(out.str().find(".amdhsa_wavefront_size32") == std::string::npos);
        else
            CHECK(out.str().find(".amdhsa_wavefront_size32 " + std::string(wave_selector) + " // "
                + std::to_string(wavefront) + "-thread wavefronts\n") != std::string::npos);
    }
}

TEST_CASE("A descriptor rejects wavefront sizes the target cannot launch before writing",
          "[isolated-unit][descriptor][target-architecture]") {
    namespace c = tensilelite::codegen;
    using namespace tensilelite::test;
    const auto [target, wavefront, offset] =
        GENERATE(table<std::string_view, unsigned, unsigned>({
            {"gfx942", 32, 4},
            {"gfx1250", 64, 0},
            {"gfx1100", 48, 0},
            {"gfx1200", 0, 0},
        }));
    CAPTURE(target, wavefront);
    auto descriptor = ordinary_descriptor_probe;
    descriptor.target = c::amdgpu_target(target);
    descriptor.wavefront = wavefront;
    descriptor.registers.accumulator_offset = offset;
    std::ostringstream out;
    REQUIRE_THROWS_MATCHES(c::emit_kernel(out, make_descriptor_probe_body(), alternate_descriptor_layout, descriptor),
                           std::invalid_argument, Catch::Matchers::Message("descriptor wavefront is unsupported on this target"));
    CHECK(out.str().empty());
}

TEST_CASE("Descriptor limits reflect the target's addressable registers",
          "[isolated-unit][descriptor][target-architecture]") {
    namespace c = tensilelite::codegen;
    using namespace tensilelite::test;
    const auto [target, wavefront, scalars, vectors, offset] =
        GENERATE(table<std::string_view, unsigned, unsigned, unsigned, unsigned>({
            {"gfx942", 64, 102, 256, 256},
            {"gfx1100", 32, 106, 256, 0},
            {"gfx1250", 32, 106, 1024, 0},
        }));
    CAPTURE(target);
    auto descriptor = ordinary_descriptor_probe;
    descriptor.target = c::amdgpu_target(target);
    descriptor.wavefront = wavefront;
    descriptor.registers = {scalars, vectors, offset, 0};

    SECTION("Every addressable register fits") {
        REQUIRE_NOTHROW(c::validate_descriptor(descriptor, alternate_descriptor_layout));
    }
    SECTION("The first scalar register beyond the hardware limit is rejected") {
        ++descriptor.registers.scalar;
        REQUIRE_THROWS_MATCHES(c::validate_descriptor(descriptor, alternate_descriptor_layout),
                               std::invalid_argument, Catch::Matchers::Message("descriptor register resources"));
    }
    SECTION("The first vector register beyond the hardware limit is rejected") {
        ++descriptor.registers.vector;
        if (offset)
            descriptor.registers.accumulator_offset += 4;
        REQUIRE_THROWS_MATCHES(c::validate_descriptor(descriptor, alternate_descriptor_layout),
                               std::invalid_argument, Catch::Matchers::Message("descriptor register resources"));
    }
}

TEST_CASE("Accumulator layouts cannot be used on targets that do not implement them",
          "[isolated-unit][descriptor][target-architecture]") {
    namespace c = tensilelite::codegen;
    using namespace tensilelite::test;
    const auto [target, wavefront, offset, accs] =
        GENERATE(table<std::string_view, unsigned, unsigned, unsigned>({
            {"gfx908", 64, 4, 8}, // Separate accumulator file, so no offset.
            {"gfx1100", 32, 0, 4}, // No explicit accumulator file.
            {"gfx1250", 32, 4, 0},
            {"gfx950", 64, 4, 257},
        }));
    CAPTURE(target);
    auto descriptor = ordinary_descriptor_probe;
    descriptor.target = c::amdgpu_target(target);
    descriptor.wavefront = wavefront;
    descriptor.registers = {8, 1, offset, accs};
    REQUIRE_THROWS_MATCHES(c::validate_descriptor(descriptor, alternate_descriptor_layout),
                           std::invalid_argument, Catch::Matchers::Message("descriptor register resources"));
}

TEST_CASE("Unified accumulator descriptors count VGPRs and AGPRs together",
          "[isolated-unit][descriptor][target-architecture]") {
    namespace c = tensilelite::codegen;
    using namespace tensilelite::test;
    auto descriptor = ordinary_descriptor_probe;
    descriptor.target = c::amdgpu_target("gfx942");
    descriptor.registers = {8, 248, 248, 16};
    std::ostringstream out;
    c::emit_launch_descriptor(out, descriptor, alternate_descriptor_layout);
    CHECK(out.str().find(".amdhsa_accum_offset 248\n") != std::string::npos);
    CHECK(out.str().find(".amdhsa_next_free_vgpr 264\n") != std::string::npos);
}

TEST_CASE("Kernarg preload fits both the target and the passed argument segment",
          "[isolated-unit][descriptor][target-architecture]") {
    namespace c = tensilelite::codegen;
    using namespace tensilelite::test;
    const auto& layout = tensilelite::app::k0_launch_argument_layout;
    auto descriptor = ordinary_descriptor_probe;
    descriptor.registers.scalar = 40;
    SECTION("The final preload dword can reach the end of the argument segment") {
        const auto [target, wavefront, offset, dwords, start, user_sgprs] =
            GENERATE(table<std::string_view, unsigned, unsigned, unsigned, unsigned, unsigned>({
                {"gfx942", 64, 4, 14, 30, 16},
                {"gfx1250", 32, 0, 30, 14, 32},
            }));
        CAPTURE(target);
        descriptor.target = c::amdgpu_target(target);
        descriptor.wavefront = wavefront;
        descriptor.registers.accumulator_offset = offset;
        descriptor.preload = c::kernarg_preload{dwords, start};
        std::ostringstream out;
        c::emit_launch_descriptor(out, descriptor, layout);
        CHECK(out.str().find(".amdhsa_user_sgpr_count " + std::to_string(user_sgprs) + "\n") != std::string::npos);
        CHECK(out.str().find(".amdhsa_user_sgpr_kernarg_preload_length " + std::to_string(dwords) + "\n") != std::string::npos);
        CHECK(out.str().find(".amdhsa_user_sgpr_kernarg_preload_offset " + std::to_string(start) + "\n") != std::string::npos);
    }
    SECTION("Unsupported targets and ranges are rejected without output") {
        const auto [target, wavefront, offset, dwords, start] =
            GENERATE(table<std::string_view, unsigned, unsigned, unsigned, unsigned>({
                {"gfx1100", 32, 0, 1, 0},
                {"gfx942", 64, 4, 0, 0},
                {"gfx942", 64, 4, 15, 0},
                {"gfx942", 64, 4, 4, 45},
                {"gfx942", 64, 4, 4, 41},
                {"gfx1250", 32, 0, 31, 0},
            }));
        CAPTURE(target, dwords, start);
        descriptor.target = c::amdgpu_target(target);
        descriptor.wavefront = wavefront;
        descriptor.registers.accumulator_offset = offset;
        descriptor.preload = c::kernarg_preload{dwords, start};
        std::ostringstream out;
        REQUIRE_THROWS_MATCHES(c::emit_launch_descriptor(out, descriptor, layout),
                               std::invalid_argument, Catch::Matchers::Message("descriptor kernarg preload"));
        CHECK(out.str().empty());
    }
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
