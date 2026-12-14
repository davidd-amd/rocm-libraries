// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "k1-reduction-tail.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>

namespace {
namespace codegen = tensilelite::codegen;

constexpr auto sgpr(unsigned first, unsigned width = 1) {
    return codegen::make_scalar_register_operand(codegen::register_index{first}, codegen::register_count{width});
}

constexpr auto vgpr(unsigned first, unsigned width = 1) {
    return codegen::make_vector_register_operand(codegen::register_index{first}, codegen::register_count{width});
}

// Use independent bindings so the emitter must honor the input layout rather
// than recover the application's physical registers and LDS offsets.
constexpr codegen::kernel_configuration config{
    .tile = {16, 16},
    .wave_group = {1, 1},
    .global_read_width = {4, 8},
    .workgroup = {.x = 16, .y = 4, .z = 1},
    .mfma = {},
    .wavefront = 64,
    .depth_u = 32,
    .store_width = 4,
    .lds_bytes = 6528,
    .epilogue_lds_base = 1280,
    .registers = {.scalar = 70, .vector = 56, .accumulator_offset = 64, .accumulator_count = 12},
    .operand_order = codegen::matrix_layout_order::ab,
    .arguments = codegen::launch_abi::grouped_external,
    .scalar_global_read_offsets = false,
    .beta_only_bias = true,
};
constexpr codegen::packed_tail_lds lds{
    .a_write_step = 576,
    .b_read_pad = 192,
    .b_pad_interval = 256,
};
constexpr codegen::reduction_tail_bindings bindings{
    .reads = {{
        {.descriptor = {"desc_a", sgpr(48, 4)}, .shadow_limit = {}, .lane_offset = {"offset_a", vgpr(32, 2)},
         .scalar_offsets = {}, .lane_tile = {}, .lane_unroll = {}},
        {.descriptor = {"desc_b", sgpr(52, 4)}, .shadow_limit = {}, .lane_offset = {"offset_b", vgpr(34)},
         .scalar_offsets = {}, .lane_tile = {}, .lane_unroll = {}},
    }},
    .local_read = {{{"read_a", vgpr(35)}, {"read_b", vgpr(36)}}},
    .local_write = {{{"write_a", vgpr(37)}, {"write_b", vgpr(38)}}},
    .loop_counter = {"remaining_k", sgpr(18)},
    .original_loop_counter = {"consumed_k", sgpr(19)},
    .size_l = {"size_k", sgpr(20)},
    .serial = {"lane_id", vgpr(39)},
    .values_a = vgpr(40, 4),
    .values_b = vgpr(44, 4),
    .packed_b_high = vgpr(48, 4),
    .lds_increment = sgpr(21),
    .mask = sgpr(22, 2),
    .shift = sgpr(24),
    .lane_k = vgpr(52),
    .remaining_k = vgpr(53),
    .shifted = vgpr(54, 2),
    .accumulator = {8, 4},
};
constexpr codegen::packed_tail_repair repair{
    .mapped_m = {"mapped_m", sgpr(25)},
    .size_m = {"size_m", sgpr(26)},
    .size_sum = {"sizes_sum", sgpr(20)},
    .slot = sgpr(27),
    .odd_mask = sgpr(28, 2),
    .tail_size = sgpr(30),
    .valid_bytes = sgpr(31),
    .attempts = sgpr(32),
    .predicate = sgpr(34, 2),
    .last_mask = sgpr(36, 2),
    .components = vgpr(48, 2),
    .retired_read_aliases = {"alias0", "alias1", "alias2", "alias3", "alias4", "alias5",
                             "alias6", "alias7", "alias8", "alias9", "alias10", "alias11"},
};

struct operation {
    const codegen::assembly_instruction* instruction;
    const codegen::reference_node_style* style;
};

// Look at typed operands and memory modifiers, independent of their textual
// spelling, and preserve labels used by the repair branches.
struct program {
    std::vector<operation> operations;
    std::map<std::string_view, std::size_t> labels;

