// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "d-store-cache-policy.hpp"
#include "reference-assembly.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <utility>

namespace c = tensilelite::codegen;

TEST_CASE("D store cache policy resolves against the target's encoding",
          "[isolated-unit][d-store-cache]") {
    using policy = c::d_store_cache_policy;
    using cache = c::reference_memory_cache;
    using Catch::Matchers::Message;

    SECTION("Temporal stores need no cache modifier") {
        const auto target = GENERATE("gfx942", "gfx950", "gfx1100", "gfx1250");
        CAPTURE(target);
        CHECK(c::resolve_d_store_cache_policy(c::amdgpu_target{target}, policy::temporal) == cache::none);
    }
    SECTION("The captured CDNA targets support bare non-temporal stores") {
        const auto target = GENERATE("gfx942", "gfx950");
        CAPTURE(target);
        CHECK(c::resolve_d_store_cache_policy(c::amdgpu_target{target}, policy::non_temporal) == cache::cdna_nt);
    }
    SECTION("Other targets cannot reuse this CDNA encoding") {
        const auto target = GENERATE("gfx90a", "gfx1100", "gfx1250");
        CAPTURE(target);
        REQUIRE_THROWS_MATCHES(c::resolve_d_store_cache_policy(c::amdgpu_target{target}, policy::non_temporal),
            std::invalid_argument, Message("non-temporal D stores require gfx942 or gfx950"));
    }
    SECTION("An unknown recipe value is rejected even on a supported target") {
        REQUIRE_THROWS_MATCHES(c::resolve_d_store_cache_policy(c::gfx950_target, static_cast<policy>(2)),
            std::invalid_argument, Message("invalid D store cache policy"));
    }
}

TEST_CASE("A CDNA non-temporal modifier renders after the buffer store's address",
          "[isolated-unit][reference-renderer][d-store-cache]") {
    using cache = c::reference_memory_cache;
    using Catch::Matchers::Message;
    const auto render = [](std::string_view opcode, c::reference_memory_offset address) {
        c::reference_instructions instructions;
        instructions.sequence.emit(opcode,
            {c::make_vector_register_operand(c::register_index{3}),
             c::make_vector_register_operand(c::register_index{7}),
             c::make_scalar_register_operand(c::register_index{20}, c::register_count{4}),
             std::int64_t{0}});
        instructions.styles.resize(1);
        instructions.styles.front().memory_offset = address;
        instructions.styles.front().comment = "D write";
        return c::render_reference_assembly({{std::move(instructions)}}, {0});
    };

    SECTION("The default keeps the address and comment unchanged") {
        CHECK(render("buffer_store_dword", {12, true})
            == "buffer_store_dword v3, v7, s[20:23], 0 offen offset:12 // D write\n");
    }
    SECTION("Only the spelling of the cache modifier is added") {
        CHECK(render("buffer_store_dword", {12, true, cache::cdna_nt})
            == "buffer_store_dword v3, v7, s[20:23], 0 offen offset:12 nt // D write\n");
    }
    SECTION("The store modifier cannot be attached to a buffer load") {
        REQUIRE_THROWS_MATCHES(render("buffer_load_dword", {12, true, cache::cdna_nt}),
            std::invalid_argument, Message("CDNA non-temporal modifier requires a buffer store"));
    }
    SECTION("An invalid machine modifier is rejected") {
        REQUIRE_THROWS_MATCHES(render("buffer_store_dword", {12, true, static_cast<cache>(2)}),
            std::invalid_argument, Message("invalid reference memory cache modifier"));
    }
}

