// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "reference-assembly.hpp"

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <ranges>

namespace tensilelite::test::typed_assembly {

namespace codegen = tensilelite::codegen;

constexpr codegen::register_operand sgpr(unsigned first, unsigned width = 1) {
    return codegen::make_scalar_register_operand(codegen::register_index{first}, codegen::register_count{width});
}
constexpr codegen::register_operand vgpr(unsigned first, unsigned width = 1) {
    return codegen::make_vector_register_operand(codegen::register_index{first}, codegen::register_count{width});
}

struct operation {
    const codegen::assembly_instruction* inst;
    const codegen::reference_node_style* style;

    const auto& opcode() const { return inst->opcode; }
    const auto& args() const { return inst->operands; }
    const auto& arg(std::size_t i) const { return args().at(i); }
    const auto& reg(std::size_t i) const { return std::get<codegen::register_operand>(arg(i)); }
    const auto& word(std::size_t i) const { return std::get<std::int64_t>(arg(i)); }
    const auto& token(std::size_t i) const { return std::get<std::string>(arg(i)); }
    const auto& memory() const {
        REQUIRE(style != nullptr);
        REQUIRE(style->memory_offset.has_value());
        return *style->memory_offset;
    }
};

struct program {
    std::vector<operation> ops;
    std::map<std::string_view, std::size_t> labels;

    explicit program(const codegen::kernel_assembly& assembly) {
        for (const auto& section : assembly.sections) {
            if (const auto* label = std::get_if<codegen::reference_label>(&section)) {
                CAPTURE(label->name);
                REQUIRE(labels.emplace(label->name, ops.size()).second);
            } else if (const auto* body = std::get_if<codegen::reference_instructions>(&section)) {
                const auto& nodes = body->sequence.nodes();
                REQUIRE((body->styles.empty() || body->styles.size() == nodes.size()));
                for (std::size_t i = 0; i < nodes.size(); ++i) {
                    if (const auto* inst = std::get_if<codegen::assembly_instruction>(&nodes[i]))
                        ops.push_back({inst, body->styles.empty() ? nullptr : &body->styles[i]});
                    else {
                        const auto& name = std::get<codegen::assembly_label>(nodes[i]).name;
                        CAPTURE(name);
                        REQUIRE(labels.emplace(name, ops.size()).second);
                    }
                }
            }
        }
    }

    std::size_t label(std::string_view name) const {
        CAPTURE(name);
        const auto pos = labels.find(name);
        REQUIRE(pos != labels.end());
        return pos->second;
    }

    std::size_t next(std::string_view opcode, std::size_t from = 0) const {
        CAPTURE(opcode, from);
        for (std::size_t i = from; i < ops.size(); ++i)
            if (ops[i].opcode() == opcode) return i;
        FAIL("Missing instruction");
        return ops.size();
    }
};

inline void check_reg(codegen::register_operand actual, codegen::register_operand expected) {
    CHECK((actual.bank == expected.bank && actual.first == expected.first && actual.width == expected.width));
}

inline void check_op(const operation& actual, std::string_view opcode,
    std::initializer_list<codegen::instruction_operand> operands) {
    CAPTURE(opcode);
    REQUIRE(actual.opcode() == opcode);
    REQUIRE(actual.args().size() == operands.size());
    std::size_t i = 0;
    for (const auto& expected : operands) {
        CAPTURE(i);
        REQUIRE(actual.arg(i).index() == expected.index());
        if (const auto* reg = std::get_if<codegen::register_operand>(&expected)) check_reg(actual.reg(i), *reg);
        else if (const auto* word = std::get_if<std::int64_t>(&expected)) CHECK(actual.word(i) == *word);
        else CHECK(actual.token(i) == std::get<std::string>(expected));
        ++i;
    }
}

inline void check_memory(const operation& op, std::string_view opcode,
    std::initializer_list<codegen::instruction_operand> operands, unsigned offset, bool offen = false) {
    check_op(op, opcode, operands);
    CHECK(op.memory().bytes == offset);
    CHECK(op.memory().offen == offen);
}


// Check instructions from one store emitter before any assembly rendering.
inline void check_d_store_cache(const codegen::kernel_assembly& assembly,
    codegen::register_operand descriptor, codegen::reference_memory_cache cache, std::size_t store_count) {
    const program code(assembly);
    const auto is_store = [](const operation& op) { return op.opcode().starts_with("buffer_store_"); };
    auto stores = code.ops | std::views::filter(is_store);
    REQUIRE(static_cast<std::size_t>(std::ranges::distance(stores)) == store_count);
    for (const auto& store : stores) {
        REQUIRE(store.opcode() == "buffer_store_dword");
        check_reg(store.reg(2), descriptor);
        CHECK(store.memory().cache == cache);
    }
    CHECK(std::ranges::none_of(code.ops, [&](const operation& op) {
        return !is_store(op) && op.style && op.style->memory_offset
            && op.style->memory_offset->cache != codegen::reference_memory_cache::none;
    }));
}


inline void check_activation_waits(const codegen::kernel_assembly& assembly,
    std::size_t transcendental_ops, std::size_t other_nops, bool waits_required) {
    const program code(assembly);
    const auto is_transcendental = [](const operation& op) {
        return op.opcode() == "v_exp_f32" || op.opcode() == "v_rcp_f32";
    };
    const auto is_transcendental_wait = [](const operation& op) {
        return op.opcode() == "s_nop" && op.style && op.style->comment == "1 wait states";
    };
    CHECK(static_cast<std::size_t>(std::ranges::count_if(code.ops, is_transcendental)) == transcendental_ops);
    CHECK(static_cast<std::size_t>(std::ranges::count_if(code.ops, is_transcendental_wait)) ==
          (waits_required ? transcendental_ops : 0));
    CHECK(static_cast<std::size_t>(std::ranges::count_if(code.ops, [&](const operation& op) {
        return op.opcode() == "s_nop" && !is_transcendental_wait(op);
    })) == other_nops);
}

} // namespace tensilelite::test::typed_assembly
