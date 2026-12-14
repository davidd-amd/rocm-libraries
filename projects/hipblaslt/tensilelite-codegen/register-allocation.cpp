// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "register-allocation.hpp"

namespace tensilelite::codegen {
namespace {

bool overlaps(live_interval left, live_interval right) {
    return left.first_write<=right.last_read && right.first_write<=left.last_read;
}

bool overlaps(unsigned first, unsigned width, unsigned other, unsigned other_width) {
    return first<other+other_width && other<first+width;
}

constexpr std::string_view bank_name(register_bank bank) {
    switch (bank) {
    case register_bank::sgpr: return "s";
    case register_bank::vgpr: return "v";
    case register_bank::agpr: return "acc";
    }
    throw std::invalid_argument("unknown register bank");
}

std::string conflict_message(const register_role& role, unsigned first,
                             std::string_view conflicting_name, unsigned conflicting_first,
                             unsigned conflicting_width, live_interval conflicting_live) {
    const auto begin=std::max(first, conflicting_first);
    const auto end=std::min(first+role.width, conflicting_first+conflicting_width)-1;
    auto range=std::string(bank_name(role.bank))+std::to_string(begin);
    if (end!=begin) range+=":"+std::to_string(end);
    const auto first_point=std::max(role.live.first_write, conflicting_live.first_write);
    const auto last_point=std::min(role.live.last_read, conflicting_live.last_read);
    return std::string(role.name)+" conflicts with "+std::string(conflicting_name)+" at "+range+
           " during points "+std::to_string(first_point)+"–"+std::to_string(last_point);
}

struct register_link {
    std::size_t peer;
    std::int64_t offset;
};

struct register_group {
    std::vector<std::size_t> roles;
    std::optional<std::int64_t> fixed_base;
};

std::vector<register_group> group_registers(std::span<const register_role> roles,
    const std::vector<std::vector<register_link>>& links, std::vector<std::int64_t>& offsets) {
    std::vector<register_group> groups;
    std::vector<bool> assigned(roles.size());
    for (std::size_t root=0; root<roles.size(); ++root) {
        if (assigned[root]) continue;
        auto& group=groups.emplace_back();
        group.roles.push_back(root);
        assigned[root]=true;
        for (std::size_t i=0; i<group.roles.size(); ++i) {
            const auto role=group.roles[i];
            if (roles[role].fixed_first) {
                const auto base=std::int64_t(*roles[role].fixed_first)-offsets[role];
                if (group.fixed_base && *group.fixed_base!=base)
                    throw std::invalid_argument("conflicting pins for "+std::string(roles[root].name)+
                                                " and "+std::string(roles[role].name));
                group.fixed_base=base;
            }
            for (const auto link:links[role]) {
                const auto offset=offsets[role]+link.offset;
                if (!assigned[link.peer]) {
                    offsets[link.peer]=offset;
                    group.roles.push_back(link.peer);
                    assigned[link.peer]=true;
                } else if (offsets[link.peer]!=offset) {
                    throw std::invalid_argument("inconsistent alias/join for "+std::string(roles[link.peer].name));
                }
            }
        }
    }
    return groups;
}

register_operand as_general_register(register_bank bank, unsigned first, unsigned width) {
    if (bank==register_bank::agpr) throw std::invalid_argument("expected a scalar or vector register");
    const register_operand result{
        .bank=bank==register_bank::sgpr?operand_bank::scalar:operand_bank::vector,
        .first=first,
        .width=width};
    result.validate();
    return result;
}

}

const register_allocation::register_assignment& register_allocation::assignment(std::string_view name) const {
    const auto match=std::find_if(assignments_.begin(), assignments_.end(),
                                  [&](const auto& value){ return value.name==name; });
    if (match==assignments_.end()) throw std::invalid_argument("unknown register role: "+std::string(name));
    return *match;
}

register_operand register_allocation::reg(std::string_view name) const {
    const auto& value=assignment(name);
    return as_general_register(value.bank, value.first, value.width);
}

register_operand register_allocation::reg(std::size_t role_index) const {
    const auto& value=assignments_.at(role_index);
    return as_general_register(value.bank, value.first, value.width);
}

accumulator_range register_allocation::accumulator(std::size_t role_index) const {
    const auto& value=assignments_.at(role_index);
    if (value.bank!=register_bank::agpr) throw std::invalid_argument("expected an accumulator register");
    return {value.first, value.width};
}

accumulator_range register_allocation::accumulator(std::string_view name) const {
    const auto& value=assignment(name);
    if (value.bank!=register_bank::agpr) throw std::invalid_argument("expected an accumulator register");
    return {value.first, value.width};
}

resource_usage register_allocation::usage() const {
    resource_usage result{};
    for (const auto& value:assignments_) {
        const auto end=value.first+value.width;
        switch (value.bank) {
        case register_bank::sgpr: result.scalar=std::max(result.scalar, end); break;
        case register_bank::vgpr: result.vector=std::max(result.vector, end); break;
        case register_bank::agpr: result.accumulator_count=std::max(result.accumulator_count, end); break;
        }
    }
    result.accumulator_offset=(result.vector+3u)&~3u;
    return result;
}

register_allocation allocate_registers(std::span<const register_role> roles, register_limits limits,
                                      const allocation_constraints& constraints) {
    if (std::max({limits.sgpr, limits.vgpr, limits.agpr})>prototype_register_bound)
        throw std::invalid_argument("register limits exceed the prototype register bound");
    for (std::size_t i=0; i<roles.size(); ++i) {
        validate_register_request(roles[i], limits);
        for (std::size_t j=0; j<i; ++j)
            if (roles[i].name==roles[j].name)
                throw std::invalid_argument("duplicate register role: "+std::string(roles[i].name));
    }
    for (const auto& range:constraints.reserved)
        validate_register_request({"reserved register", range.bank, range.width, 1, range.live, range.first}, limits);
    const auto role_index=[&](std::string_view name) {
        for (std::size_t i=0; i<roles.size(); ++i)
            if (roles[i].name==name) return i;
        throw std::invalid_argument("unknown register role in constraint: "+std::string(name));
    };
    std::vector<std::vector<register_link>> links(roles.size());
    const auto link=[&](std::size_t role, std::size_t base, std::int64_t offset) {
        links[base].push_back({role, offset});
        links[role].push_back({base, -offset});
    };
    for (const auto& alias:constraints.aliases) {
        const auto role=role_index(alias.role);
        const auto base=role_index(alias.base_role);
        if (role==base || roles[role].bank!=roles[base].bank ||
            roles[role].width>roles[base].width || alias.offset>roles[base].width-roles[role].width)
            throw std::invalid_argument("invalid relative alias: "+std::string(alias.role));
        link(role, base, alias.offset);
    }
    // A join asserts that incoming branch values share the joined value's storage.
    // Their last read may touch the join point without an independent-role conflict.
    for (const auto& join:constraints.joins) {
        const auto incoming=role_index(join.incoming_role);
        const auto joined=role_index(join.joined_role);
        const auto& source=roles[incoming];
        const auto& target=roles[joined];
        if (source.bank!=target.bank || source.width!=target.width ||
            source.live.last_read>target.live.first_write)
            throw std::invalid_argument("invalid join: "+std::string(join.incoming_role));
        link(incoming, joined, 0);
    }
    std::vector<std::int64_t> offsets(roles.size());
    auto groups=group_registers(roles, links, offsets);
    std::stable_partition(groups.begin(), groups.end(), [](const auto& group){ return group.fixed_base.has_value(); });

    register_allocation result;
    result.assignments_.resize(roles.size());
    std::vector<std::size_t> placed;
    for (const auto& group:groups) {
        const auto bank=roles[group.roles.front()].bank;
        const auto limit=limits.count(bank);
        const auto check=[&](std::int64_t base)->std::optional<std::string> {
            for (const auto index:group.roles) {
                const auto& role=roles[index];
                const auto first=base+offsets[index];
                if (first<0 || first>limit-role.width || first%role.alignment)
                    return "misaligned or out-of-bounds assignment for "+std::string(role.name);
                const auto start=static_cast<unsigned>(first);
                for (const auto& range:constraints.reserved)
                    if (bank==range.bank && overlaps(role.live, range.live) &&
                        overlaps(start, role.width, range.first, range.width))
                        return conflict_message(role, start, "reserved register", range.first, range.width, range.live);
                // Members of this group are declared views or branch definitions of the same storage.
                for (const auto other:placed) {
                    const auto& existing=result.assignments_[other];
                    if (bank==existing.bank && overlaps(role.live, roles[other].live) &&
                        overlaps(start, role.width, existing.first, existing.width))
                        return conflict_message(role, start, existing.name, existing.first, existing.width, roles[other].live);
                }
            }
            return std::nullopt;
        };
        auto first=group.fixed_base.value_or(0);
        if (group.fixed_base) {
            if (const auto failure=check(first)) throw std::invalid_argument(*failure);
        } else {
            while (first<limit && check(first)) ++first;
            if (first==limit)
                throw std::invalid_argument("no register range available for "+std::string(roles[group.roles.front()].name));
        }
        for (const auto index:group.roles) {
            const auto& role=roles[index];
            result.assignments_[index]={std::string(role.name), role.bank,
                                        static_cast<unsigned>(first+offsets[index]), role.width};
            placed.push_back(index);
        }
    }
    return result;
}

}
