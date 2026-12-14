// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "target-architecture.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <sstream>
#include <string>
#include <type_traits>

namespace {
namespace c = tensilelite::codegen;

static_assert(std::is_trivially_copyable_v<c::amdgpu_target>);

SCENARIO("An AMDGPU target preserves the exact supported processor and qualifier",
         "[isolated-unit][target-architecture]") {
    GIVEN("a supported target supplied by a temporary string") {
        const auto [id, processor, suffix] = GENERATE(table<std::string_view, std::string_view, std::string_view>({
            {"gfx803", "gfx803", ""},
            {"gfx90a:xnack+", "gfx90a", ":xnack+"},
            {"gfx942:xnack-", "gfx942", ":xnack-"},
            {"gfx1201", "gfx1201", ""},
            {"gfx1250", "gfx1250", ""},
            {"gfx1250-strict:xnack-", "gfx1250-strict", ":xnack-"},
        }));
        CAPTURE(id);
        const c::amdgpu_target target{std::string(id)};
        THEN("the target owns a stable spelling for the assembly directive") {
            CHECK(target.processor() == processor);
            CHECK(target.suffix() == suffix);
            std::ostringstream text;
            c::emit_target_directive(text, target);
            CHECK(text.str() == ".amdgcn_target \"amdgcn-amd-amdhsa--" + std::string(id) + "\"\n");
        }
    }
    GIVEN("an unsupported processor name or qualifier") {
        const auto [id, diagnostic] = GENERATE(table<std::string_view, std::string_view>({
            {"", "unknown AMDGPU processor"},
            {"gfx9999", "unknown AMDGPU processor"},
            {"gfx1250-stric", "unknown AMDGPU processor"},
            {"gfx1100:xnack+", "unsupported AMDGPU target qualifier"},
            {"gfx942:", "unsupported AMDGPU target qualifier"},
            {"gfx950:xnack-typo", "unsupported AMDGPU target qualifier"},
            {"gfx942:xnack-:xnack+", "unsupported AMDGPU target qualifier"},
        }));
        CAPTURE(id);
        THEN("the name cannot silently fall back to another processor or mode") {
            REQUIRE_THROWS_MATCHES(c::amdgpu_target(id), std::invalid_argument,
                                   Catch::Matchers::Message(std::string(diagnostic)));
        }
    }
}
} // namespace
