// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "artifact-comparison.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sstream>

namespace {

namespace codegen = tensilelite::codegen;

} // namespace

TEST_CASE("Artifact comparator reports the first changed byte or file", "[isolated-unit]")
{
    using kind = codegen::artifact_difference_kind;
    using difference = codegen::artifact_difference;
    const codegen::artifact_set expected{{"first.s", ""}, {"nested/probe.o", {"\0\xff", 2}}};
    auto candidate = expected;
    SECTION("Identical sets match even with empty files and binary bytes")
    {
        CHECK_FALSE(codegen::first_artifact_difference(expected, candidate));
        CHECK_FALSE(codegen::first_artifact_difference({}, {}));
    }
    SECTION("The report stops at the first differing byte of the first changed file")
    {
        candidate.at("nested/probe.o")[1] = '\x7f';
        candidate.emplace("z.s", "later difference");
        CHECK(codegen::first_artifact_difference(expected, candidate)
              == difference{kind::changed, "nested/probe.o", 1, 0xff, 0x7f});
    }
    SECTION("The first byte beyond either file boundary is reported as EOF")
    {
        candidate.at("nested/probe.o").resize(1);
        CHECK(codegen::first_artifact_difference(expected, candidate)
              == difference{kind::changed, "nested/probe.o", 1, 0xff, {}});
        CHECK(codegen::first_artifact_difference(candidate, expected)
              == difference{kind::changed, "nested/probe.o", 1, {}, 0xff});
    }
    SECTION("File membership matters even when the missing or added file is empty")
    {
        candidate.erase("first.s");
        CHECK(codegen::first_artifact_difference(expected, candidate)
              == difference{kind::missing, "first.s", 0, {}, {}});
        CHECK(codegen::first_artifact_difference(candidate, expected)
              == difference{kind::added, "first.s", 0, {}, {}});
    }
    SECTION("Renaming an artifact reports the first name that no longer matches")
    {
        candidate.erase("first.s");
        candidate.emplace("renamed.s", "");
        CHECK(codegen::first_artifact_difference(expected, candidate)
              == difference{kind::missing, "first.s", 0, {}, {}});
    }
}
TEST_CASE("Artifact comparison diagnostics name the file and distinguish EOF from a binary byte",
          "[isolated-unit][artifact-difference]")
{
    using kind = codegen::artifact_difference_kind;
    const auto [difference, expected] = GENERATE(table<codegen::artifact_difference, std::string_view>({
        {{kind::missing, "nested/gone.o", 0, {}, {}}, "missing artifact \"nested/gone.o\"\n"},
        {{kind::added, "quoted\"name", 0, {}, {}}, "added artifact \"quoted\\\"name\"\n"},
        {{kind::changed, "kernel.o", 4096, 0, 255},
            "changed artifact \"kernel.o\" at byte 4096: expected 0x00, actual 0xff\n"},
        {{kind::changed, "kernel.o", 0, {}, 1},
            "changed artifact \"kernel.o\" at byte 0: expected EOF, actual 0x01\n"},
        {{kind::changed, "kernel.o", 17, 255, {}},
            "changed artifact \"kernel.o\" at byte 17: expected 0xff, actual EOF\n"},
    }));
    CAPTURE(difference.name, difference.offset);
    REQUIRE(codegen::format_artifact_difference(difference) == expected);
}

TEST_CASE("Artifact reader preserves binary contents around its buffer boundary",
          "[isolated-unit][artifact-read]")
{
    SECTION("A short, exact-size or multi-buffer read returns every byte and no padding")
    {
        const auto size = GENERATE(0u, 1u, 4095u, 4096u, 4097u, 8192u);
        CAPTURE(size);
        std::string input(size, 'A');
        if(!input.empty())
        {
            input.front() = '\0';
            if(size > 1)
                input.back() = '\xff';
        }
        std::istringstream file(input);
        const auto actual = codegen::read_artifact_bytes(file);
        REQUIRE(actual);
        CHECK(*actual == input);
    }
    SECTION("A failed stream cannot be mistaken for a successfully read empty file")
    {
        const auto error = GENERATE(std::ios::badbit, std::ios::failbit);
        std::istringstream file("unread bytes");
        file.setstate(error);
        CHECK_FALSE(codegen::read_artifact_bytes(file));
    }
}
