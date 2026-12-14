// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "reduction-tail.hpp"
#include "edge-tail-test-model.hpp"
#include "typed-assembly-test-model.hpp"

#include <regex>

#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace machine = tensilelite::test::edge_tail;
using namespace tensilelite::test::typed_assembly;
using codegen::reduction_tail_bindings;
using codegen::reference_alias;
using codegen::reference_alias_undef;
using codegen::register_offset;
using std::int64_t;

constexpr unsigned wave64 = 64, second_wave = wave64;
constexpr unsigned a_srd = 28, b_srd = 32;
constexpr unsigned a_offsets = 54, b_offsets = 62;
constexpr unsigned a_staging = 40;
constexpr unsigned a_write = 5, b_write = 6;
constexpr unsigned a_read = 3, b_read = 4;
constexpr unsigned a_lane_offset = 11, b_lane_offset = 12;
constexpr unsigned tail_count = 16, consumed_count = 15, serial = 7;

reduction_tail_bindings bindings(unsigned a_loads = 4) {
    return {
        .reads = {{
            {{"SrdA", sgpr(a_srd, 4)}, {"LimitA", sgpr(36, 2)}, {"OffsetA", vgpr(a_lane_offset)},
                {"ScalarOffsetsA", sgpr(a_offsets, a_loads - 1)}, vgpr(8), vgpr(9)},
            {{"SrdB", sgpr(b_srd, 4)}, {"LimitB", sgpr(38, 2)}, {"OffsetB", vgpr(b_lane_offset)},
                {"ScalarOffsetsB", sgpr(b_offsets, 3)}, vgpr(13), vgpr(14)},
        }},
        .local_read = {{{"ReadA", vgpr(a_read)}, {"ReadB", vgpr(b_read)}}},
        .local_write = {{{"WriteA", vgpr(a_write)}, {"WriteB", vgpr(b_write)}}},
        .loop_counter = {"TailElements", sgpr(tail_count)},
        .original_loop_counter = {"ConsumedElements", sgpr(consumed_count)},
        .size_l = {"K", sgpr(22)}, .serial = {"Serial", vgpr(serial)},
        .values_a = vgpr(40, 4), .values_b = vgpr(48, 4), .packed_b_high = vgpr(52, 4),
        .lds_increment = sgpr(8), .mask = sgpr(10, 2), .shift = sgpr(12), .lane_k = vgpr(17),
        .remaining_k = vgpr(18), .shifted = vgpr(20, 2), .accumulator = {8, 4},
    };
}

struct tensor_transfers {
    unsigned descriptor, lane_offset, scalar_offsets, lds_address, pitch;
    std::vector<unsigned> staging_order;
};

void check_transfers(const program& code, std::size_t global, std::size_t shared,
                     const tensor_transfers& expected) {
    for (std::size_t i = 0; i < expected.staging_order.size(); ++i) {
        CAPTURE(i);
        const auto staging = vgpr(expected.staging_order[i]);
        const auto offset = i == 0 ? codegen::instruction_operand{int64_t{0}}
            : codegen::instruction_operand{sgpr(expected.scalar_offsets + i - 1)};
        const bool high = i % 2 == 1;
        check_memory(code.ops.at(global + i), high ? "buffer_load_short_d16_hi" : "buffer_load_short_d16",
                     {staging, vgpr(expected.lane_offset), sgpr(expected.descriptor, 4), offset}, 0, true);
        check_memory(code.ops.at(shared + i), high ? "ds_write_b16_d16_hi" : "ds_write_b16",
                     {vgpr(expected.lds_address), staging}, i * expected.pitch);
    }
}

using words = std::array<std::uint64_t, 2>;
constexpr words full_operands{0xa004a003a002a001ull, 0xb004b003b002b001ull};
constexpr words one_operand{0xa001000000000000ull, 0xb001000000000000ull};
constexpr words three_operands{0xa003a002a0010000ull, 0xb003b002b0010000ull};
constexpr words no_operands{};

struct tail_case {
    unsigned k, elements, lane, iterations;
    words first, last;
};