    explicit program(const codegen::kernel_assembly& assembly) {
        for (const auto& section : assembly.sections) {
            if (const auto* label = std::get_if<codegen::reference_label>(&section)) {
                labels.emplace(label->name, operations.size());
            } else if (const auto* body = std::get_if<codegen::reference_instructions>(&section)) {
                const auto& nodes = body->sequence.nodes();
                REQUIRE((body->styles.empty() || body->styles.size() == nodes.size()));
                for (std::size_t i = 0; i < nodes.size(); ++i) {
                    if (const auto* instruction = std::get_if<codegen::assembly_instruction>(&nodes[i]))
                        operations.push_back({instruction, body->styles.empty() ? nullptr : &body->styles[i]});
                    else
                        labels.emplace(std::get<codegen::assembly_label>(nodes[i]).name, operations.size());
                }
            }
        }
    }

    std::size_t next(std::size_t first, std::string_view opcode) const {
        REQUIRE(first <= operations.size());
        const auto found = std::find_if(operations.begin() + first, operations.end(),
            [&](const operation& op) { return op.instruction->opcode == opcode; });
        INFO(opcode);
        REQUIRE(found != operations.end());
        return static_cast<std::size_t>(found - operations.begin());
    }
};

void check(const operation& op, std::string_view opcode,
    std::initializer_list<codegen::instruction_operand> operands) {
    CAPTURE(opcode);
    CHECK(op.instruction->opcode == opcode);
    REQUIRE(op.instruction->operands.size() == operands.size());
    std::size_t i = 0;
    for (const auto& expected : operands) {
        CAPTURE(i);
        const auto& actual = op.instruction->operands[i++];
        REQUIRE(actual.index() == expected.index());
        if (const auto* reg = std::get_if<codegen::register_operand>(&expected)) {
            const auto found = std::get<codegen::register_operand>(actual);
            CHECK((found.bank == reg->bank && found.first == reg->first && found.width == reg->width));
        } else if (const auto* word = std::get_if<std::int64_t>(&expected)) {
            CHECK(std::get<std::int64_t>(actual) == *word);
        } else {
            CHECK(std::get<std::string>(actual) == std::get<std::string>(expected));
        }
    }
}

void check_memory(const operation& op, std::string_view opcode,
    std::initializer_list<codegen::instruction_operand> operands, unsigned offset, bool offen = false) {
    check(op, opcode, operands);
    REQUIRE(op.style != nullptr);
    REQUIRE(op.style->memory_offset.has_value());
    CHECK(op.style->memory_offset->bytes == offset);
    CHECK(op.style->memory_offset->offen == offen);
}

struct repair_retry_case {
    unsigned valid_bytes;
    std::array<unsigned, 2> lane_offsets;
    unsigned lane;
};

using word_file = std::map<unsigned, std::uint32_t>;

// Execute the emitted compares and control flow, modeling only the one
// active lane supplied by the fixture. Observe memory and wait operations
// without modeling the data they load.
std::vector<operation> trace(const program& code, std::size_t pc, std::size_t end, word_file& scalar_words,
    word_file vector_words = {}, std::optional<unsigned> active_lane = std::nullopt) {
    const auto reg_file = [&](codegen::register_operand reg) -> auto& {
        return reg.bank == codegen::operand_bank::scalar ? scalar_words : vector_words;
    };
    const auto get_register = [](const codegen::instruction_operand& value) {
        const auto reg = std::get<codegen::register_operand>(value);
        REQUIRE(reg.width == 1);
        return reg;
    };
    const auto read = [&](const codegen::instruction_operand& value) -> std::uint32_t {
        if (const auto* immediate = std::get_if<std::int64_t>(&value)) return *immediate;
        const auto reg = get_register(value);
        return reg_file(reg).at(reg.first);
    };
    const auto write = [&](const codegen::instruction_operand& operand, std::uint32_t value) {
        const auto reg = get_register(operand);
        reg_file(reg).insert_or_assign(reg.first, value);
    };
    bool condition = false;
    std::vector<operation> executed;
    for (std::size_t remaining = code.operations.size(); pc != end; --remaining) {
        REQUIRE(remaining > 0);
        REQUIRE(pc < end);
        const auto& op = code.operations[pc++];
        const auto& [opcode, args] = *op.instruction;
        CAPTURE(opcode);
        if (opcode == "s_cmp_eq_u32") condition = read(args.at(0)) == read(args.at(1));
        else if (opcode == "s_cmp_ge_u32") condition = read(args.at(0)) >= read(args.at(1));
        else if (opcode == "s_cmp_gt_u32") condition = read(args.at(0)) > read(args.at(1));
        else if (opcode == "s_cmp_lg_u32") condition = read(args.at(0)) != read(args.at(1));
        else if (opcode == "s_cmp_lt_i32")
            condition = static_cast<std::int32_t>(read(args.at(0))) < static_cast<std::int32_t>(read(args.at(1)));
        else if (opcode == "s_add_u32" || opcode == "s_add_i32" || opcode == "v_add_u32")
            write(args.at(0), read(args.at(1)) + read(args.at(2)));
        else if (opcode == "s_sub_i32" || opcode == "s_sub_u32" || opcode == "v_sub_u32")
            write(args.at(0), read(args.at(1)) - read(args.at(2)));
        else if (opcode == "s_mul_i32") write(args.at(0), read(args.at(1)) * read(args.at(2)));
        else if (opcode == "s_mul_hi_u32")
            write(args.at(0), (std::uint64_t{read(args.at(1))} * read(args.at(2))) >> 32);
        else if (opcode == "s_and_b32") write(args.at(0), read(args.at(1)) & read(args.at(2)));
        else if (opcode == "s_lshr_b32") write(args.at(0), read(args.at(1)) >> (read(args.at(2)) & 31));
        else if (opcode == "s_cselect_b32") write(args.at(0), read(args.at(condition ? 1 : 2)));
        else if (opcode == "s_cmov_b32") {
            if (condition) write(args.at(0), read(args.at(1)));
        } else if (opcode == "s_mov_b32" || opcode == "v_mov_b32") write(args.at(0), read(args.at(1)));
        else if (opcode == "v_cmp_lt_i32" || opcode == "v_cmp_ge_i32") {
            REQUIRE(active_lane.has_value());
            const auto pair = std::get<codegen::register_operand>(args.at(0));
            REQUIRE((pair.bank == codegen::operand_bank::scalar && pair.width == 2));
            const auto left = static_cast<std::int32_t>(read(args.at(1)));
            const auto right = static_cast<std::int32_t>(read(args.at(2)));
            const auto match = opcode == "v_cmp_lt_i32" ? left < right : left >= right;
            const auto mask = match ? std::uint64_t{1} << *active_lane : std::uint64_t{0};
            write(pair.part(0), static_cast<std::uint32_t>(mask));
            write(pair.part(1), static_cast<std::uint32_t>(mask >> 32));
        } else if (opcode == "s_branch" || (opcode == "s_cbranch_scc0" && !condition)
                 || (opcode == "s_cbranch_scc1" && condition))
            pc = code.labels.at(std::get<std::string>(args.at(0)));
        else if (opcode == "buffer_load_short_d16" || opcode == "s_waitcnt" || opcode == "v_or_b32")
            executed.push_back(op);
        else REQUIRE((opcode == "s_cbranch_scc0" || opcode == "s_cbranch_scc1"));
    }
    return executed;
}

std::vector<operation> repair_path(const program& code, unsigned slot, unsigned tail_components,
    std::optional<repair_retry_case> retry = std::nullopt) {
    word_file scalar_words{
        {repair.slot.first, slot}, {repair.odd_mask.first, tail_components % 2},
        {repair.tail_size.first, tail_components}, {repair.attempts.first, 0},
    };
    const auto start = code.labels.at("label_LoadA");
    if (!retry) return trace(code, start, code.labels.at("label_CheckOtherLoadA"), scalar_words);

    scalar_words.emplace(repair.valid_bytes.first, retry->valid_bytes);
    return trace(code, start, code.labels.at("label_TailGlobalLoadEnd"), scalar_words,
        {{bindings.reads[0].lane_offset.range.first, retry->lane_offsets[0]},
         {bindings.reads[0].lane_offset.range.first + 1, retry->lane_offsets[1]}}, retry->lane);
}
} // namespace

