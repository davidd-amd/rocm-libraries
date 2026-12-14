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
    using codegen::make_vector_register_operand;
    using codegen::register_count;
    using codegen::register_index;
    const auto wave = mode == compute_probe_mode::batched ? wavefront_size::wave32 : wavefront_size::wave64;
    const auto probe = codegen::build_compute_probe(
        mode, app::k0_compute_probe_argument_slots, codegen::reference_probe_register_pins(mode),
        wavefront_size::wave64);
    std::ostringstream text;
    codegen::declarations(text, probe.symbol, probe.body, app::k0_launch_argument_layout, probe.usage);

    const auto argument_base = make_scalar_register_operand(register_index{0}, register_count{2});
    const auto a_pointer = make_scalar_register_operand(register_index{24}, register_count{2});
    const auto alpha = make_scalar_register_operand(register_index{12});
    const auto depth = make_scalar_register_operand(register_index{13});
    const auto packed = make_vector_register_operand(register_index{14}, register_count{2});
    const auto halves = make_vector_register_operand(register_index{18}, register_count{4});
    return {{"probe.s", text.str()},
            {"load-a.s", render(codegen::load_argument(app::k0_launch_argument_layout.find("A"), a_pointer, argument_base))},
            {"alpha-guard.s", render(codegen::emit_alpha_zero_guard(alpha, depth, "keep_k", wave))},
            {"pack.s", render(codegen::pack_half_quad(packed, halves))}};
}

std::string_view name(compute_probe_mode mode)
{
    return mode == compute_probe_mode::batched ? "batched compute" : "compute";
}

void check_reference(const codegen::artifact_set& artifacts, compute_probe_mode mode)
{
    const bool batched = mode == compute_probe_mode::batched;
    const auto expected_alpha = std::string(batched ? "  v_cmp_eq_f32 vcc_lo, s12, 0.0\n"
                                                    : "  v_cmp_eq_f32 vcc, s12, 0.0\n")
                                + "  s_cbranch_vccz keep_k\n  s_mov_b32 s13, 0\nkeep_k:\n";
    const codegen::artifact_set expected{
        {"load-a.s", "  s_load_dwordx2 s[24:25], s[0:1], 32\n"},
        {"alpha-guard.s", expected_alpha},
        {"pack.s", "  v_lshlrev_b32 v19, 16, v19\n"
                   "  v_or_b32 v14, v18, v19\n"
                   "  v_lshlrev_b32 v21, 16, v21\n"
                   "  v_or_b32 v15, v20, v21\n"}
    };
    for (const auto& [file, text] : expected)
        if (artifacts.at(file) != text)
            throw std::runtime_error(std::string(name(mode)) + " rendered unexpected " + file);
    const auto& probe = artifacts.at("probe.s");
    for (const auto expected_fragment : {
             batched ? "native_mfma_batched_probe_not_k0:" : "native_mfma_normal_probe_not_k0:",
             "    .wavefront_size: 64\n", "    .kernarg_segment_size: 176\n"})
        if (probe.find(expected_fragment) == std::string::npos)
            throw std::runtime_error(std::string(name(mode)) + " probe is missing " + expected_fragment);
}

} // namespace

int main()
{
    try {
        constexpr std::array modes{compute_probe_mode::compute, compute_probe_mode::batched};
        const std::array references{build_artifacts(modes[0]), build_artifacts(modes[1])};
        check_reference(references[0], modes[0]);
        check_reference(references[1], modes[1]);
        if (references[0].at("probe.s") == references[1].at("probe.s"))
            throw std::runtime_error("compute and batched compute emitted the same probe");

        // These requests share process state. Repeated launches of the CLI cannot
        // detect a builder that leaves state behind for the next invocation.
        for (unsigned round = 1; round <= 3; ++round)
            for (std::size_t i = 0; i < modes.size(); ++i) {
                const auto difference = codegen::first_artifact_difference(references[i], build_artifacts(modes[i]));
                if (difference)
                    throw std::runtime_error(std::string(name(modes[i])) + " on round "
                        + std::to_string(round) + ": " + codegen::format_artifact_difference(*difference));
            }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
