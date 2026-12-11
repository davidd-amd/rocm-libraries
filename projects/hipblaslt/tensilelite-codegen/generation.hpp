// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "resources.hpp"

namespace tensilelite::kernel {

enum class target { gfx950 };

struct request {
    target processor;
    unsigned solution_index;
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

enum class error_code { unsupported_target, unsupported_solution, generation_failed };
struct diagnostic { error_code code; std::string message; };
template<class T> using result=std::variant<T,diagnostic>;

result<generated> generate(const request& selection);

}
