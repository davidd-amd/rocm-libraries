// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <string>

namespace tensilelite::codegen {

// Keys are relative artifact names and values contain the complete binary contents.
using artifact_set = std::map<std::string, std::string>;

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

}
