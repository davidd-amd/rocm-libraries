// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "host-argument-policy.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {
using tensilelite::codegen::ArgumentBatching;
using tensilelite::codegen::ArgumentForm;
using tensilelite::codegen::ArgumentFormDecision;
using tensilelite::codegen::BatchStorage;
using tensilelite::codegen::HostArgumentPolicy;
using tensilelite::codegen::SplitEncoding;
using tensilelite::codegen::decode_packed_split_fields;
using tensilelite::codegen::validate_argument_form;

constexpr ArgumentBatching strided{{false, true}, BatchStorage::Strided};
constexpr ArgumentBatching pointer_array{{false, true}, BatchStorage::PointerArray};
constexpr ArgumentBatching legacy_general_batch{{false, false}, BatchStorage::PointerArray};
constexpr ArgumentBatching grouped_strided{{true, true}, BatchStorage::Strided};
constexpr HostArgumentPolicy strided_v3{strided.problem, true, true, true, SplitEncoding::Version3};
constexpr HostArgumentPolicy grouped_v3{grouped_strided.problem, true, true, false, SplitEncoding::Version3};
constexpr HostArgumentPolicy grouped_no_device_args{
    grouped_strided.problem, true, false, false, SplitEncoding::Version3};
constexpr HostArgumentPolicy custom_no_pointer_arrays{
    strided.problem, true, true, false, SplitEncoding::Version3};
constexpr HostArgumentPolicy legacy_nonuniversal{strided.problem, false, false, false, SplitEncoding::Version2};
constexpr HostArgumentPolicy strided_v2{strided.problem, true, false, true, SplitEncoding::Version2};

}

TEST_CASE("Host argument forms follow the selected GEMM route") {
    // ArgType 0 for non-grouped strided GEMM.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, strided, 1, strided_v3)
                  == ArgumentFormDecision::Permitted);
    // ArgType 1 for host-packed grouped GEMM.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::GroupedPacked, grouped_strided, 1, grouped_v3)
                  == ArgumentFormDecision::Permitted);
    // ArgType 2 for grouped GEMM with device arguments.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::External, grouped_strided, 1, grouped_v3)
                  == ArgumentFormDecision::Permitted);
    // ArgType 3 for non-grouped pointer-array GEMM.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::PointerArray, pointer_array, 1, strided_v3)
                  == ArgumentFormDecision::Permitted);
    // Non-grouped solution excludes grouped launch.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::External, grouped_strided, 1, strided_v3)
                  == ArgumentFormDecision::GroupedModeMismatch);
    // Device user arguments require grouped launch.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::External, strided, 1, strided_v3)
                  == ArgumentFormDecision::WrongFormForBatching);
    // Solution must support device user arguments.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::External, grouped_strided, 1, grouped_no_device_args)
                  == ArgumentFormDecision::DeviceUserArgumentsUnsupported);
    // Host-packed group does not require device user arguments.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::GroupedPacked, grouped_strided, 1, grouped_no_device_args)
                  == ArgumentFormDecision::Permitted);
    // Grouped launch requires one of the grouped forms.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, grouped_strided, 1, grouped_v3)
                  == ArgumentFormDecision::WrongFormForBatching);
    // Non-grouped launch has no host-packed records.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::GroupedPacked, strided, 1, strided_v3)
                  == ArgumentFormDecision::WrongFormForBatching);
    // Pointer-array launch encodes ArgType 3.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, pointer_array, 1, strided_v3)
                  == ArgumentFormDecision::WrongFormForBatching);
    // Legacy selector predicate is separate from batch storage.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::PointerArray, legacy_general_batch, 1, strided_v3)
                  == ArgumentFormDecision::StridedPredicateMismatch);
    // Handwritten custom kernel cannot take pointer arrays.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::PointerArray, pointer_array, 1, custom_no_pointer_arrays)
                  == ArgumentFormDecision::PointerArrayUnsupported);
    // ArgType requires a universal header.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, strided, 1, legacy_nonuniversal)
                  == ArgumentFormDecision::UniversalArgumentsRequired);
}

TEST_CASE("Host arguments enforce each split count encoding limit") {
    // Supply the resolved split count instead of auto.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, strided, 0, strided_v3)
                  == ArgumentFormDecision::SplitCountOutOfRange);
    // v3 largest count.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, strided, 4095, strided_v3)
                  == ArgumentFormDecision::Permitted);
    // v3 bit 12 is not part of the count.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, strided, 4096, strided_v3)
                  == ArgumentFormDecision::SplitCountOutOfRange);
    // v2 largest count.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, strided, 16383, strided_v2)
                  == ArgumentFormDecision::Permitted);
    // v2 bit 14 is not part of the count.
    STATIC_REQUIRE(validate_argument_form(ArgumentForm::Inline, strided, 16384, strided_v2)
                  == ArgumentFormDecision::SplitCountOutOfRange);
}

TEST_CASE("Packed split fields decode the bits of each ABI version") {
    constexpr auto v3_rr = decode_packed_split_fields(0x4005, SplitEncoding::Version3);
    STATIC_REQUIRE((v3_rr.count == 5 && v3_rr.workgroup_round_robin && !v3_rr.coalesced));
    constexpr auto v3_coalesced = decode_packed_split_fields(0x8005, SplitEncoding::Version3);
    STATIC_REQUIRE((v3_coalesced.count == 5 && !v3_coalesced.workgroup_round_robin && v3_coalesced.coalesced));
    constexpr auto v3_nta = decode_packed_split_fields(0x1005, SplitEncoding::Version3);
    STATIC_REQUIRE((v3_nta.count == 5 && v3_nta.non_temporal_a && !v3_nta.non_temporal_b));
    constexpr auto v3_ntb = decode_packed_split_fields(0x2005, SplitEncoding::Version3);
    STATIC_REQUIRE((v3_ntb.count == 5 && !v3_ntb.non_temporal_a && v3_ntb.non_temporal_b));
    constexpr auto v2_rr = decode_packed_split_fields(0x7005, SplitEncoding::Version2);
    STATIC_REQUIRE((v2_rr.count == 0x3005 && v2_rr.workgroup_round_robin && !v2_rr.coalesced));
    STATIC_REQUIRE((!v2_rr.non_temporal_a && !v2_rr.non_temporal_b));
    constexpr auto v2_coalesced = decode_packed_split_fields(0xb005, SplitEncoding::Version2);
    STATIC_REQUIRE((v2_coalesced.count == 0x3005 && !v2_coalesced.workgroup_round_robin && v2_coalesced.coalesced));
}
