// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-reference-layout.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {
namespace app = tensilelite::app;
namespace c = tensilelite::codegen;
using Catch::Matchers::Message;

const c::reference_alias& alias(const c::kernel_assembly& assembly, std::string_view name)
{
    const auto entry = std::find_if(assembly.sections.begin(), assembly.sections.end(),
                                   [name](const auto& section) {
        const auto* candidate = std::get_if<c::reference_alias>(&section);
        return candidate && candidate->name == name;
    });
    REQUIRE(entry != assembly.sections.end());
    return std::get<c::reference_alias>(*entry);
}

void require_register(c::register_operand reg, c::operand_bank bank, unsigned first, unsigned width)
{
    CHECK(reg.bank == bank);
    CHECK(reg.first == first);
    CHECK(reg.width == width);
}

TEST_CASE("K0 layout declares the entry and build resources for its requested symbol",
          "[isolated-unit][k0-layout]")
{
    const auto target = GENERATE("gfx950", "gfx942");
    const auto layout = app::k0_reference_layout(app::ordinary_gfx950, "known_k0", c::amdgpu_target(target));
    const auto& heading = std::get<c::reference_heading>(layout.heading.sections.at(0));
    CHECK(heading.target.processor() == target);
    CHECK(heading.symbol == "known_k0");
    CHECK(std::get<c::reference_label>(layout.entry_aliases.sections.at(0)).name == "known_k0");
    const auto& config = std::get<c::reference_config>(layout.config.sections.at(0));
    // The captured K0 assembly declares 76 SGPRs, 27 VGPRs and a 4 x 1 thread tile.
    CHECK(config.usage.scalar == 76);
    CHECK(config.usage.vector == 27);
    CHECK(config.thread_tile == std::array{4u, 1u});
    CHECK(config.subgroup == std::array{8u, 32u});
    CHECK(config.global_read_width == std::array{1u, 1u});
    CHECK(config.direct_to_lds == std::array{false, false});
    CHECK(config.scalar_global_read_offsets);
    const auto& tail = std::get<c::reference_instructions>(layout.trailer.sections.at(0));
    REQUIRE(tail.sequence.nodes().size() == 2);
    CHECK(std::get<c::assembly_label>(tail.sequence.nodes().front()).name == "label_KernelEnd");
    CHECK(std::get<c::assembly_instruction>(tail.sequence.nodes().back()).opcode == "s_endpgm");
    CHECK(std::get<c::reference_label>(layout.trailer.sections.at(1)).name == "label_ASM_End");
}

TEST_CASE("K0 register aliases describe the two supported staging layouts",
          "[isolated-unit][k0-layout]")
{
    const auto [tile_n, waves_n, workgroup_x, serial, staging_a, read_offset_b] =
        GENERATE(table<unsigned, unsigned, unsigned, unsigned, unsigned, unsigned>({
            {32, 2, 32, 26, 4, 69},
            {16, 1, 16, 30, 8, 73},
        }));
    CAPTURE(tile_n);
    auto config = app::ordinary_gfx950;
    config.tile[1] = tile_n;
    config.wave_group[1] = waves_n;
    config.workgroup.x = workgroup_x;
    const auto layout = app::k0_reference_layout(config);

    // K0's 12 MFMA operand VGPRs precede the A and B staging loads.
    // Halving the number of lane groups doubles A loads; B still issues four.
    CHECK(std::get<c::reference_integer>(alias(layout.entry_aliases, "MT1").assignment).value == tile_n);
    const auto& b = std::get<c::register_offset>(alias(layout.entry_aliases, "vgprG2LB").assignment);
    CHECK(b.base.name == "vgprG2LB_BASE");
    CHECK(b.offset == 0);
    CHECK(b.base.range.first == 18 + staging_a);
    CHECK(b.base.range.width == 4);
    require_register(std::get<c::register_operand>(alias(layout.entry_aliases, "vgprSerial").assignment),
                     c::operand_bank::vector, serial, 1);
    require_register(std::get<c::register_operand>(
                         alias(layout.join_aliases, "sgprScalarGlobalReadOffsetA").assignment),
                     c::operand_bank::scalar, 66, staging_a - 1);
    require_register(std::get<c::register_operand>(
                         alias(layout.join_aliases, "sgprScalarGlobalReadOffsetB").assignment),
                     c::operand_bank::scalar, read_offset_b, 3);
}

