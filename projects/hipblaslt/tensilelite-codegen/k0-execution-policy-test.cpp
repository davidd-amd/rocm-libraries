// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-execution-policy.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <type_traits>

namespace {
namespace app = tensilelite::app;
namespace cg = tensilelite::codegen;

static_assert(std::is_trivially_copyable_v<app::k0_execution_policy>);

TEST_CASE("Ordinary K0 resolves the execution policies used in its incumbent captures", "[isolated-unit][target-policy]") {
    SECTION("gfx90a keeps the legacy MFMA syntax and scalar grouped search") {
        const auto policy = app::resolve_k0_execution_policy(cg::amdgpu_target{"gfx90a"});
        CHECK(policy.grouped_search == app::grouped_search_method::scalar);
        CHECK(policy.fp16_mfma_spelling == cg::mfma_operand_suffix::joined_f16);
        CHECK(policy.load_notes == cg::tail_load_notes::include_components);
        CHECK(policy.transcendental_wait == cg::activation_transcendental_wait::not_required);
    }
    SECTION("gfx942 and gfx950 use wave grouped search and wait after transcendental operations") {
        const auto target_name = GENERATE("gfx942", "gfx950");
        CAPTURE(target_name);
        const auto policy = app::resolve_k0_execution_policy(cg::amdgpu_target{target_name});
        CHECK(policy.grouped_search == app::grouped_search_method::wave_parallel);
        CHECK(policy.fp16_mfma_spelling == cg::mfma_operand_suffix::separated_f16);
        CHECK(policy.load_notes == cg::tail_load_notes::omit);
        CHECK(policy.transcendental_wait == cg::activation_transcendental_wait::required);
    }
    SECTION("A descriptor target outside the K0 replay cannot borrow an execution policy") {
        const auto target_name = GENERATE("gfx908", "gfx1100", "gfx1201", "gfx1250");
        CAPTURE(target_name);
        REQUIRE_THROWS_MATCHES(app::resolve_k0_execution_policy(cg::amdgpu_target{target_name}),
            std::invalid_argument, Catch::Matchers::Message("ordinary K0 execution policy is unsupported on this target"));
    }
}
} // namespace