void check_alias_order(const codegen::kernel_assembly& assembly, std::array<std::string_view, 3> expected,
                       std::string_view alias) {
    std::vector<std::string_view> events;
    for (const auto& section : assembly.sections) {
        if (const auto* label = std::get_if<codegen::reference_label>(&section))
            events.push_back(label->name);
        else if (const auto* binding = std::get_if<reference_alias>(&section); binding && binding->name == alias)
            events.push_back("bind");
        else if (const auto* retired = std::get_if<reference_alias_undef>(&section); retired && retired->name == alias)
            events.push_back("retire");
    }
    const auto bind = std::find(events.begin(), events.end(), expected[0]);
    const auto start = std::find(events.begin(), events.end(), expected[1]);
    const auto finish = std::find(events.begin(), events.end(), expected[2]);
    REQUIRE(finish != events.end());
    CHECK(bind < start);
    CHECK(start < finish);
}

void check_staging_aliases(const codegen::kernel_assembly& assembly, unsigned a_loads) {
    std::map<std::string_view, const reference_alias*> aliases;
    for (const auto& section : assembly.sections)
        if (const auto* alias = std::get_if<reference_alias>(&section))
            REQUIRE(aliases.emplace(alias->name, alias).second);
    REQUIRE(aliases.size() == 4);
    check_reg(std::get<codegen::register_operand>(aliases.at("vgprG2LA_BASE")->assignment), vgpr(a_staging, a_loads));
    check_reg(std::get<codegen::register_operand>(aliases.at("vgprG2LB_BASE")->assignment), vgpr(a_staging + a_loads, 4));
    const auto& a = std::get<register_offset>(aliases.at("vgprG2LA")->assignment);
    const auto& b = std::get<register_offset>(aliases.at("vgprG2LB")->assignment);
    CHECK(a.base.name == "vgprG2LA_BASE");
    CHECK(a.offset == 0);
    CHECK(b.base.name == "vgprG2LB_BASE");
    CHECK(b.offset == 0);
}

} // namespace

TEST_CASE("K0 tail guard resets the consumed count and skips the tail only at zero",
          "[isolated-unit][k0][reduction-tail]") {
    const auto elements = GENERATE(0u, 1u, 31u);
    const auto assembly = codegen::emit_reduction_tail_guard(bindings());
    machine::instruction_machine model;
    model.scalars[tail_count] = elements;
    model.scalars[consumed_count] = 7; // Left by the previous full reduction.

    CHECK(model.run({&assembly}) == (elements == 0 ? "label_SkipTailLoopL" : ""));
    CHECK(model.scalars[consumed_count] == 0);
    CHECK(model.scalars[tail_count] == elements);
}

TEST_CASE("K0 tail uses the same halves for buffer reads and LDS writes across both tilings",
          "[isolated-unit][k0][reduction-tail]") {
    const auto a_loads = GENERATE(4u, 8u);
    CAPTURE(a_loads);
    const auto assembly = codegen::emit_reduction_tail(bindings(a_loads));
    const program code{assembly};
    const auto& ops = code.ops;
    const auto after_globals = a_loads + 4;
    check_op(ops.at(after_globals), "s_waitcnt", {std::string{"vmcnt(0)"}});
    check_op(ops.at(after_globals + 1), "s_barrier", {});
    const auto first_write = after_globals + 2;

    // Low and high halves each occupy a distinct staging register; the
    // paired LDS opcodes consume the matching half. Narrow N uses eight A
    // loads, so B starts after a larger A allocation.
    if (a_loads == 4) {
        check_transfers(code, 0, first_write,
                        {a_srd, a_lane_offset, a_offsets, a_write, 544, {40, 42, 41, 43}});
        check_transfers(code, 4, first_write + 4,
                        {b_srd, b_lane_offset, b_offsets, b_write, 576, {44, 46, 45, 47}});
    } else {
        check_transfers(code, 0, first_write,
                        {a_srd, a_lane_offset, a_offsets, a_write, 544, {40, 44, 41, 45, 42, 46, 43, 47}});
        check_transfers(code, 8, first_write + 8,
                        {b_srd, b_lane_offset, b_offsets, b_write, 576, {48, 50, 49, 51}});
    }
    check_op(ops.at(first_write + after_globals), "s_waitcnt", {std::string{"lgkmcnt(0)"}});
    check_op(ops.at(first_write + after_globals + 1), "s_barrier", {});

    check_alias_order(assembly, {"bind", "label_TailLoopBeginL", "retire"}, "vgprValuA_X0_I0");
    const auto a = std::find_if(assembly.sections.begin(), assembly.sections.end(), [](const auto& section) {
        const auto* alias = std::get_if<reference_alias_undef>(&section);
        return alias && alias->name == "vgprG2LA_BASE";
    });
    const auto b = std::find_if(assembly.sections.begin(), assembly.sections.end(), [](const auto& section) {
        const auto* alias = std::get_if<reference_alias>(&section);
        return alias && alias->name == "vgprValuA_X0_I0_BASE";
    });
    REQUIRE(b != assembly.sections.end());
    CHECK(a < b); // The tail reuses A's staging registers as MFMA inputs.
}

