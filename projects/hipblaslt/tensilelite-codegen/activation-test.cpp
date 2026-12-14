// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "epilogue.hpp"
#include "output-activation.hpp"
#include "typed-assembly-test-model.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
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

TEST_CASE("Activation can omit only the waits that guard the transcendental operations",
    "[isolated-unit][activation][cdna-emission]") {
    namespace model = tensilelite::test::typed_assembly;
    const auto kind = GENERATE(c::activation_kind::gelu, c::activation_kind::sigmoid, c::activation_kind::silu);
    CAPTURE(static_cast<unsigned>(kind));
    const auto emit = [&](c::activation_transcendental_wait policy) {
        c::reduction_detail::writer writer;
        c::emit_reference_activation(writer, kind, c::batch_detail::operand(model::vgpr(10)), model::vgpr(11),
            {"alpha", model::sgpr(2)}, {"beta", model::sgpr(3)}, policy);
        return writer.assembly;
    };

    SECTION("A wait follows each exponential and reciprocal when the target requires it") {
        const auto activation = emit(c::activation_transcendental_wait::required);
        const model::program code(activation);
        const auto after_exp = code.next("v_exp_f32") + 1;
        const auto after_rcp = code.next("v_rcp_f32") + 1;
        model::check_op(code.ops.at(after_exp), "s_nop", {std::int64_t{0}});
        model::check_op(code.ops.at(after_rcp), "s_nop", {std::int64_t{0}});
        model::check_activation_waits(activation, 2, 0, true);
    }
    SECTION("Omitting the waits leaves the math and its reference comments intact") {
        const auto unguarded = emit(c::activation_transcendental_wait::not_required);
        model::check_activation_waits(unguarded, 2, 0, false);
        const model::program code(unguarded);
        const auto& exp = code.ops.at(code.next("v_exp_f32"));
        const auto& rcp = code.ops.at(code.next("v_rcp_f32"));
        REQUIRE(exp.style != nullptr);
        REQUIRE(rcp.style != nullptr);
        CHECK(exp.style->comment == "exp step 2");
        if (kind == c::activation_kind::gelu) CHECK(rcp.style->comment == "1 / (e^2x + 1)");
        else CHECK(rcp.style->comment == "1 / (1 + exp(-x))");
    }
}
} // namespace
