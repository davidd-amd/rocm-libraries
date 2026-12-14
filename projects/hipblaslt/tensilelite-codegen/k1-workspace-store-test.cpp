// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k1-workspace-store.hpp"
#include "typed-assembly-test-model.hpp"

#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace app = tensilelite::app;
using namespace tensilelite::test::typed_assembly;
using word = std::uint32_t;

constexpr codegen::register_name descriptor{"sgprSrdD", sgpr(16, 4)};
constexpr codegen::register_name gsu{"sgprGSU", sgpr(46)};
constexpr codegen::accumulator_range accumulators{8, 4};

constexpr std::string_view normal = "label_GW_B0_FD0_VW4_MB_NonEdge";
constexpr std::string_view aligned = "label_GW_B0_FD0_VW4_MB_Then";
constexpr std::string_view unaligned = "label_GW_B0_FD0_VW4_MB_Else";
constexpr std::string_view workspace_done = "label_GW_End_1";

struct tile_case {
    unsigned m, n, group_m, group_n;
    std::string_view label;
};

std::size_t store_path(const program& code, const tile_case& test) {
    std::map<unsigned, word> regs{
        {gsu.range.first, 0x8002}, {2, test.group_m}, {3, test.group_n},
        {14, (test.m + 15) / 16}, {15, (test.n + 15) / 16}, {24, test.m}, {25, test.n},
    };
    bool scc = false;
    std::size_t pc = 0;
    for (auto remaining = code.ops.size(); remaining > 0; --remaining) {
        if (pc == code.label(normal) || pc == code.label(aligned) || pc == code.label(unaligned)) return pc;
        const auto& op = code.ops.at(pc++);
        const auto& name = op.opcode();
        const auto value = [&](unsigned i) -> word {
            if (const auto* n = std::get_if<std::int64_t>(&op.arg(i))) return static_cast<word>(*n);
            REQUIRE(op.reg(i).bank == codegen::operand_bank::scalar);
            return regs.at(op.reg(i).first);
        };
        const auto assign = [&](word v) { regs.insert_or_assign(op.reg(0).first, v); };

        CAPTURE(name);
        if (name == "s_waitcnt") continue;
        if (name == "s_and_b32") assign(value(1) & value(2));
        else if (name == "s_add_u32") assign(value(1) + value(2));
        else if (name == "s_cmp_eq_u32") scc = value(0) == value(1);
        else if (name == "s_cmp_ge_u32") scc = value(0) >= value(1);
        else if (name == "s_cmpk_gt_u32") scc = value(0) > value(1);
        else if (name == "s_cselect_b32") assign(value(scc ? 1 : 2));
        else if (name == "s_cbranch_scc0" || name == "s_cbranch_scc1") {
            if (scc == (name == "s_cbranch_scc1")) pc = code.label(op.token(0));
        } else FAIL("Workspace dispatch did not reach the expected batch");
    }
    FAIL("Workspace dispatch did not terminate");
    return code.ops.size();
}

void check_long_branch(const program& code, std::size_t i, unsigned pc, unsigned delta, std::string_view target) {
    const auto& ops = code.ops;
    check_op(ops.at(i), "s_getpc_b64", {sgpr(pc, 2)});
    check_op(ops.at(i + 1), "s_add_i32", {sgpr(delta), std::string(target), std::int64_t{4}});
    check_op(ops.at(i + 2), "s_add_u32", {sgpr(pc), sgpr(pc), sgpr(delta)});
    check_op(ops.at(i + 3), "s_addc_u32", {sgpr(pc + 1), sgpr(pc + 1), std::int64_t{0}});
    check_op(ops.at(i + 4), "s_setpc_b64", {sgpr(pc, 2)});
}

void check_staging(const operation& copy, const operation& store, unsigned accumulator, unsigned byte_offset) {
    check_op(copy, "v_accvgpr_read_b32", {store.reg(1), "acc" + std::to_string(accumulator)});
    check_memory(store, "ds_write_b32", {vgpr(7), store.reg(1)}, byte_offset);
}

} // namespace

TEST_CASE("K1 workspace skips partial stores when the packed split count is one",
          "[isolated-unit][k1][workspace]") {
    const auto assembly = app::emit_k1_workspace_store(descriptor, gsu, accumulators);
    const program code{assembly};

    check_op(code.ops.at(0), "s_waitcnt", {std::string{"lgkmcnt(0)"}});
    check_op(code.ops.at(1), "s_and_b32", {sgpr(8), sgpr(46), std::int64_t{0xfff}});
    check_op(code.ops.at(2), "s_cmp_eq_u32", {sgpr(8), std::int64_t{1}});
    check_op(code.ops.at(3), "s_cbranch_scc0", {std::string{"label_NoBranch_8"}});
    check_long_branch(code, 4, 58, 60, "label_GSU_5");
    CHECK(code.label("label_NoBranch_8") == 9);
    const auto exit = code.label(workspace_done);
    check_long_branch(code, exit, 28, 30, "label_KernelEnd");
    CHECK(code.label("label_GSU_5") == exit + 5);
    CHECK(code.label("label_GSU_5") == code.ops.size());
}

