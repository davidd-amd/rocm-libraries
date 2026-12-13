// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "artifact-comparison.hpp"
#include "compute.hpp"
#include "probe.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <sstream>

namespace {

namespace app = tensilelite::app;
namespace codegen = tensilelite::codegen;
using codegen::compute_probe_mode;
using codegen::wavefront_size;

std::string render(const codegen::instruction_sequence& sequence)
{
    std::ostringstream text;
    text << sequence;
    return text.str();
}

codegen::artifact_set build_artifacts(compute_probe_mode mode)
{
    using codegen::make_scalar_register_operand;
    using codegen::register_index;
    using codegen::register_count;
    using codegen::make_vector_register_operand;
    const bool batched = mode == compute_probe_mode::batched;
    const auto wave = batched ? wavefront_size::wave32 : wavefront_size::wave64;

    const auto probe = codegen::build_compute_probe(
        mode, app::k0_compute_probe_argument_slots, codegen::reference_probe_register_pins(mode),
        wavefront_size::wave64);
    std::ostringstream text;
    codegen::declarations(text, probe.symbol, probe.body, app::k0_launch_argument_layout, probe.usage);

    return {{"probe.s", text.str()},
            {"load-a.s", render(codegen::load_argument(app::k0_launch_argument_layout.find("A"),
                                                      make_scalar_register_operand(register_index{24}, register_count{2}), make_scalar_register_operand(register_index{0}, register_count{2})))},
            {"alpha-guard.s", render(codegen::emit_alpha_zero_guard(make_scalar_register_operand(register_index{12}), make_scalar_register_operand(register_index{13}), "keep_k", wave))},
            {"pack.s", render(codegen::pack_half_quad(make_vector_register_operand(register_index{14}, register_count{2}), make_vector_register_operand(register_index{18}, register_count{4})))}};
}

void require_literals(const codegen::artifact_set& artifacts, compute_probe_mode mode)
{
    const bool batched = mode == compute_probe_mode::batched;
    CAPTURE(batched);
    REQUIRE(artifacts.at("load-a.s") == "  s_load_dwordx2 s[24:25], s[0:1], 32\n");
    REQUIRE(artifacts.at("alpha-guard.s")
            == (batched ? "  v_cmp_eq_f32 vcc_lo, s12, 0.0\n"
                        : "  v_cmp_eq_f32 vcc, s12, 0.0\n")
                   + std::string("  s_cbranch_vccz keep_k\n  s_mov_b32 s13, 0\nkeep_k:\n"));
    REQUIRE(artifacts.at("pack.s") == "  v_lshlrev_b32 v19, 16, v19\n"
                                      "  v_or_b32 v14, v18, v19\n"
                                      "  v_lshlrev_b32 v21, 16, v21\n"
                                      "  v_or_b32 v15, v20, v21\n");
    const auto& probe = artifacts.at("probe.s");
    REQUIRE(probe.find(batched ? "native_mfma_batched_probe_not_k0:"
                               : "native_mfma_normal_probe_not_k0:") != std::string::npos);
    REQUIRE(probe.find("    .wavefront_size: 64\n") != std::string::npos);
    REQUIRE(probe.find("    .kernarg_segment_size: 176\n") != std::string::npos);
}

}

TEST_CASE("Artifact comparator reports the first changed byte or file")
{
    using kind = codegen::artifact_difference_kind;
    using difference = codegen::artifact_difference;
    const codegen::artifact_set expected{{"first.s", ""}, {"nested/probe.o", {"\0\xff", 2}}};
    auto candidate = expected;
    candidate.at("nested/probe.o")[1] = '\x7f';
    // Changed binary byte was not detected.
    REQUIRE((codegen::first_artifact_difference(expected, candidate)
                == difference{kind::changed, "nested/probe.o", 1, 0xff, 0x7f}));
    candidate.at("nested/probe.o").resize(1);
    // Unexpected end of file was not detected.
    REQUIRE((codegen::first_artifact_difference(expected, candidate)
                == difference{kind::changed, "nested/probe.o", 1, 0xff, {}}));
    // Trailing binary byte was not detected.
    REQUIRE((codegen::first_artifact_difference(candidate, expected)
                == difference{kind::changed, "nested/probe.o", 1, {}, 0xff}));
    candidate = expected;
    candidate.erase("first.s");
    // Missing empty artifact was not detected.
    REQUIRE((codegen::first_artifact_difference(expected, candidate)
                == difference{kind::missing, "first.s", 0, {}, {}}));
    // Added empty artifact was not detected.
    REQUIRE((codegen::first_artifact_difference(candidate, expected)
                == difference{kind::added, "first.s", 0, {}, {}}));
    candidate.emplace("renamed.s", "");
    // Renamed artifact was not detected at the first differing name.
    REQUIRE((codegen::first_artifact_difference(expected, candidate)
                == difference{kind::missing, "first.s", 0, {}, {}}));
}

TEST_CASE("Compute probe primitives stay identical across interleaved requests")
{
    constexpr std::array modes{compute_probe_mode::compute, compute_probe_mode::batched};
    const std::array references{build_artifacts(modes[0]), build_artifacts(modes[1])};
    for(std::size_t i = 0; i < modes.size(); ++i)
        require_literals(references[i], modes[i]);
    REQUIRE(references[0].at("probe.s") != references[1].at("probe.s"));
    for(unsigned round = 0; round < 3; ++round)
        for(std::size_t i = 0; i < modes.size(); ++i)
        {
            CAPTURE(round, modes[i]);
            const auto diff = codegen::first_artifact_difference(references[i], build_artifacts(modes[i]));
            if(diff)
                FAIL("Probe changed in memory: " << diff->name << " at byte " << diff->offset);
            REQUIRE_FALSE(diff.has_value());
        }
}