TEST_CASE("K0 entry aliases preserve the captured ABI and buffer limits", "[isolated-unit][k0-layout]")
{
    const auto layout = app::k0_reference_layout();
    SECTION("Register ranges reserve space for both words of a pointer")
    {
        const auto [name, start, count] = GENERATE(table<std::string_view, unsigned, unsigned>({
            {"sgprKernArgAddress", 0, 2}, {"sgprAddressA", 28, 2}, {"sgprAddressD", 38, 2},
            {"sgprSrdC", 20, 4}, {"sgprSrdD", 16, 4},
        }));
        CAPTURE(name);
        require_register(std::get<c::register_operand>(alias(layout.entry_aliases, name).assignment),
                         c::operand_bank::scalar, start, count);
    }
    SECTION("Free dimensions and leading dimensions use distinct words")
    {
        const auto [name, base, word] =
            GENERATE(table<std::string_view, std::string_view, unsigned>({
                {"sgprSizeI", "sgprSizesFree", 0}, {"sgprSizeJ", "sgprSizesFree", 1},
                {"sgprSizeK", "sgprSizesFree", 2}, {"sgprStrideD1J", "sgprStridesD", 0},
                {"sgprStrideDK", "sgprStridesD", 1},
            }));
        CAPTURE(name);
        const auto& reg = std::get<c::register_offset>(alias(layout.entry_aliases, name).assignment);
        CHECK(reg.base.name == base);
        CHECK(reg.offset == word);
    }
    SECTION("Buffer limit and out-of-bounds sentinel are distinct hexadecimal aliases")
    {
        const auto limit = std::get<c::reference_integer>(alias(layout.entry_aliases, "BufferLimit").assignment);
        const auto oob = std::get<c::reference_integer>(alias(layout.entry_aliases, "BufferOOB").assignment);
        CHECK(limit.style == c::integer_style::hexadecimal);
        CHECK(oob.style == c::integer_style::hexadecimal);
        CHECK(limit.value == 0xffffffff);
        CHECK(oob.value == 0xfffff000);
    }
}

TEST_CASE("K0 layout binds the alpha guard to the ABI's alpha and reduction length",
          "[isolated-unit][k0-layout]")
{
    const auto layout = app::k0_reference_layout();
    const auto& guard = std::get<c::reference_instructions>(layout.alpha_guard.sections.at(1));
    const auto& nodes = guard.sequence.nodes();
    REQUIRE(nodes.size() == 4);
    const auto& compare = std::get<c::assembly_instruction>(nodes[0]);
    CHECK(compare.opcode == "v_cmp_eq_f32");
    CHECK(std::get<std::string>(compare.operands.at(0)) == "vcc");
    require_register(std::get<c::register_operand>(compare.operands.at(1)), c::operand_bank::scalar, 36, 1);
    const auto& branch = std::get<c::assembly_instruction>(nodes[1]);
    CHECK(branch.opcode == "s_cbranch_vccz");
    CHECK(std::get<std::string>(branch.operands.at(0)) == "label_AlphaNonZero");
    const auto& zero = std::get<c::assembly_instruction>(nodes[2]);
    CHECK(zero.opcode == "s_mov_b32");
    require_register(std::get<c::register_operand>(zero.operands.at(0)), c::operand_bank::scalar, 27, 1);
    CHECK(std::get<std::int64_t>(zero.operands.at(1)) == 0);
    CHECK(std::get<c::assembly_label>(nodes[3]).name == "label_AlphaNonZero");
}

TEST_CASE("K0 layout rejects tile geometry outside its reference profiles", "[isolated-unit][k0-layout]")
{
    auto config = app::ordinary_gfx950;
    config.tile[1] = 64;
    REQUIRE_THROWS_MATCHES(app::k0_reference_layout(config), std::invalid_argument,
                           Message("unsupported ordinary reduction geometry"));
}
} // namespace