TEST_CASE("Reference assembly keeps declaration order and operand spelling", "[isolated-unit]") {
    auto move_immediate = [](c::register_operand destination, std::string_view name,
                             c::integer_style format, std::string_view comment) {
        c::instruction_sequence body;
        body.emit("s_mov_b32", {destination, std::int64_t{16}});
        const c::symbolic_register spelling{{{name, destination}, 0}};
        return c::reference_instructions{std::move(body), {{{spelling, format}, comment}}};
    };

    // These blocks stand in for the descriptor and metadata owned by TL-04b.
    c::kernel_assembly model{{
        c::reference_declarations{".amdhsa_kernel example\n.end_amdhsa_kernel\n"},
        c::reference_declarations{".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"},
        c::reference_label{"example", "Entry"},
        c::reference_alias{"sgprMask", c::make_scalar_register_operand(c::register_index{4})},
        move_immediate(c::make_scalar_register_operand(c::register_index{4}), "sgprMask", c::integer_style::hexadecimal, "Mask"),
    }};
    const c::reference_render_style style{32};
    REQUIRE(c::render_reference_assembly(model, style) ==
           ".amdhsa_kernel example\n.end_amdhsa_kernel\n"
           ".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"
           "example:  /// Entry\n"
           ".set sgprMask, 4\n"
           "s_mov_b32 s[sgprMask], 0x10     // Mask\n");

    // Change the order and pass a different spelling, register, format and comment.
    std::swap(model.sections[0], model.sections[1]);
    model.sections[3].emplace<c::reference_alias>("sgprLimit", c::make_scalar_register_operand(c::register_index{7}));
    model.sections[4] = move_immediate(c::make_scalar_register_operand(c::register_index{7}), "sgprLimit", c::integer_style::decimal, "Limit");
    REQUIRE(c::render_reference_assembly(model, style) ==
           ".amdgpu_metadata\n.example\n.end_amdgpu_metadata\n"
           ".amdhsa_kernel example\n.end_amdhsa_kernel\n"
           "example:  /// Entry\n"
           ".set sgprLimit, 7\n"
           "s_mov_b32 s[sgprLimit], 16      // Limit\n");

    // A symbolic operand is permitted only when it names the numeric register.
    auto& node = std::get<c::reference_instructions>(model.sections.back()).styles[0];
    node.operands[0] = c::symbolic_register{{{"sgprLimit", c::make_scalar_register_operand(c::register_index{8})}, 0}};
    REQUIRE_THROWS_AS((void)c::render_reference_assembly(model), std::invalid_argument);
}

TEST_CASE("Reference styles match labels, instructions and their operands", "[reference-renderer][isolated-unit]") {
    c::reference_instructions instructions;
    instructions.sequence.label("entry");
    instructions.sequence.emit("s_mov_b32",
        {c::make_scalar_register_operand(c::register_index{4}), std::int64_t{16}});
    c::kernel_assembly model{{std::move(instructions)}};
    auto& styles = std::get<c::reference_instructions>(model.sections.front()).styles;

    SECTION("Omitting all styles renders both nodes with default spelling") {
        CHECK(c::render_reference_assembly(model) == "entry:\ns_mov_b32 s4, 16\n");
    }

    SECTION("Styling the instruction still requires a style entry for the label") {
        styles.resize(1);
        REQUIRE_THROWS_MATCHES((void)c::render_reference_assembly(model), std::invalid_argument,
            Catch::Matchers::Message("reference style instruction count"));
    }

    SECTION("A nonempty operand style must cover both operands") {
        styles.resize(2);
        styles.back().operands.resize(1);
        REQUIRE_THROWS_MATCHES((void)c::render_reference_assembly(model), std::invalid_argument,
            Catch::Matchers::Message("reference style operand count"));
    }
}