TEST_CASE("K0 tail clears invalid half words at the K boundary without discarding valid inputs",
          "[isolated-unit][k0][reduction-tail]") {
    const auto test = GENERATE(
        tail_case{33, 1, 0, 1, one_operand, one_operand},
        tail_case{39, 7, 16, 1, three_operands, three_operands},
        tail_case{40, 8, 16, 1, full_operands, full_operands},
        tail_case{40, 8, 32, 1, no_operands, no_operands},
        tail_case{48, 16, 63, 1, full_operands, full_operands},
        tail_case{49, 17, 0, 2, full_operands, one_operand},
        tail_case{63, 31, 63, 2, full_operands, three_operands});
    CAPTURE(test.k, test.elements, test.lane);
    const auto regs = bindings();
    const auto assembly = codegen::emit_reduction_tail(regs);
    machine::instruction_machine model;
    model.descriptors = {a_srd, b_srd};
    model.reg(regs.loop_counter.range) = test.elements;
    model.reg(regs.size_l.range) = test.k;
    model.vectors[serial] = second_wave + test.lane;
    // Setup must clear the alternate LDS buffer bit before advancing each
    // address. Distinct starts make an operand mix-up visible.
    model.vectors[a_read] = 0x2040;
    model.vectors[b_read] = 0x2180;
    REQUIRE(model.run({&assembly}).empty());

    CHECK(model.loads == std::array{4u, 4u});
    REQUIRE(model.mfma.size() == test.iterations);
    CHECK(model.mfma.front() == test.first);
    CHECK(model.mfma.back() == test.last);
    CHECK(model.scalars[consumed_count] == 16 * test.iterations);
    CHECK(model.scalars[tail_count] == static_cast<machine::u32>(test.elements - 16 * test.iterations));
    CHECK(model.vectors[a_read] == 0x40 + 32 * test.iterations);
    CHECK(model.vectors[b_read] == 0x180 + 1152 * test.iterations);
}

TEST_CASE("K0 no-load loop drains both prefetched operand sets before reusing the staging registers",
          "[isolated-unit][k0][reduction-tail]") {
    const auto a_loads = GENERATE(4u, 8u);
    const auto assembly = codegen::emit_reduction_no_load(bindings(a_loads));
    const program code{assembly};
    const auto& ops = code.ops;
    const std::string acc = "acc[8:11]", mfma = "v_mfma_f32_16x16x16_f16";

    CHECK(code.label("label_OptNLL_End") == 0);
    CHECK(code.label("label_GSU_3") == 0);
    check_memory(ops.at(0), "ds_read_b64", {vgpr(42, 2), vgpr(a_read)}, 32);
    check_memory(ops.at(1), "ds_read_u16", {vgpr(50), vgpr(b_read)}, 1152);
    check_memory(ops.at(2), "ds_read_u16_d16_hi", {vgpr(54), vgpr(b_read)}, 1216);
    check_memory(ops.at(3), "ds_read_u16", {vgpr(51), vgpr(b_read)}, 1280);
    check_memory(ops.at(4), "ds_read_u16_d16_hi", {vgpr(55), vgpr(b_read)}, 1344);
    CHECK(std::none_of(ops.begin(), ops.end(), [](const auto& op) { return op.opcode().starts_with("buffer_load"); }));

    const auto wait_first = code.next("s_waitcnt");
    check_op(ops.at(wait_first), "s_waitcnt", {std::string{"lgkmcnt(5)"}});
    const auto first = code.next(mfma);
    check_op(ops.at(first), mfma, {acc, vgpr(48, 2), vgpr(40, 2), acc});
    CHECK(wait_first < first);

    const auto wait_second = code.next("s_waitcnt", first + 1);
    check_op(ops.at(wait_second), "s_waitcnt", {std::string{"lgkmcnt(0)"}});
    const auto second = code.next(mfma, wait_second + 1);
    check_op(ops.at(second), mfma, {acc, vgpr(50, 2), vgpr(42, 2), acc});

    const auto reuse = code.label("label_PrefetchGlobalLastIterEnd");
    CHECK(code.label("label_toPGR1end_OrdNLL") == reuse);
    REQUIRE(reuse == second + 1);
    check_op(ops.at(reuse), "v_and_b32", {vgpr(a_write), int64_t{0xf01fff}, vgpr(a_write)});
    check_op(ops.at(reuse + 1), "v_and_b32", {vgpr(b_write), int64_t{0xf01fff}, vgpr(b_write)});
    REQUIRE(reuse + 2 == ops.size());
    check_staging_aliases(assembly, a_loads);
}

