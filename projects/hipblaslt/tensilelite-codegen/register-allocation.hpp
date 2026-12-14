// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "resources.hpp"

#include <optional>
#include <span>

namespace tensilelite::codegen {

enum class register_bank { sgpr, vgpr, agpr };

struct live_interval {
    unsigned first_write;
    unsigned last_read;
};

struct register_role {
    std::string_view name;
    register_bank bank;
    unsigned width;
    unsigned alignment;
    live_interval live;
    std::optional<unsigned> fixed_first;
};

struct register_limits {
    unsigned sgpr;
    unsigned vgpr;
    unsigned agpr;

    constexpr unsigned count(register_bank bank) const {
        switch (bank) {
        case register_bank::sgpr: return sgpr;
        case register_bank::vgpr: return vgpr;
        case register_bank::agpr: return agpr;
        }
        throw std::invalid_argument("unknown register bank");
    }
};

struct accumulator_range { unsigned first, width; };

struct reserved_range {
    register_bank bank;
    unsigned first;
    unsigned width;
    live_interval live;
};

struct relative_alias { std::string_view role, base_role; unsigned offset; };
struct join_binding { std::string_view incoming_role, joined_role; };

struct allocation_constraints {
    std::span<const reserved_range> reserved;
    std::span<const relative_alias> aliases;
    std::span<const join_binding> joins;
};

constexpr void validate_register_request(const register_role& role, register_limits limits) {
    const auto count=limits.count(role.bank);
    if (role.name.empty() || role.width==0 || role.width>count ||
        role.alignment==0 || (role.alignment & (role.alignment-1)) ||
        role.live.first_write>role.live.last_read)
        throw std::invalid_argument("invalid register role: "+std::string(role.name));
    if (role.fixed_first && (*role.fixed_first>count-role.width || *role.fixed_first%role.alignment))
        throw std::invalid_argument("misaligned or out-of-bounds pin: "+std::string(role.name));
    if (role.bank!=register_bank::agpr && role.fixed_first) {
        const auto bank=role.bank==register_bank::sgpr?operand_bank::scalar:operand_bank::vector;
        register_operand{.bank=bank, .first=*role.fixed_first, .width=role.width}.validate();
    }
}

class register_allocation {
public:
    register_operand reg(std::string_view name) const;
    register_operand reg(std::size_t role_index) const;
    accumulator_range accumulator(std::string_view name) const;
    accumulator_range accumulator(std::size_t role_index) const;
    resource_usage usage() const;

private:
    struct register_assignment {
        std::string name;
        register_bank bank;
        unsigned first, width;
    };

    const register_assignment& assignment(std::string_view name) const;
    std::vector<register_assignment> assignments_;

    friend register_allocation allocate_registers(
        std::span<const register_role>, register_limits, const allocation_constraints&);
};

register_allocation allocate_registers(
    std::span<const register_role> roles, register_limits limits,
    const allocation_constraints& constraints = {});

}