TEST_CASE("K1 packed tail setup resets the LDS write buffers and declares the supplied staging bases", "[isolated-unit][k1][reduction-tail]") {
    const auto fragment = codegen::emit_packed_tail_setup(bindings);
    const program code{fragment};
    REQUIRE(code.operations.size() == 2);
    check(code.operations[0], "v_and_b32", {vgpr(37), std::int64_t{0xf00fff}, vgpr(37)});
    check(code.operations[1], "v_and_b32", {vgpr(38), std::int64_t{0xf00fff}, vgpr(38)});

    const auto check_stage = [&](std::string_view name, unsigned first) {
        CAPTURE(name);
        const auto found = std::find_if(fragment.sections.begin(), fragment.sections.end(), [&](const auto& section) {
            const auto* alias = std::get_if<codegen::reference_alias>(&section);
            return alias && alias->name == name;
        });
        REQUIRE(found != fragment.sections.end());
        const auto* stage = std::get_if<codegen::register_operand>(&std::get<codegen::reference_alias>(*found).assignment);
        REQUIRE(stage != nullptr);
        CHECK((stage->bank == codegen::operand_bank::vector && stage->first == first && stage->width == 4));
    };
    check_stage("vgprG2LA_BASE", 40);
    check_stage("vgprG2LB_BASE", 44);
}

