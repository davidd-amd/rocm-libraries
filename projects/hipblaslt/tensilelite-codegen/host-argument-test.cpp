// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "host-argument-policy.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {
using tensilelite::codegen::argument_batching;
using tensilelite::codegen::argument_form;
using tensilelite::codegen::argument_form_decision;
using tensilelite::codegen::batch_storage;
using tensilelite::codegen::host_argument_policy;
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

}

TEST_CASE("Host argument forms follow the selected GEMM route") {
    // ArgType 0 for non-grouped strided GEMM.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, strided, 1, strided_v3)
                  == argument_form_decision::permitted);
    // ArgType 1 for host-packed grouped GEMM.
    STATIC_REQUIRE(validate_argument_form(argument_form::grouped_packed, grouped_strided, 1, grouped_v3)
                  == argument_form_decision::permitted);
    // ArgType 2 for grouped GEMM with device arguments.
    STATIC_REQUIRE(validate_argument_form(argument_form::external, grouped_strided, 1, grouped_v3)
                  == argument_form_decision::permitted);
    // ArgType 3 for non-grouped pointer-array GEMM.
    STATIC_REQUIRE(validate_argument_form(argument_form::pointer_array, pointer_array, 1, strided_v3)
                  == argument_form_decision::permitted);
    // Non-grouped solution excludes grouped launch.
    STATIC_REQUIRE(validate_argument_form(argument_form::external, grouped_strided, 1, strided_v3)
                  == argument_form_decision::grouped_mode_mismatch);
    // Device user arguments require grouped launch.
    STATIC_REQUIRE(validate_argument_form(argument_form::external, strided, 1, strided_v3)
                  == argument_form_decision::wrong_form_for_batching);
    // Solution must support device user arguments.
    STATIC_REQUIRE(validate_argument_form(argument_form::external, grouped_strided, 1, grouped_no_device_args)
                  == argument_form_decision::device_user_arguments_unsupported);
    // Host-packed group does not require device user arguments.
    STATIC_REQUIRE(validate_argument_form(argument_form::grouped_packed, grouped_strided, 1, grouped_no_device_args)
                  == argument_form_decision::permitted);
    // Grouped launch requires one of the grouped forms.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, grouped_strided, 1, grouped_v3)
                  == argument_form_decision::wrong_form_for_batching);
    // Non-grouped launch has no host-packed records.
    STATIC_REQUIRE(validate_argument_form(argument_form::grouped_packed, strided, 1, strided_v3)
                  == argument_form_decision::wrong_form_for_batching);
    // Pointer-array launch encodes ArgType 3.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, pointer_array, 1, strided_v3)
                  == argument_form_decision::wrong_form_for_batching);
    // Legacy selector predicate is separate from batch storage.
    STATIC_REQUIRE(validate_argument_form(argument_form::pointer_array, legacy_general_batch, 1, strided_v3)
                  == argument_form_decision::strided_predicate_mismatch);
    // Handwritten custom kernel cannot take pointer arrays.
    STATIC_REQUIRE(validate_argument_form(argument_form::pointer_array, pointer_array, 1, custom_no_pointer_arrays)
                  == argument_form_decision::pointer_array_unsupported);
    // ArgType requires a universal header.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, strided, 1, legacy_nonuniversal)
                  == argument_form_decision::universal_arguments_required);
}

TEST_CASE("Host arguments enforce each split count encoding limit") {
    // Supply the resolved split count instead of auto.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, strided, 0, strided_v3)
                  == argument_form_decision::split_count_out_of_range);
    // v3 largest count.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, strided, 4095, strided_v3)
                  == argument_form_decision::permitted);
    // v3 bit 12 is not part of the count.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, strided, 4096, strided_v3)
                  == argument_form_decision::split_count_out_of_range);
    // v2 largest count.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, strided, 16383, strided_v2)
                  == argument_form_decision::permitted);
    // v2 bit 14 is not part of the count.
    STATIC_REQUIRE(validate_argument_form(argument_form::inline_arguments, strided, 16384, strided_v2)
                  == argument_form_decision::split_count_out_of_range);
}

TEST_CASE("Packed split fields decode the bits of each ABI version") {
    constexpr auto v3_rr = decode_packed_split_fields(0x4005, split_argument_encoding::version3);
    STATIC_REQUIRE((v3_rr.count == 5 && v3_rr.workgroup_round_robin && !v3_rr.coalesced));
    constexpr auto v3_coalesced = decode_packed_split_fields(0x8005, split_argument_encoding::version3);
    STATIC_REQUIRE((v3_coalesced.count == 5 && !v3_coalesced.workgroup_round_robin && v3_coalesced.coalesced));
    constexpr auto v3_nta = decode_packed_split_fields(0x1005, split_argument_encoding::version3);
    STATIC_REQUIRE((v3_nta.count == 5 && v3_nta.non_temporal_a && !v3_nta.non_temporal_b));
    constexpr auto v3_ntb = decode_packed_split_fields(0x2005, split_argument_encoding::version3);
    STATIC_REQUIRE((v3_ntb.count == 5 && !v3_ntb.non_temporal_a && v3_ntb.non_temporal_b));
    constexpr auto v2_rr = decode_packed_split_fields(0x7005, split_argument_encoding::version2);
    STATIC_REQUIRE((v2_rr.count == 0x3005 && v2_rr.workgroup_round_robin && !v2_rr.coalesced));
    STATIC_REQUIRE((!v2_rr.non_temporal_a && !v2_rr.non_temporal_b));
    constexpr auto v2_coalesced = decode_packed_split_fields(0xb005, split_argument_encoding::version2);
    STATIC_REQUIRE((v2_coalesced.count == 0x3005 && !v2_coalesced.workgroup_round_robin && v2_coalesced.coalesced));
}