TEST_CASE("The no-load loop and scalar tail use the selected FP16 MFMA spelling",
    "[isolated-unit][reduction][mfma][cdna-emission]") {
    auto layout = codegen::reduction_tail_layout{};
    layout.fp16_mfma_spelling = codegen::mfma_operand_suffix::joined_f16;
    const auto count_mfma = [](const codegen::kernel_assembly& code) {
        const program inspected(code);
        return std::ranges::count_if(inspected.ops, [](const operation& op) {
            return op.opcode() == "v_mfma_f32_16x16x16f16" && op.token(0) == "acc[8:11]";
        });
    };
    SECTION("No-load drain") {
        CHECK(count_mfma(codegen::emit_reduction_no_load(bindings(), layout)) == 2);
    }
    SECTION("Tail reduction") {
        CHECK(count_mfma(codegen::emit_reduction_tail(bindings(), layout)) == 1);
    }
}

TEST_CASE("Tail component notes annotate each half load without changing its instruction",
    "[isolated-unit][reduction][tail][cdna-emission]") {
    const auto tail = bindings();
    const auto undecorated = codegen::render_reference_assembly(codegen::emit_reduction_tail(tail));
    auto layout = codegen::reduction_tail_layout{};
    layout.load_notes = codegen::tail_load_notes::include_components;
    const auto decorated = codegen::render_reference_assembly(codegen::emit_reduction_tail(tail, layout));
    const std::regex notes{R"(/\* g2l=[01], load component 0 \*/\n)"};
    CHECK(std::regex_replace(decorated, notes, "") == undecorated);

    const std::regex decorated_load{R"(/\* g2l=([01]), load component 0 \*/\n(buffer_load_short_d16(?:_hi)?) )"};
    using load = std::pair<std::string, std::string>;
    std::vector<load> actual;
    std::transform(std::sregex_iterator(decorated.begin(), decorated.end(), decorated_load), std::sregex_iterator{},
        std::back_inserter(actual), [](const auto& match) { return load{match[1], match[2]}; });
    CHECK(actual == std::vector<load>{
        {"0", "buffer_load_short_d16"}, {"0", "buffer_load_short_d16_hi"},
        {"1", "buffer_load_short_d16"}, {"1", "buffer_load_short_d16_hi"},
        {"0", "buffer_load_short_d16"}, {"0", "buffer_load_short_d16_hi"},
        {"1", "buffer_load_short_d16"}, {"1", "buffer_load_short_d16_hi"},
    });
}

TEST_CASE("K0 scalar tail rejects vector addressing and inconsistent half staging",
          "[isolated-unit][k0][reduction-tail]") {
    using Catch::Matchers::Message;
    auto input = bindings();

    SECTION("The scalar variant does not accept a per-lane vector range") {
        input.reads[0].vector_coordinates = codegen::batch_vector_read_coordinates{vgpr(8), vgpr(9)};
        REQUIRE_THROWS_MATCHES(codegen::emit_reduction_tail(input), std::invalid_argument,
                              Message("expected scalar tail offsets"));
    }
    SECTION("A missing scalar offset would leave a gap in the packed halves") {
        input.reads[1].scalar_offsets.range = sgpr(b_offsets, 2);
        REQUIRE_THROWS_MATCHES(codegen::emit_reduction_tail(input), std::invalid_argument,
                              Message("invalid scalar prefetch offsets"));
    }
}
