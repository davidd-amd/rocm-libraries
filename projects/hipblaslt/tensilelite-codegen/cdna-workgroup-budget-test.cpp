// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "cdna-workgroup-budget.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {
namespace c = tensilelite::codegen;

// Before grouped search, both independent incumbent captures report these
// live registers and the same per-workgroup LDS allocation.
constexpr c::cdna_workgroup_resources before_grouped_search{
    .threads = 256, .lds_bytes = 12672, .scalar_registers = 56,
    .vector_registers = 27, .accumulator_registers = 4};

TEST_CASE("The captured grouped search gets a different register budget on gfx942 and gfx950",
          "[isolated-unit][workgroup-budget]") {
    const auto [target, groups, vgprs] = GENERATE(table<std::string_view, unsigned, unsigned>({
        {"gfx942", 5, 88},
        {"gfx950", 8, 56},
    }));
    CAPTURE(target);
    const auto budget = c::estimate_cdna_workgroup_budget(c::amdgpu_target(target), before_grouped_search);
    CHECK(budget.resident_workgroups == groups);
    CHECK(budget.vector_register_limit == vgprs);
}

TEST_CASE("CDNA residency rounds LDS, waves, and the unified register file at hardware boundaries",
          "[isolated-unit][workgroup-budget]") {
    auto resources = before_grouped_search;
    SECTION("A byte past the eight-group LDS limit consumes another allocation block") {
        const auto [lds_bytes, groups, vgprs] = GENERATE(table<unsigned, unsigned, unsigned>({
            {8192, 8, 56},
            {8193, 7, 64},
        }));
        resources.lds_bytes = lds_bytes;
        const auto budget = c::estimate_cdna_workgroup_budget(c::amdgpu_target("gfx942"), resources);
        CHECK(budget.resident_workgroups == groups);
        CHECK(budget.vector_register_limit == vgprs);
    }
    SECTION("A fifth wave in one workgroup takes two slots per SIMD") {
        resources.threads = 320;
        const auto budget = c::estimate_cdna_workgroup_budget(c::gfx950_target, resources);
        CHECK(budget.resident_workgroups == 4);
        CHECK(budget.vector_register_limit == 56);
    }
    SECTION("AGPRs leave no room to grow the VGPR footprint at eight groups") {
        resources.vector_registers = 24;
        resources.accumulator_registers = 40;
        const auto budget = c::estimate_cdna_workgroup_budget(c::gfx950_target, resources);
        CHECK(budget.resident_workgroups == 8);
        CHECK(budget.vector_register_limit == 24);
    }
    SECTION("Unused LDS and vector registers do not limit residency") {
        resources.lds_bytes = 0;
        resources.vector_registers = 0;
        resources.accumulator_registers = 0;
        const auto budget = c::estimate_cdna_workgroup_budget(c::gfx950_target, resources);
        CHECK(budget.resident_workgroups == 8);
        CHECK(budget.vector_register_limit == 64);
    }
    SECTION("A GFX9 compute unit's scalar pool can limit residency even with tiny allocations elsewhere") {
        resources.scalar_registers = 102;
        const auto budget = c::estimate_cdna_workgroup_budget(c::gfx950_target, resources);
        CHECK(budget.resident_workgroups == 7);
        CHECK(budget.vector_register_limit == 64);
    }
    SECTION("A single resident group still cannot use more than the addressable VGPR bank") {
        resources.lds_bytes = 65536;
        const auto budget = c::estimate_cdna_workgroup_budget(c::amdgpu_target("gfx90a"), resources);
        CHECK(budget.resident_workgroups == 1);
        CHECK(budget.vector_register_limit == 256);
    }
    SECTION("A single group that cannot fit has no register budget") {
        const auto test_lds = GENERATE(true, false);
        if (test_lds) {
            resources.lds_bytes = 65537;
        } else {
            resources.threads = 1024;
            resources.vector_registers = 256;
            resources.accumulator_registers = 256;
        }
        const auto budget = c::estimate_cdna_workgroup_budget(c::amdgpu_target("gfx90a"), resources);
        CHECK(budget.resident_workgroups == 0);
        CHECK(budget.vector_register_limit == 0);
    }
}

TEST_CASE("A unified CDNA budget declines unsupported targets and impossible resource counts",
          "[isolated-unit][workgroup-budget]") {
    SECTION("Targets with a different register file use a different occupancy rule") {
        const auto target = GENERATE("gfx908", "gfx1100", "gfx1250");
        REQUIRE_THROWS_MATCHES(c::estimate_cdna_workgroup_budget(c::amdgpu_target(target), before_grouped_search),
                               std::invalid_argument,
                               Catch::Matchers::Message("CDNA workgroup budget requires unified accumulator registers"));
    }
    SECTION("Resource counts stay within the target's addressable limits") {
        const auto [resource, value] = GENERATE(table<unsigned c::cdna_workgroup_resources::*, unsigned>({
            {&c::cdna_workgroup_resources::threads, 0},
            {&c::cdna_workgroup_resources::threads, 1025},
            {&c::cdna_workgroup_resources::scalar_registers, 0},
            {&c::cdna_workgroup_resources::scalar_registers, 103},
            {&c::cdna_workgroup_resources::vector_registers, 257},
            {&c::cdna_workgroup_resources::accumulator_registers, 257},
        }));
        auto resources = before_grouped_search;
        resources.*resource = value;
        CAPTURE(value);
        REQUIRE_THROWS_MATCHES(c::estimate_cdna_workgroup_budget(c::gfx950_target, resources),
                               std::invalid_argument, Catch::Matchers::Message("invalid CDNA workgroup resources"));
    }
}
} // namespace