TEST_CASE("K1 packed tail waits for global staging before writing and reading LDS", "[isolated-unit][k1][reduction-tail]") {
    const auto fragment = codegen::emit_packed_reduction_tail(bindings, repair, lds, config);
    const program code{fragment};
    const auto& ops = code.operations;

    check_memory(ops.at(0), "buffer_load_dwordx2", {vgpr(40, 2), vgpr(32), sgpr(48, 4), std::int64_t{0}}, 0, true);
    check_memory(ops.at(1), "buffer_load_dwordx2", {vgpr(42, 2), vgpr(33), sgpr(48, 4), std::int64_t{0}}, 0, true);
    check_memory(ops.at(2), "buffer_load_dwordx4", {vgpr(44, 4), vgpr(34), sgpr(52, 4), std::int64_t{0}}, 0, true);

    const auto global_done = code.labels.at("label_TailGlobalLoadEnd");
    check(ops.at(global_done), "s_waitcnt", {std::string("vmcnt(0)")});
    check_memory(ops.at(global_done + 1), "ds_write_b64", {vgpr(37), vgpr(40, 2)}, 0);
    check_memory(ops.at(global_done + 2), "ds_write_b64", {vgpr(37), vgpr(42, 2)}, 576);
    check_memory(ops.at(global_done + 3), "ds_write_b128", {vgpr(38), vgpr(44, 4)}, 0);
    check(ops.at(global_done + 4), "s_waitcnt", {std::string("lgkmcnt(0)")});

    const auto loop = code.labels.at("label_TailLoopBeginL");
    REQUIRE(global_done + 4 < loop);
    check_memory(ops.at(loop), "ds_read_b64", {vgpr(40, 2), vgpr(35)}, 0);
    check_memory(ops.at(loop + 1), "ds_read_u16", {vgpr(44), vgpr(36)}, 0);
    check_memory(ops.at(loop + 2), "ds_read_u16_d16_hi", {vgpr(48), vgpr(36)}, 32);
    check_memory(ops.at(loop + 3), "ds_read_u16", {vgpr(45), vgpr(36)}, 64);
    check_memory(ops.at(loop + 4), "ds_read_u16_d16_hi", {vgpr(49), vgpr(36)}, 96);

    const auto read_wait = code.next(loop + 5, "s_waitcnt");
    check(ops.at(read_wait), "s_waitcnt", {std::string("lgkmcnt(0)")});
    const auto mac = code.next(loop, "v_mfma_f32_16x16x16_f16");
    CHECK(read_wait < mac);
    check(ops.at(mac), "v_mfma_f32_16x16x16_f16", {std::string("acc[8:11]"), vgpr(40, 2), vgpr(44, 2), std::string("acc[8:11]")});
}

