// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "resources.hpp"

#include <optional>

namespace tensilelite::kernel {

enum class target { gfx950 };

struct configuration {
    std::array<unsigned,2> macro_tile;
    unsigned depth_u;
    std::array<unsigned,3> workgroup,mfma;
    unsigned max_workgroup_size;
    codegen::layout_view launch_layout;
};

struct request {
    target processor;
    unsigned solution_index;
    std::optional<configuration> options = std::nullopt;
};

inline constexpr request k0_request{target::gfx950,0};

struct argument_layout {
    std::vector<codegen::Slot> slots;
    unsigned payload_bytes,segment_bytes,segment_alignment;
};

struct info {
    std::string symbol;
    argument_layout arguments;
    codegen::ResourceUsage registers;
    unsigned group_segment_bytes,private_segment_bytes,max_workgroup_size;
};

struct source_unit { std::string name,text; };
struct generated { kernel::info info; source_unit source; };

enum class error_code { unsupported_target, unsupported_solution, invalid_configuration, generation_failed };
struct diagnostic { error_code code; std::string message; };
template<class T> using result=std::variant<T,diagnostic>;

result<generated> generate(const request& selection);

}