TEST_CASE("Reference operand styles reject incompatible instruction data", "[reference-renderer][isolated-unit]") {
    using Catch::Generators::table;
    const auto& [slot, style, diagnostic] =
        GENERATE(table<unsigned, c::reference_operand, const char*>({
            {0, c::integer_style::hexadecimal, "reference integer style on a non-integer operand"},
            {0, c::bracket_register{}, "expected a single bracketed register"},
            {1, c::symbolic_integer{"Mask", 32}, "reference symbol does not match the assigned integer"},
        }));

    c::reference_instructions instructions;
    instructions.sequence.emit("s_mov_b64",
        {c::make_scalar_register_operand(c::register_index{4}, c::register_count{2}), std::int64_t{16}});
    instructions.styles.resize(1);
    auto& formats = instructions.styles.front().operands;
    formats.resize(2);
    formats[slot] = style;
    const c::kernel_assembly model{{std::move(instructions)}};
    REQUIRE_THROWS_MATCHES((void)c::render_reference_assembly(model), std::invalid_argument,
        Catch::Matchers::Message(diagnostic));
}

TEST_CASE("Reference row shifts are limited to vector moves within one row", "[reference-renderer][isolated-unit]") {
    using Catch::Generators::table;
    const auto& [opcode, lanes, valid] = GENERATE(table<std::string_view, unsigned, bool>({
        {"v_mov_b32", 15, true}, {"v_mov_b32", 0, false},
        {"v_mov_b32", 16, false}, {"s_mov_b32", 1, false},
    }));
    CAPTURE(opcode, lanes);

    const auto reg = opcode == "v_mov_b32" ? c::make_vector_register_operand(c::register_index{4})
                                         : c::make_scalar_register_operand(c::register_index{4});
    c::reference_instructions instructions;
    instructions.sequence.emit(opcode, {reg, reg});
    instructions.styles.resize(1);
    instructions.styles.front().modifier = c::reference_dpp_row_shift{lanes};
    const c::kernel_assembly model{{std::move(instructions)}};
    if (valid) {
        CHECK(c::render_reference_assembly(model) == "v_mov_b32 v4, v4 row_shr:15 bound_ctrl:0\n");
    } else {
        REQUIRE_THROWS_MATCHES((void)c::render_reference_assembly(model), std::invalid_argument,
            Catch::Matchers::Message("invalid DPP row shift"));
    }
}

TEST_CASE("Reference assembly preserves register expression syntax and bounds", "[reference-renderer][isolated-unit]") {
    const c::register_name vector_range{"Tiles", c::make_vector_register_operand(
        c::register_index{16}, c::register_count{4})};
    auto reg = c::make_vector_register_operand(c::register_index{16}, c::register_count{2});
    c::symbolic_register format{{vector_range, 0}};
    std::string_view spelling;
    const char* diagnostic = nullptr;

    SECTION("A base-relative range spells the endpoint relative to the alias") {
        format.explicit_base_zero = true;
        spelling = "v[Tiles+0+0:Tiles+0+1]";
    }
    SECTION("A subrange can spell both endpoints from the same computed start") {
        reg.first = 18;
        reg.width = 2;
        format.reference.offset = 1;
        format.extra_offset = 1;
        format.additional_zero_terms = 3;
        format.range_end_from_start = true;
        spelling = "v[Tiles+0+0+0+1+1:Tiles+0+0+0+1+1+1]";
    }
    SECTION("The final scalar slot in a range is representable") {
        reg = vector_range.range.part(3);
        format.reference.offset = 3;
        spelling = "v[Tiles+3]";
    }
    SECTION("An extra displacement cannot leave the named range") {
        format.extra_offset = 4;
        diagnostic = "reference register expression";
    }
    SECTION("At most three explicit zero terms are permitted") {
        format.additional_zero_terms = 4;
        diagnostic = "reference register expression";
    }
    SECTION("The actual operand must fit inside the named range") {
        reg.width = 5;
        diagnostic = "reference alias does not match the assigned register";
    }

    c::reference_instructions instructions;
    std::string expected;
    if (reg.width == 1) {
        instructions.sequence.emit("v_mov_b32", {reg, std::int64_t{0}});
        instructions.styles = {{{format, {}}, {}}};
        expected = "v_mov_b32 " + std::string(spelling) + ", 0\n";
    } else {
        const auto source = c::make_vector_register_operand(c::register_index{24}, c::register_count{2});
        instructions.sequence.emit("v_lshlrev_b64", {reg, std::int64_t{1}, source});
        instructions.styles = {{{format, {}, {}}, {}}};
        expected = "v_lshlrev_b64 " + std::string(spelling) + ", 1, v[24:25]\n";
    }
    const c::kernel_assembly model{{std::move(instructions)}};
    if (diagnostic) {
        REQUIRE_THROWS_MATCHES((void)c::render_reference_assembly(model), std::invalid_argument,
            Catch::Matchers::Message(diagnostic));
    } else {
        CHECK(c::render_reference_assembly(model) == expected);
    }
}

