// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-compute-probe-bindings.hpp"
#include "artifact-comparison.hpp"
#include "compute.hpp"
#include "probe.hpp"

#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace {

namespace app = tensilelite::app;
namespace codegen = tensilelite::codegen;
using codegen::ComputeProbeMode;
using codegen::WavefrontSize;

void require(bool condition, std::string_view failure)
{
    if(!condition)
        throw std::runtime_error(std::string(failure));
}

std::string render(const codegen::Sequence& sequence)
{
    std::ostringstream text;
    text << sequence;
    return text.str();
}

codegen::ArtifactSet build_artifacts(ComputeProbeMode mode)
{
    using codegen::s;
    using codegen::v;
    const bool batched = mode == ComputeProbeMode::batched;
    const auto wave = batched ? WavefrontSize::wave32 : WavefrontSize::wave64;

    const auto probe = codegen::build_compute_probe(
        mode, app::k0_compute_probe_argument_slots, codegen::reference_probe_register_pins(mode),
        WavefrontSize::wave64);
    std::ostringstream text;
    codegen::declarations(text, probe.symbol, probe.body, app::k0_launch_argument_layout, probe.usage);

    return {{"probe.s", text.str()},
            {"load-a.s", render(codegen::load_argument(app::k0_launch_argument_layout.find("A"),
                                                      s(24, 2), s(0, 2)))},
            {"alpha-guard.s", render(codegen::emit_alpha_zero_guard(s(12), s(13), "keep_k", wave))},
            {"pack.s", render(codegen::pack_half_quad(v(14, 2), v(18, 4)))}};
}

void require_literals(const codegen::ArtifactSet& artifacts, ComputeProbeMode mode)
{
    const bool batched = mode == ComputeProbeMode::batched;
    require(artifacts.at("load-a.s") == "  s_load_dwordx2 s[24:25], s[0:1], 32\n",
            "A pointer load differs from the K0 slot");
    require(artifacts.at("alpha-guard.s")
                == (batched ? "  v_cmp_eq_f32 vcc_lo, s12, 0.0\n"
                            : "  v_cmp_eq_f32 vcc, s12, 0.0\n")
                       + std::string("  s_cbranch_vccz keep_k\n  s_mov_b32 s13, 0\nkeep_k:\n"),
            "Wrong alpha guard or wave condition");
    require(artifacts.at("pack.s") == "  v_lshlrev_b32 v19, 16, v19\n"
                                      "  v_or_b32 v14, v18, v19\n"
                                      "  v_lshlrev_b32 v21, 16, v21\n"
                                      "  v_or_b32 v15, v20, v21\n",
            "Wrong half packing sequence");
    const auto& probe = artifacts.at("probe.s");
    require(probe.find(batched ? "native_mfma_batched_probe_not_k0:"
                               : "native_mfma_normal_probe_not_k0:") != std::string::npos
                && probe.find("    .wavefront_size: 64\n") != std::string::npos
                && probe.find("    .kernarg_segment_size: 176\n") != std::string::npos,
            "Unexpected probe identity or metadata");
}

void require_comparator_rejects_mutations()
{
    using Kind = codegen::ArtifactDifferenceKind;
    using Difference = codegen::ArtifactDifference;
    const codegen::ArtifactSet expected{{"first.s", ""}, {"nested/probe.o", {"\0\xff", 2}}};
    auto candidate = expected;
    candidate.at("nested/probe.o")[1] = '\x7f';
    require(codegen::first_artifact_difference(expected, candidate)
                == Difference{Kind::changed, "nested/probe.o", 1, 0xff, 0x7f},
            "Changed binary byte was not detected");
    candidate.at("nested/probe.o").resize(1);
    require(codegen::first_artifact_difference(expected, candidate)
                == Difference{Kind::changed, "nested/probe.o", 1, 0xff, {}},
            "Unexpected end of file was not detected");
    require(codegen::first_artifact_difference(candidate, expected)
                == Difference{Kind::changed, "nested/probe.o", 1, {}, 0xff},
            "Trailing binary byte was not detected");
    candidate = expected;
    candidate.erase("first.s");
    require(codegen::first_artifact_difference(expected, candidate)
                == Difference{Kind::missing, "first.s", 0, {}, {}},
            "Missing empty artifact was not detected");
    require(codegen::first_artifact_difference(candidate, expected)
                == Difference{Kind::added, "first.s", 0, {}, {}},
            "Added empty artifact was not detected");
    candidate.emplace("renamed.s", "");
    require(codegen::first_artifact_difference(expected, candidate)
                == Difference{Kind::missing, "first.s", 0, {}, {}},
            "Renamed artifact was not detected at the first differing name");
}

}

int main()
{
    try
    {
        constexpr std::array modes{ComputeProbeMode::compute, ComputeProbeMode::batched};
        const std::array references{build_artifacts(modes[0]), build_artifacts(modes[1])};
        for(std::size_t i = 0; i < modes.size(); ++i)
            require_literals(references[i], modes[i]);
        require(references[0].at("probe.s") != references[1].at("probe.s"),
                "Interleaved requests must produce distinct probes");
        for(unsigned round = 0; round < 3; ++round)
            for(std::size_t i = 0; i < modes.size(); ++i)
                if(const auto diff
                   = codegen::first_artifact_difference(references[i], build_artifacts(modes[i])))
                    throw std::runtime_error(std::string(i == 0 ? "Ordinary" : "Batched")
                                             + " probe changed in memory: " + diff->name
                                             + " at byte " + std::to_string(diff->offset));
        require_comparator_rejects_mutations();
        std::cout << "Three interleaved repetitions of both requests match in memory.\n";
    }
    catch(const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
