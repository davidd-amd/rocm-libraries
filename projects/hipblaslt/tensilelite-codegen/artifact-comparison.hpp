// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <iomanip>
#include <istream>
#include <locale>
#include <map>
#include <optional>
#include <sstream>
#include <string>

namespace tensilelite::codegen {

// Keys are relative artifact names and values contain the complete binary contents.
using artifact_set = std::map<std::string, std::string>;

// An empty artifact is a successful read. A stream error has no partial result.
inline std::optional<std::string> read_artifact_bytes(std::istream& file)
{
    std::string bytes;
    std::array<char, 4096> buffer;
    while(file.read(buffer.data(), buffer.size()))
        bytes.append(buffer.data(), buffer.size());
    if(file.bad() || !file.eof())
        return std::nullopt;
    bytes.append(buffer.data(), static_cast<std::size_t>(file.gcount()));
    return bytes;
}

enum class artifact_difference_kind { missing, added, changed };

struct artifact_difference {
    artifact_difference_kind kind;
    std::string name;
    std::size_t offset = 0;
    std::optional<unsigned char> expected_byte;
    std::optional<unsigned char> actual_byte;

    bool operator==(const artifact_difference&) const = default;
};

// Select the first name in lexical order, and the first byte within that file.
// An absent byte on one side of a changed artifact denotes end of file.
inline std::optional<artifact_difference>
first_artifact_difference(const artifact_set& expected, const artifact_set& actual)
{
    using kind = artifact_difference_kind;
    auto left = expected.begin();
    auto right = actual.begin();
    for(; left != expected.end() || right != actual.end(); ++left, ++right)
    {
        if(right == actual.end() || (left != expected.end() && left->first < right->first))
            return artifact_difference{kind::missing, left->first, 0, {}, {}};
        if(left == expected.end() || right->first < left->first)
            return artifact_difference{kind::added, right->first, 0, {}, {}};

        const auto& before = left->second;
        const auto& after = right->second;
        const auto [b, a] = std::mismatch(before.begin(), before.end(), after.begin(), after.end());
        if(b != before.end() || a != after.end())
        {
            const auto byte = [](auto it, auto end) -> std::optional<unsigned char> {
                if(it == end)
                    return {};
                return static_cast<unsigned char>(*it);
            };
            return artifact_difference{kind::changed,
                                      left->first,
                                      static_cast<std::size_t>(b - before.begin()),
                                      byte(b, before.end()),
                                      byte(a, after.end())};
        }
    }
    return std::nullopt;
}

inline std::string format_artifact_difference(const artifact_difference& diff)
{
    using kind = artifact_difference_kind;
    std::ostringstream text;
    text.imbue(std::locale::classic());
    const auto write_byte = [&](std::optional<unsigned char> byte) {
        if(byte)
            text << "0x" << std::hex << std::setfill('0') << std::setw(2) << unsigned(*byte)
                 << std::dec;
        else
            text << "EOF";
    };
    if(diff.kind == kind::missing)
        text << "missing artifact " << std::quoted(diff.name);
    else if(diff.kind == kind::added)
        text << "added artifact " << std::quoted(diff.name);
    else
    {
        text << "changed artifact " << std::quoted(diff.name) << " at byte " << diff.offset
             << ": expected ";
        write_byte(diff.expected_byte);
        text << ", actual ";
        write_byte(diff.actual_byte);
    }
    text << '\n';
    return text.str();
}

}
