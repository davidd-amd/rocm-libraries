// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "epilogue.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {
namespace c = tensilelite::codegen;
using Catch::Matchers::Message;
using c::make_scalar_register_operand;
using c::make_vector_register_operand;
using c::register_index;

TEST_CASE("Activation metadata and emission reject an operation outside the public enum",
          "[isolated-unit][activation]")
{
    // Selector 4 is between the supported GELU (3) and ReLU (5) encodings.
    constexpr auto unknown = static_cast<c::activation_kind>(4);
    SECTION("The selector has no reference activation name")
    {
        REQUIRE_THROWS_MATCHES(c::activation_spec(unknown), std::invalid_argument,
                               Message("unsupported activation"));
    }
    SECTION("It cannot generate code for a different activation")
    {
        REQUIRE_THROWS_MATCHES(c::activate(unknown,
                                   make_vector_register_operand(register_index{24}),
                                   make_vector_register_operand(register_index{25}),
                                   make_scalar_register_operand(register_index{61}),
                                   make_scalar_register_operand(register_index{62})),
                               std::invalid_argument, Message("unsupported activation"));
    }
}
} // namespace
