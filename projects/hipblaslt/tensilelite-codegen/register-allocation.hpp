// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "resources.hpp"

#include <optional>
#include <span>

namespace tensilelite::codegen {

enum class RegisterBank { sgpr, vgpr, agpr };

struct LiveInterval {
    unsigned first_write;
    unsigned last_read;
};

struct RegisterRole {
    std::string_view name;
    RegisterBank bank;
    unsigned width;
    unsigned alignment;
    LiveInterval live;
    std::optional<unsigned> fixed_first;
};

struct RegisterLimits {
    unsigned sgpr;
    unsigned vgpr;
    unsigned agpr;

    constexpr unsigned count(RegisterBank bank) const {
        switch (bank) {
        case RegisterBank::sgpr: return sgpr;
        case RegisterBank::vgpr: return vgpr;
        case RegisterBank::agpr: return agpr;
        }
        throw std::invalid_argument("unknown register bank");
    }
};

struct AccumulatorRange { unsigned first, width; };

struct ReservedRange {
    RegisterBank bank;
    unsigned first;
    unsigned width;
    LiveInterval live;
};

struct RelativeAlias { std::string_view role, base_role; unsigned offset; };
struct JoinBinding { std::string_view incoming_role, joined_role; };

struct AllocationConstraints {
    std::span<const ReservedRange> reserved;
    std::span<const RelativeAlias> aliases;
    std::span<const JoinBinding> joins;
};

constexpr void validate_register_request(const RegisterRole& role, RegisterLimits limits) {
    const auto count=limits.count(role.bank);
    if (role.name.empty() || role.width==0 || role.width>count ||
        role.alignment==0 || (role.alignment & (role.alignment-1)) ||
        role.live.first_write>role.live.last_read)
        throw std::invalid_argument("invalid register role: "+std::string(role.name));
    if (role.fixed_first && (*role.fixed_first>count-role.width || *role.fixed_first%role.alignment))
        throw std::invalid_argument("misaligned or out-of-bounds pin: "+std::string(role.name));
    if (role.bank!=RegisterBank::agpr && role.fixed_first) {
        const auto bank=role.bank==RegisterBank::sgpr?Bank::Scalar:Bank::Vector;
        Reg{bank,*role.fixed_first,role.width}.validate();
    }
}

class RegisterAllocation {
public:
    Reg reg(std::string_view name) const;
    Reg reg(std::size_t role_index) const;
    AccumulatorRange accumulator(std::string_view name) const;
    AccumulatorRange accumulator(std::size_t role_index) const;
    ResourceUsage usage() const;

private:
    struct Assignment {
        std::string name;
        RegisterBank bank;
        unsigned first, width;
    };

    const Assignment& assignment(std::string_view name) const;
    std::vector<Assignment> assignments_;

    friend RegisterAllocation allocate_registers(
        std::span<const RegisterRole>, RegisterLimits, const AllocationConstraints&);
};

RegisterAllocation allocate_registers(
    std::span<const RegisterRole> roles, RegisterLimits limits,
    const AllocationConstraints& constraints = {});

}
