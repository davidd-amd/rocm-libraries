// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-launch-fields.hpp"
#include "host-argument-policy.hpp"
#include "pinned-host-record.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using HostRecord = pinned_host::DeviceUserArguments<float>;

static_assert(sizeof(HostRecord) == 196);
static_assert(alignof(HostRecord) == 1);
static_assert(offsetof(HostRecord, a) == 32);
static_assert(sizeof(void*) == 8);

void require(bool condition, const std::string& detail) {
    if(!condition)
        throw std::runtime_error(detail);
}

void require_line(std::ifstream& reference, std::string_view key, std::string_view expected) {
    std::string line;
    require(static_cast<bool>(std::getline(reference, line)), "missing K0 metadata " + std::string(key));
    const auto start = line.find_first_not_of(' ');
    const auto end = start == std::string::npos ? std::string::npos : line.find(':', start);
    require(end != std::string::npos && line.substr(start, end - start) == key,
            "unexpected K0 metadata line: " + line);
    const auto value = line.find_first_not_of(' ', end + 1);
    require(value != std::string::npos && (expected.empty() || line.substr(value) == expected),
            "expected " + std::string(expected) + " in K0 metadata line: " + line);
}

void check_launch_metadata(const char* path) {
    std::ifstream reference(path);
    require(static_cast<bool>(reference), std::string("cannot read K0 assembly: ") + path);

    std::string line;
    while(std::getline(reference, line) && line != "    .args:") {}
    require(line == "    .args:", "missing K0 .args metadata");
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
    require(branch != std::string_view::npos, "missing K0 external record branch");
    const auto end = assembly.find("\nlabel_LoadExternalStructEnd:\n", branch);
    require(end != std::string_view::npos, "missing end of K0 external record branch");
    const auto body = assembly.substr(branch, end - branch);
    constexpr std::string_view stride_prefix = "\ns_mul_i32 s49, s49, ";
    constexpr std::string_view pointer_load =
        "\ns_load_dwordx2 s[sgprAddressA:sgprAddressA+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x20\n";
    const auto stride_line = body.find(stride_prefix);
    require(stride_line != std::string_view::npos, "missing K0 external stride instruction");

    const auto immediate = stride_line + stride_prefix.size();
    const auto newline = body.find('\n', immediate);
    require(newline != std::string_view::npos, "missing end of K0 external stride instruction");
    const auto digits = body.substr(immediate, newline - immediate);
    require(digits == "228", "expected K0 synthetic record stride 228");
    const auto stride = std::stoul(std::string(digits));
    require(body.find(pointer_load) != std::string_view::npos, "expected K0 external A at offset 32");

    constexpr std::uint64_t first_a = 0x123456789abcdef0;
    constexpr std::uint64_t second_a = 0x23456789abcdef01;
    std::array<unsigned char, 456> records{};
    std::memcpy(records.data() + 32, &first_a, sizeof(first_a));
    std::memcpy(records.data() + 260, &second_a, sizeof(second_a));

    std::uint64_t loaded = 0;
    std::memcpy(&loaded, records.data() + 32, sizeof(loaded));
    require(loaded == first_a, "K0 synthetic record 0 A pointer at byte 32");
    std::memcpy(&loaded, records.data() + stride + 32, sizeof(loaded));
    require(loaded == second_a, "K0 synthetic record 1 A pointer at byte 260");
    std::memcpy(&loaded, records.data() + sizeof(HostRecord) + 32, sizeof(loaded));
    require(loaded != second_a, "host record stride unexpectedly indexes the second K0 record");
}

void check_grouped_host_records() {
    int first_matrix = 0;
    int second_matrix = 0;
    std::array<HostRecord, 2> records{};
    records[0].a = &first_matrix;
    records[1].a = &second_matrix;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&records);
    require(reinterpret_cast<const unsigned char*>(&records[1]) == bytes + 196,
            "expected grouped host record 1 at byte 196");
    void* loaded = nullptr;
    std::memcpy(&loaded, bytes + 32, sizeof(loaded));
    require(loaded == &first_matrix, "grouped host record 0 A pointer at byte 32");
    std::memcpy(&loaded, bytes + 228, sizeof(loaded));
    require(loaded == &second_matrix, "grouped host record 1 A pointer at byte 228");
}

void check_k0_policy(std::string_view assembly) {
    using tensilelite::codegen::ArgumentBatching;
    using tensilelite::codegen::ArgumentForm;
    using tensilelite::codegen::ArgumentFormDecision;
    using tensilelite::codegen::BatchStorage;
    using tensilelite::codegen::HostArgumentPolicy;
    using tensilelite::codegen::SplitEncoding;
    using tensilelite::codegen::validate_argument_form;

    require(assembly.find("s_and_b32 s16, s[sgprGSU], 0xfff ") != std::string_view::npos,
            "K0 assembly must isolate the 12-bit split count");
    require(assembly.find("s_and_b32 s16, s[sgprGSU], 0x4000 ") != std::string_view::npos,
            "K0 assembly must test round-robin at bit 14");
    require(assembly.find("s_and_b32 s16, s[sgprGSU], 0x8000 ") != std::string_view::npos,
            "K0 assembly must test coalescing at bit 15");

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

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: external-record-fixture K0/kernel.s");
        check_launch_metadata(argv[1]);
        std::ifstream reference(argv[1]);
        const std::string assembly{std::istreambuf_iterator<char>(reference), {}};
        check_k0_policy(assembly);
        check_synthetic_k0_records(assembly);
        check_grouped_host_records();
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