TEST_CASE("K1 packed tail repairs only the partial A words in the selected subtile", "[isolated-unit][k1][reduction-tail]") {
    const auto fragment = codegen::emit_packed_reduction_tail(bindings, repair, lds, config);
    const program code{fragment};

    SECTION("An even component count needs no half load or merge") {
        CHECK(repair_path(code, 0, 2).empty());
    }
    SECTION("One valid component repairs the first word of the lower subtile") {
        const auto path = repair_path(code, 0, 1);
        REQUIRE(path.size() == 3);
        check_memory(path[0], "buffer_load_short_d16", {vgpr(48), vgpr(32), sgpr(48, 4), std::int64_t{0}}, 0, true);
        check(path[1], "s_waitcnt", {std::string("vmcnt(0)")});
        check(path[2], "v_or_b32", {vgpr(40), vgpr(40), vgpr(48)});
    }
    SECTION("Three valid components repair both words of the upper subtile") {
        const auto path = repair_path(code, 1, 3);
        REQUIRE(path.size() == 6);
        check_memory(path[0], "buffer_load_short_d16", {vgpr(48), vgpr(33), sgpr(48, 4), std::int64_t{0}}, 0, true);
        check_memory(path[1], "buffer_load_short_d16", {vgpr(49), vgpr(33), sgpr(48, 4), std::int64_t{0}}, 4, true);
        check(path[2], "s_waitcnt", {std::string("vmcnt(0)")});
        check(path[3], "v_or_b32", {vgpr(42), vgpr(42), vgpr(48)});
        check(path[4], "s_waitcnt", {std::string("vmcnt(0)")});
        check(path[5], "v_or_b32", {vgpr(43), vgpr(43), vgpr(49)});
    }
}

TEST_CASE("K1 packed tail retries another subtile only when its load crosses the valid byte limit", "[isolated-unit][k1][reduction-tail]") {
    const auto fragment = codegen::emit_packed_reduction_tail(bindings, repair, lds, config);
    const program code{fragment};

    // Address inputs include an eight byte prepad. A reads eight bytes at a
    // time; byte 64 is the first invalid address in these examples.
    SECTION("A straddling load wraps to the other subtile and repairs its word once") {
        const auto path = repair_path(code, 0, 1, repair_retry_case{64, {88, 68}, 63});
        REQUIRE(path.size() == 6);
        check_memory(path[0], "buffer_load_short_d16", {vgpr(48), vgpr(32), sgpr(48, 4), std::int64_t{0}}, 0, true);
        check_memory(path[3], "buffer_load_short_d16", {vgpr(48), vgpr(33), sgpr(48, 4), std::int64_t{0}}, 0, true);
        check(path[4], "s_waitcnt", {std::string("vmcnt(0)")});
        check(path[5], "v_or_b32", {vgpr(42), vgpr(42), vgpr(48)});
    }
    SECTION("A load ending on the last valid byte needs no retry") {
        const auto path = repair_path(code, 1, 1, repair_retry_case{64, {64, 88}, 0});
        REQUIRE(path.size() == 3);
        check_memory(path[0], "buffer_load_short_d16", {vgpr(48), vgpr(33), sgpr(48, 4), std::int64_t{0}}, 0, true);
    }
    SECTION("A load beginning on the first invalid byte needs no retry") {
        const auto path = repair_path(code, 1, 1, repair_retry_case{64, {72, 88}, 0});
        REQUIRE(path.size() == 3);
        check_memory(path[0], "buffer_load_short_d16", {vgpr(48), vgpr(33), sgpr(48, 4), std::int64_t{0}}, 0, true);
    }
}

