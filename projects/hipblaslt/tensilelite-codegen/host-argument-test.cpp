// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "host-argument-policy.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <limits>

namespace {
using tensilelite::codegen::argument_batching;
using tensilelite::codegen::argument_form;
using tensilelite::codegen::argument_form_decision;
using tensilelite::codegen::argument_type_bit_layout;
using tensilelite::codegen::argument_type_mask_comment;
using tensilelite::codegen::batch_storage;
using tensilelite::codegen::host_argument_policy;
using tensilelite::codegen::packed_split_fields;
using tensilelite::codegen::split_argument_encoding;
using tensilelite::codegen::decode_packed_split_fields;
using tensilelite::codegen::validate_argument_form;

constexpr argument_batching strided{{false, true}, batch_storage::strided};
constexpr argument_batching pointer_array{{false, true}, batch_storage::pointer_array};
constexpr argument_batching legacy_general_batch{{false, false}, batch_storage::pointer_array};
constexpr argument_batching grouped_strided{{true, true}, batch_storage::strided};
constexpr host_argument_policy strided_v3{strided.problem, true, true, true, split_argument_encoding::version3};
constexpr host_argument_policy grouped_v3{grouped_strided.problem, true, true, false, split_argument_encoding::version3};
constexpr host_argument_policy grouped_no_device_args{
    grouped_strided.problem, true, false, false, split_argument_encoding::version3};
constexpr host_argument_policy custom_no_pointer_arrays{
    strided.problem, true, true, false, split_argument_encoding::version3};
constexpr host_argument_policy legacy_nonuniversal{strided.problem, false, false, false, split_argument_encoding::version2};
constexpr host_argument_policy strided_v2{strided.problem, true, false, true, split_argument_encoding::version2};

// The ABI decoder is also usable when constructing constant launch tables.
static_assert(decode_packed_split_fields(0xffff, split_argument_encoding::version3).count == 4095);
} // namespace

TEST_CASE("Host argument forms follow the selected GEMM route",
          "[isolated-unit][host-argument-policy]") {
    using enum argument_form_decision;
    SECTION("Each supported launch route uses its defined argument form") {
        const auto [route, form, problem, solution] =
            GENERATE(table<std::string_view, argument_form, argument_batching, host_argument_policy>({
                {"ordinary strided", argument_form::inline_arguments, strided, strided_v3},
                {"host-packed group", argument_form::grouped_packed, grouped_strided, grouped_v3},
                {"group with device arguments", argument_form::external, grouped_strided, grouped_v3},
                {"ordinary pointer array", argument_form::pointer_array, pointer_array, strided_v3},
                {"host-packed group without device support", argument_form::grouped_packed,
                 grouped_strided, grouped_no_device_args},
            }));
        CAPTURE(route);
        CHECK(validate_argument_form(form, problem, 1, solution) == permitted);
    }
    SECTION("An incompatible problem, form or solution reports the reason") {
        const auto [reason, form, problem, solution, expected] =
            GENERATE(table<std::string_view, argument_form, argument_batching, host_argument_policy,
                           argument_form_decision>({
                {"ordinary solution cannot run grouped GEMM", argument_form::external, grouped_strided,
                 strided_v3, grouped_mode_mismatch},
                {"external records require a grouped launch", argument_form::external, strided,
                 strided_v3, wrong_form_for_batching},
                {"device arguments require explicit solution support", argument_form::external, grouped_strided,
                 grouped_no_device_args, device_user_arguments_unsupported},
                {"inline arguments cannot address a grouped record", argument_form::inline_arguments, grouped_strided,
                 grouped_v3, wrong_form_for_batching},
                {"ordinary GEMM has no host-packed records", argument_form::grouped_packed, strided,
                 strided_v3, wrong_form_for_batching},
                {"pointer array transport cannot use inline arguments", argument_form::inline_arguments, pointer_array,
                 strided_v3, wrong_form_for_batching},
                {"pointer array storage does not override the legacy solution predicate", argument_form::pointer_array,
                 legacy_general_batch, strided_v3, strided_predicate_mismatch},
                {"custom solution cannot take pointer arrays", argument_form::pointer_array, pointer_array,
                 custom_no_pointer_arrays, pointer_array_unsupported},
                {"selected argument form needs the universal header", argument_form::inline_arguments, strided,
                 legacy_nonuniversal, universal_arguments_required},
            }));
        CAPTURE(reason);
        CHECK(validate_argument_form(form, problem, 1, solution) == expected);
    }
}

TEST_CASE("Host arguments enforce each resolved split count limit",
          "[isolated-unit][host-argument-policy]") {
    using enum argument_form_decision;
    const auto [solution, count, expected] =
        GENERATE(table<host_argument_policy, std::uint32_t, argument_form_decision>({
            {strided_v3, 0, split_count_out_of_range}, // An auto request must resolve before this call.
            {strided_v3, 1, permitted},
            {strided_v3, 32, permitted},
            {strided_v3, 4095, permitted},
            {strided_v3, 4096, split_count_out_of_range},
            {strided_v2, 0, split_count_out_of_range},
            {strided_v2, 1, permitted},
            {strided_v2, 4096, permitted}, // Bit 12 still belongs to the count in v2.
            {strided_v2, 16383, permitted},
            {strided_v2, 16384, split_count_out_of_range},
            {strided_v2, std::numeric_limits<std::uint32_t>::max(), split_count_out_of_range},
            {strided_v3, std::numeric_limits<std::uint32_t>::max(), split_count_out_of_range},
        }));
    CAPTURE(solution.split_encoding, count);
    CHECK(validate_argument_form(argument_form::inline_arguments, strided, count, solution) == expected);
}

TEST_CASE("Packed split fields decode the bits of each ABI version",
          "[isolated-unit][host-argument-policy]") {
    using enum split_argument_encoding;
    const auto [word, encoding, expected] =
        GENERATE(table<std::uint32_t, split_argument_encoding, packed_split_fields>({
            // count, round robin, coalesced, non-temporal A, non-temporal B
            {0x0000, version3, {0, false, false, false, false}},
            {0x0001, version3, {1, false, false, false, false}},
            {0x4005, version3, {5, true, false, false, false}},
            {0x8005, version3, {5, false, true, false, false}},
            {0x1005, version3, {5, false, false, true, false}},
            {0x2005, version3, {5, false, false, false, true}},
            {0xffff, version3, {4095, true, true, true, true}},
            {0x7005, version2, {0x3005, true, false, false, false}},
            {0xb005, version2, {0x3005, false, true, false, false}},
            {0xffff, version2, {16383, true, true, false, false}},
        }));
    CAPTURE(word, encoding);
    const auto actual = decode_packed_split_fields(word, encoding);
    CHECK(actual.count == expected.count);
    CHECK(actual.workgroup_round_robin == expected.workgroup_round_robin);
    CHECK(actual.coalesced == expected.coalesced);
    CHECK(actual.non_temporal_a == expected.non_temporal_a);
    CHECK(actual.non_temporal_b == expected.non_temporal_b);
}

TEST_CASE("Argument masks name the meaning of bits outside the route field",
          "[isolated-unit][host-argument-policy]") {
    const auto [layout, expected] = GENERATE(table<argument_type_bit_layout, std::string_view>({
        {argument_type_bit_layout::tdm_wave_id, "mask ArgType domain (bits 8+ = TDM wave id)"},
        {argument_type_bit_layout::internal_flags, "mask ArgType domain (bits 8+ are internal flags)"},
    }));
    CHECK(argument_type_mask_comment(layout) == expected);
}