TEST_CASE("Reference memory and arithmetic operands retain ISA modifiers", "[reference-renderer][isolated-unit]") {
    const auto v4 = c::make_vector_register_operand(c::register_index{4});
    const c::register_name src{"Source", v4};
    c::reference_instructions instructions;
    instructions.sequence.emit("ds_read_b32", {v4, v4});
    instructions.sequence.emit("buffer_load_dword", {v4, v4,
        c::make_scalar_register_operand(c::register_index{8}, c::register_count{4}), std::int64_t{0}});
    instructions.sequence.emit("v_cvt_f32_f16", {v4, v4});
    instructions.sequence.emit("v_cvt_f32_f16", {v4, v4});
    instructions.sequence.emit("v_pk_mul_f32", {
        c::make_vector_register_operand(c::register_index{10}, c::register_count{2}),
        c::make_scalar_register_operand(c::register_index{12}, c::register_count{2}),
        c::make_vector_register_operand(c::register_index{14}, c::register_count{2})});
    instructions.styles.resize(5);
    instructions.styles[0].operands = {c::bracket_register{true}, c::symbolic_register{{src, 0}}};
    instructions.styles[0].memory_offset = c::reference_memory_offset{0, false};
    instructions.styles[1].memory_offset = c::reference_memory_offset{4095, true};
    instructions.styles[2].modifier = c::reference_source_word::low;
    instructions.styles[3].modifier = c::reference_source_word::high;
    instructions.styles[4].modifier = c::reference_packed_high_select{{false, true, true}};
    instructions.styles[4].comment = "Broadcast alpha";
    const c::kernel_assembly model{{std::move(instructions)}};
    CHECK(c::render_reference_assembly(model, c::reference_render_style{1}) ==
        "ds_read_b32 v[4+0], v[Source] offset:0\n"
        "buffer_load_dword v4, v4, s[8:11], 0 offen offset:4095\n"
        "v_cvt_f32_f16 v4, v4 src0_sel:WORD_0\n"
        "v_cvt_f32_f16 v4, v4 src0_sel:WORD_1\n"
        "v_pk_mul_f32 v[10:11], s[12:13], v[14:15] op_sel_hi:[0,1,1] // Broadcast alpha\n");
}

TEST_CASE("Reference aliases and alignment are rendered as assembler directives", "[reference-renderer][isolated-unit]") {
    const c::register_name base{"base", c::make_scalar_register_operand(c::register_index{8}, c::register_count{2})};
    c::kernel_assembly model{{
        c::reference_alias{"ZERO", c::register_offset{base, 0}},
        c::reference_alias{"HIGH", c::register_offset{base, 1}},
        c::reference_alias{"MIN_I64", c::reference_integer{INT64_MIN, c::integer_style::hexadecimal}},
        c::reference_alignment{16},
        c::reference_alias_undef{"HIGH"},
    }};

    SECTION("Relative registers preserve +0 and hexadecimal conversion handles the signed limit") {
        CHECK(c::render_reference_assembly(model) ==
            ".set ZERO, base+0\n.set HIGH, base+1\n.set MIN_I64, -0x8000000000000000\n.align 16\n.set HIGH, UNDEF\n");
    }
    SECTION("The maximum relative index is one below the number of registers") {
        model.sections[1] = c::reference_alias{"HIGH", c::register_offset{base, 2}};
        REQUIRE_THROWS_MATCHES((void)c::render_reference_assembly(model), std::out_of_range,
            Catch::Matchers::Message("register component"));
    }
    SECTION("Alignment must be a nonzero power of two") {
        const unsigned alignment = GENERATE(0, 24);
        model.sections[3] = c::reference_alignment{alignment};
        REQUIRE_THROWS_MATCHES((void)c::render_reference_assembly(model), std::invalid_argument,
            Catch::Matchers::Message("reference alignment"));
    }
}