TEST_CASE("K1 packed tail computes the A byte bound from the remaining rows and K elements", "[isolated-unit][k1][reduction-tail]") {
    const auto fragment = codegen::emit_packed_reduction_tail(bindings, repair, lds, config);
    const program code{fragment};
    const auto bound_setup = code.next(0, "s_mul_i32");
    const auto end = code.labels.at("label_TailGlobalLoadEnd");

    SECTION("The edge tile admits only nine rows and a single final K element") {
        word_file words{{repair.mapped_m.range.first, 1}, {repair.size_m.range.first, 25}, {bindings.size_l.range.first, 33}};
        // Tile 1 starts at row 16. Nine rows times one F16 element
        // give 18 usable bytes. After removing prepad the lower load
        // spans [14, 21], so the upper subtile's repair must retry it.
        const auto path = trace(code, bound_setup, end, words, {{32, 22}, {33, 36}}, 0);
        CHECK(words.at(repair.valid_bytes.first) == 18);
        REQUIRE(path.size() == 6);
        check_memory(path[0], "buffer_load_short_d16", {vgpr(48), vgpr(33), sgpr(48, 4), std::int64_t{0}}, 0, true);
        check_memory(path[3], "buffer_load_short_d16", {vgpr(48), vgpr(32), sgpr(48, 4), std::int64_t{0}}, 0, true);
        check(path[5], "v_or_b32", {vgpr(40), vgpr(40), vgpr(48)});
    }
    SECTION("A full spatial tile uses all six remaining K elements even though the last pack holds two") {
        word_file words{{repair.mapped_m.range.first, 1}, {repair.size_m.range.first, 32}, {bindings.size_l.range.first, 38}};
        // All sixteen rows are valid: six F16 elements per row yield
        // 192 bytes. An even K count requires no half-word repair.
        const auto path = trace(code, bound_setup, end, words);
        CHECK(words.at(repair.valid_bytes.first) == 192);
        CHECK(path.empty());
    }
}

TEST_CASE("K1 packed tail advances both counters by one MFMA step and loops only while K remains", "[isolated-unit][k1][reduction-tail]") {
    const auto fragment = codegen::emit_packed_reduction_tail(bindings, repair, lds, config);
    const program code{fragment};
    const auto& ops = code.operations;
    const auto mac = code.next(code.labels.at("label_TailLoopBeginL"), "v_mfma_f32_16x16x16_f16");

    check(ops.at(mac + 1), "s_sub_i32", {sgpr(18), sgpr(18), std::int64_t{16}});
    check(ops.at(mac + 2), "s_add_u32", {sgpr(19), sgpr(19), std::int64_t{16}});
    check(ops.at(mac + 3), "s_cmp_le_i32", {sgpr(18), std::int64_t{0}});
    check(ops.at(mac + 4), "s_cbranch_scc0", {std::string("label_TailLoopBeginL")});
    CHECK(mac + 5 == code.labels.at("label_TailLoopEndL"));
}

TEST_CASE("K1 packed tail rejects incompatible profiles and register bindings", "[isolated-unit][k1][reduction-tail]") {
    using Catch::Matchers::Message;

    SECTION("A different global vector width changes the packed tail layout") {
        auto invalid = config;
        invalid.global_read_width = {8, 8};
        REQUIRE_THROWS_MATCHES(codegen::emit_packed_reduction_tail(bindings, repair, lds, invalid), std::invalid_argument,
            Message("unsupported packed single-wave reduction tail"));
    }
    SECTION("The K aliases must refer to the same register") {
        auto invalid = repair;
        invalid.size_sum.range = sgpr(33);
        REQUIRE_THROWS_MATCHES(codegen::emit_packed_reduction_tail(bindings, invalid, lds, config), std::invalid_argument,
            Message("packed tail K aliases must name the same live SGPR"));
    }
    SECTION("Repair scratch cannot clobber the live K word") {
        auto invalid = repair;
        invalid.valid_bytes = bindings.size_l.range;
        REQUIRE_THROWS_MATCHES(codegen::emit_packed_reduction_tail(bindings, invalid, lds, config), std::invalid_argument,
            Message("grouped scalar roles overlap"));
    }
    SECTION("A needs two offsets, one for each subtile") {
        auto invalid = bindings;
        invalid.reads[0].lane_offset.range = vgpr(32);
        REQUIRE_THROWS_MATCHES(codegen::emit_packed_reduction_tail(invalid, repair, lds, config), std::invalid_argument,
            Message("batch transport register shape"));
    }
    SECTION("The buffer descriptor must begin at an aligned SGPR") {
        auto invalid = bindings;
        invalid.reads[1].descriptor.range = sgpr(53, 4);
        REQUIRE_THROWS_MATCHES(codegen::emit_packed_reduction_tail(invalid, repair, lds, config), std::invalid_argument,
            Message("batch transport register shape"));
    }
}
