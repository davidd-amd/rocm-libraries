// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "host-argument-policy.hpp"
#include "pinned-host-record.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace {
using HostRecord = pinned_host::DeviceUserArguments<float>;

static_assert(sizeof(HostRecord) == 196);
static_assert(alignof(HostRecord) == 1);
static_assert(offsetof(HostRecord, a) == 32);
static_assert(sizeof(void*) == 8);

void require_line(std::ifstream& reference, std::string_view key, std::string_view expected) {
    std::string line;
    CAPTURE(key, expected);
    REQUIRE(std::getline(reference, line));
    CAPTURE(line);
    const auto start = line.find_first_not_of(' ');
    const auto end = start == std::string::npos ? std::string::npos : line.find(':', start);
    REQUIRE(end != std::string::npos);
    REQUIRE(line.substr(start, end - start) == key);
    const auto value = line.find_first_not_of(' ', end + 1);
    REQUIRE(value != std::string::npos);
    if(!expected.empty())
        REQUIRE(line.substr(value) == expected);
}

void check_launch_metadata(const char* path) {
    std::ifstream reference(path);
    CAPTURE(path);
    REQUIRE(reference.is_open());

    std::string line;
    while(std::getline(reference, line) && line != "    .args:") {}
    REQUIRE(line == "    .args:");
    for(const auto& slot : tensilelite::app::k0_launch_argument_layout.slots) {
        require_line(reference, "- .name", slot.argument.name);
        require_line(reference, ".size", std::to_string(tensilelite::codegen::bytes(slot.argument.type)));
        require_line(reference, ".offset", std::to_string(slot.offset));
        while(reference.peek() == ' ') {
            const auto position = reference.tellg();
            std::getline(reference, line);
            if(line.find_first_not_of(' ') != 8) {
                reference.seekg(position);
                break;
            }
        }
    }
    require_line(reference, ".group_segment_fixed_size", {});
    require_line(reference, ".kernarg_segment_align", "8");
    require_line(reference, ".kernarg_segment_size",
                 std::to_string(tensilelite::app::k0_launch_argument_layout.segment_bytes));
}

void check_synthetic_k0_records(std::string_view assembly) {
    const auto branch = assembly.find("\nlabel_LoadExternalStruct:\n");
    REQUIRE(branch != std::string_view::npos);
    const auto end = assembly.find("\nlabel_LoadExternalStructEnd:\n", branch);
    REQUIRE(end != std::string_view::npos);
    const auto body = assembly.substr(branch, end - branch);
    constexpr std::string_view stride_prefix = "\ns_mul_i32 s49, s49, ";
    constexpr std::string_view pointer_load =
        "\ns_load_dwordx2 s[sgprAddressA:sgprAddressA+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x20\n";
    const auto stride_line = body.find(stride_prefix);
    REQUIRE(stride_line != std::string_view::npos);

    const auto immediate = stride_line + stride_prefix.size();
    const auto newline = body.find('\n', immediate);
    REQUIRE(newline != std::string_view::npos);
    const auto digits = body.substr(immediate, newline - immediate);
    REQUIRE(digits == "228");
    const auto stride = std::stoul(std::string(digits));
    REQUIRE(body.find(pointer_load) != std::string_view::npos);

    constexpr std::uint64_t first_a = 0x123456789abcdef0;
    constexpr std::uint64_t second_a = 0x23456789abcdef01;
    std::array<unsigned char, 456> records{};
    std::memcpy(records.data() + 32, &first_a, sizeof(first_a));
    std::memcpy(records.data() + 260, &second_a, sizeof(second_a));

    std::uint64_t loaded = 0;
    std::memcpy(&loaded, records.data() + 32, sizeof(loaded));
    REQUIRE(loaded == first_a);
    std::memcpy(&loaded, records.data() + stride + 32, sizeof(loaded));
    REQUIRE(loaded == second_a);
    std::memcpy(&loaded, records.data() + sizeof(HostRecord) + 32, sizeof(loaded));
    REQUIRE(loaded != second_a);
}

void check_grouped_host_records() {
    int first_matrix = 0;
    int second_matrix = 0;
    std::array<HostRecord, 2> records{};
    records[0].a = &first_matrix;
    records[1].a = &second_matrix;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&records);
    REQUIRE(reinterpret_cast<const unsigned char*>(&records[1]) == bytes + 196);
    void* loaded = nullptr;
    std::memcpy(&loaded, bytes + 32, sizeof(loaded));
    REQUIRE(loaded == &first_matrix);
    std::memcpy(&loaded, bytes + 228, sizeof(loaded));
    REQUIRE(loaded == &second_matrix);
}

void check_k0_policy(std::string_view assembly) {
    using tensilelite::codegen::ArgumentBatching;
    using tensilelite::codegen::ArgumentForm;
    using tensilelite::codegen::ArgumentFormDecision;
    using tensilelite::codegen::BatchStorage;
    using tensilelite::codegen::HostArgumentPolicy;
    using tensilelite::codegen::SplitEncoding;
    using tensilelite::codegen::validate_argument_form;

    REQUIRE(assembly.find("s_and_b32 s16, s[sgprGSU], 0xfff ") != std::string_view::npos);
    REQUIRE(assembly.find("s_and_b32 s16, s[sgprGSU], 0x4000 ") != std::string_view::npos);
    REQUIRE(assembly.find("s_and_b32 s16, s[sgprGSU], 0x8000 ") != std::string_view::npos);

    // The host uses the strided selection predicate for both storage modes.
    constexpr ArgumentBatching capture_batching{{false, true}, BatchStorage::Strided};
    constexpr ArgumentBatching pointer_array{{false, true}, BatchStorage::PointerArray};
    constexpr HostArgumentPolicy captured_solution{
        capture_batching.problem, true, true, true, SplitEncoding::Version3};
    static_assert(validate_argument_form(ArgumentForm::Inline, capture_batching, 1, captured_solution)
                  == ArgumentFormDecision::Permitted);
    static_assert(validate_argument_form(ArgumentForm::PointerArray, pointer_array, 1, captured_solution)
                  == ArgumentFormDecision::Permitted);
    static_assert(validate_argument_form(ArgumentForm::External, {{true, true}, BatchStorage::Strided},
                                         1, captured_solution)
                  == ArgumentFormDecision::GroupedModeMismatch);
}
}

TEST_CASE("K0 launch metadata matches the saved argument layout", "[k0][reference]") {
    check_launch_metadata(TL_K0_REFERENCE_ASSEMBLY_PATH);
}

TEST_CASE("K0 assembly uses the captured argument and split encodings", "[k0][reference]") {
    CAPTURE(TL_K0_REFERENCE_ASSEMBLY_PATH);
    std::ifstream reference(TL_K0_REFERENCE_ASSEMBLY_PATH);
    REQUIRE(reference.is_open());
    const std::string assembly{std::istreambuf_iterator<char>(reference), {}};
    check_k0_policy(assembly);
    check_synthetic_k0_records(assembly);
}

TEST_CASE("Grouped host records use the 196 byte stride", "[k0][reference]") {
    check_grouped_host_records();
}