TEST_CASE("Reference headings and configuration report the supplied kernel properties", "[reference-renderer][isolated-unit]") {
    const c::kernel_assembly model{{
        c::reference_heading{c::gfx950_target, "sample", 7, 5},
        c::reference_config{{.scalar=44, .vector=33, .accumulator_offset=36, .accumulator_count=4},
            {2, 3}, {4, 8}, {1, 2}, {4, 8}, {true, false}, true},
    }};
    CHECK(c::render_reference_assembly(model) ==
        "\n/******************************************/\n"
        "/* Begin Kernel                           */\n"
        "/******************************************/\n"
        ".amdgcn_target \"amdgcn-amd-amdhsa--gfx950\"\n"
        ".text\n.protected sample\n.globl sample\n.p2align 7\n.type sample,@function\n"
        ".section .rodata,#alloc\n.p2align 5\n"
        ".text\n/* Num VGPR   =33 */\n/* Num AccVGPR=4 */\n/* Num SGPR   =44 */\n\n"
        "/******************************************/\n"
        "/* Optimizations and Config:              */\n"
        "/******************************************/\n"
        "/* ThreadTile= 2 x 3 */\n/* SubGroup= 4 x 8 */\n"
        "/* VectorWidthA=1 */\n/* VectorWidthB=2 */\n"
        "/* GlobalReadVectorWidthA=4, GlobalReadVectorWidthB=8 */\n"
        "/* DirectToLdsA=True */\n/* DirectToLdsB=False */\n/* UseSgprForGRO=True */\n");
}

TEST_CASE("Reference SRD upper word spells the raw value and decoded bit fields", "[reference-renderer][isolated-unit]") {
    // Set concrete fields at the two ends and in the middle. The fixture also
    // keeps neighboring fields clear so a bit shifted into either is visible.
    const c::kernel_assembly model{{c::reference_srd_upper_word{0xc0080005}}};
    const auto text = c::render_reference_assembly(model);
    CHECK(text.find("Bits 127:96 of SRD.") != std::string::npos);
    CHECK(text.find("hex: 0xc0080005") != std::string::npos);
    CHECK(text.find("dst_sel_x (3b): 5") != std::string::npos);
    CHECK(text.find("dst_sel_y (3b): 0") != std::string::npos);
    CHECK(text.find("user_vm_enable (1b): 1") != std::string::npos);
    CHECK(text.find("user_vm_mode (1b): 0") != std::string::npos);
    CHECK(text.find("_unusedB (2b): 0") != std::string::npos);
    CHECK(text.find("type (2b): 3") != std::string::npos);
    CHECK(text.ends_with(".set Srd127_96, 0xc0080005\n"));
}

TEST_CASE("Reference comments and banners preserve indentation and blank delimiters", "[reference-renderer][isolated-unit]") {
    const c::kernel_assembly model{{
        c::reference_banner{"Stores"},
        c::reference_comment{"Wait for C", c::reference_comment_style::line, 2},
        c::reference_blank{},
        c::reference_comment{"D ready", c::reference_comment_style::block, 4},
    }};
    CHECK(c::render_reference_assembly(model) ==
        "/******************************************/\n"
        "/* Stores                                 */\n"
        "/******************************************/\n"
        "  // Wait for C\n\n"
        "    /* D ready */\n");
}