TEST_CASE("K1 workspace dispatches by the selected tile and preserves raw partials for remapping",
          "[isolated-unit][k1][workspace]") {
    const auto test = GENERATE(tile_case{32, 32, 1, 1, normal}, tile_case{17, 31, 0, 0, normal},
        tile_case{32, 31, 1, 1, aligned}, tile_case{17, 31, 1, 1, unaligned});
    CAPTURE(test.m, test.n, test.group_m, test.group_n);
    const auto assembly = app::emit_k1_workspace_store(descriptor, gsu, accumulators);
    const program code{assembly};
    const auto start = store_path(code, test);
    REQUIRE(start == code.label(test.label));
    const auto stop = code.next("s_branch", start);
    check_op(code.ops.at(stop), "s_branch", {std::string(workspace_done)});

    std::vector<operation> copies, lds_stores, global_stores;
    for (std::size_t i = start; i < stop; ++i) {
        const auto& op = code.ops.at(i);
        if (op.opcode() == "v_accvgpr_read_b32") copies.push_back(op);
        else if (op.opcode().starts_with("ds_write")) lds_stores.push_back(op);
        else if (op.opcode().starts_with("buffer_store")) global_stores.push_back(op);
        CAPTURE(op.opcode());
        CHECK_FALSE((op.opcode().ends_with("_f32") || op.opcode().starts_with("buffer_load")));
    }

    // A partial is the unscaled MFMA result. The M edge needs four scalar
    // writes to LDS; a full M tile can stage the four values together.
    REQUIRE(copies.size() == 4);
    if (test.label == unaligned) {
        REQUIRE(lds_stores.size() == 4);
        check_staging(copies[0], lds_stores[0], 8, 0);
        check_staging(copies[1], lds_stores[1], 9, 4);
        check_staging(copies[2], lds_stores[2], 10, 8);
        check_staging(copies[3], lds_stores[3], 11, 12);
    } else {
        REQUIRE(lds_stores.size() == 1);
        check_memory(lds_stores[0], "ds_write_b128", {vgpr(7), vgpr(20, 4)}, 0);
        check_op(copies[0], "v_accvgpr_read_b32", {vgpr(20), std::string{"acc8"}});
        check_op(copies[1], "v_accvgpr_read_b32", {vgpr(21), std::string{"acc9"}});
        check_op(copies[2], "v_accvgpr_read_b32", {vgpr(22), std::string{"acc10"}});
        check_op(copies[3], "v_accvgpr_read_b32", {vgpr(23), std::string{"acc11"}});
    }

    // Each lane redistributes two pairs. At either edge each element must
    // have its own clipped address, rather than storing a pair across a limit.
    const auto read = code.next("ds_read_b64", start);
    REQUIRE(read + 1 < stop);
    check_memory(code.ops.at(read), "ds_read_b64", {vgpr(10, 2), vgpr(8)}, 0);
    check_memory(code.ops.at(read + 1), "ds_read_b64", {vgpr(12, 2), vgpr(8)}, 640);
    if (test.label == normal) {
        REQUIRE(global_stores.size() == 2);
        check_memory(global_stores[0], "buffer_store_dwordx2", {vgpr(10, 2), vgpr(18), sgpr(16, 4), std::int64_t{0}}, 0, true);
        check_memory(global_stores[1], "buffer_store_dwordx2", {vgpr(12, 2), vgpr(18), sgpr(16, 4), std::int64_t{0}}, 0, true);
    } else {
        REQUIRE(global_stores.size() == 4);
        const auto first = code.next("buffer_store_dword", read);
        check_op(code.ops.at(first - 1), "v_cndmask_b32", {vgpr(9), std::int64_t{-1}, vgpr(9), sgpr(60, 2)});
        const auto check_element = [&](unsigned i) {
            check_memory(global_stores.at(i), "buffer_store_dword", {vgpr(10 + i), vgpr(9), sgpr(16, 4), std::int64_t{0}}, 0, true);
        };
        check_element(0);
        check_element(1);
        check_element(2);
        check_element(3);
    }
}

TEST_CASE("K1 workspace rejects invalid descriptor and split register bindings",
          "[isolated-unit][k1][workspace]") {
    using Catch::Matchers::Message;

    SECTION("The D descriptor is an aligned group of four SGPRs") {
        const auto invalid = GENERATE(vgpr(16, 4), sgpr(17, 4), sgpr(16, 3));
        REQUIRE_THROWS_MATCHES(app::emit_k1_workspace_store({descriptor.name, invalid}, gsu, accumulators),
            std::invalid_argument, Message("K1 workspace register bindings"));
    }
    SECTION("The packed split count is a single SGPR") {
        const auto invalid = GENERATE(vgpr(46), sgpr(45), sgpr(46, 2));
        REQUIRE_THROWS_MATCHES(app::emit_k1_workspace_store(descriptor, {gsu.name, invalid}, accumulators),
            std::invalid_argument, Message("K1 workspace register bindings"));
    }
}

TEST_CASE("K1 workspace rejects accumulator ranges that cannot represent an MFMA result",
          "[isolated-unit][k1][workspace]") {
    using Catch::Matchers::Message;
    const auto invalid = GENERATE(codegen::accumulator_range{0, 3}, codegen::accumulator_range{0, 5},
        codegen::accumulator_range{1, 4}, codegen::accumulator_range{128, 4});
    REQUIRE_THROWS_MATCHES(app::emit_k1_workspace_store(descriptor, gsu, invalid),
        std::invalid_argument, Message("K1 workspace accumulators"));
}
