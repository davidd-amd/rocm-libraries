// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k1-reduction-schedule.hpp"
#include "grouped-scalar-test-model.hpp"
#include "typed-assembly-test-model.hpp"

#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <sstream>

namespace {

namespace app = tensilelite::app;
using tensilelite::test::instruction_machine;
using namespace tensilelite::test::typed_assembly;

app::k0_front front_bindings() {
    // The three argument routes join before K1 address setup. Model only
    // their live registers so this fixture doesn't generate the whole front.
    return {
        .entry = {
            .argument_base = {"sgprKernArgAddress", sgpr(0, 2)}, .workgroups = {"sgprWorkGroup0", sgpr(2, 3)},
            .wgm = {"sgprWGM", sgpr(11)}, .stagger = {"sgprStaggerU", sgpr(10)},
            .gsu = {"sgprGSU", sgpr(46)}, .arg_type = {"sgprArgType", sgpr(5)}, .serial = {"vgprSerial", vgpr(27)},
            .gemm_count = sgpr(20), .decoded_type = sgpr(21), .workgroup_count = sgpr(23), .inline_payload = sgpr(24, 22),
        },
        .route = {{}, codegen::argument_form::inline_arguments,
            {sgpr(24), sgpr(25), sgpr(26), sgpr(27), sgpr(28, 2), sgpr(30, 2), sgpr(40, 2), sgpr(38, 2),
             sgpr(32, 2), sgpr(34, 2), sgpr(44, 2), sgpr(42, 2), sgpr(36), sgpr(37)},
            std::nullopt, std::nullopt},
        .grid = {{}, {"sgprWorkGroup0", sgpr(2)}, {"sgprWorkGroup1", sgpr(3)}, {"sgprWorkGroup2", sgpr(4)}},
        .tiles_x = {"sgprNumWorkGroups0", sgpr(14)}, .tiles_y = {"sgprNumWorkGroups1", sgpr(15)},
    };
}

// An address-setup result with the only live data read by the scheduler.
// Keep the schedule tests independent of the address emitter.
app::k1_address_setup address_bindings() {
    app::k1_address_setup result{};
    result.batch.reads[0].descriptor = {"sgprSrdA", sgpr(48, 4)};
    result.batch.reads[1].descriptor = {"sgprSrdB", sgpr(52, 4)};
    result.batch.reads[0].lane_offset = {"vgprGlobalReadOffsetA", vgpr(0, 2)};
    result.batch.reads[1].lane_offset = {"vgprGlobalReadOffsetB", vgpr(2)};
    result.batch.reads[0].vector_coordinates = codegen::batch_vector_read_coordinates{vgpr(12, 2), vgpr(15)};
    result.batch.reads[1].vector_coordinates = codegen::batch_vector_read_coordinates{vgpr(14), vgpr(16)};
    result.partition.loop.count.remaining = {"sgprLoopCounterL", sgpr(12)};
    result.partition.mapped.x = {"sgprWorkGroup0", sgpr(2)};
    result.partition.mapped.y = {"sgprWorkGroup1", sgpr(3)};
    return result;
}

codegen::kernel_assembly vector_instructions(const codegen::kernel_assembly& fragment) {
    codegen::instruction_sequence selected;
    for (const auto& op : program(fragment).ops) {
        if (op.opcode().starts_with("v_")) selected.emit(*op.inst);
    }
    return {{codegen::reference_instructions{std::move(selected), {}}}};
}

struct read_case {
    unsigned n, group_n, expected_b;
};

std::string_view region_body(const std::vector<app::k0_region>& regions, std::string_view text, std::string_view name) {
    const auto found = std::find_if(regions.begin(), regions.end(), [&](const auto& r) { return r.name == name; });
    CAPTURE(name);
    REQUIRE(found != regions.end());
    return text.substr(found->begin, found->end - found->begin);
}

} // namespace

TEST_CASE("K1 address setup preserves both A subtiles and bounds the B vector to its valid rows",
          "[integration][k1][address-setup]") {
    const auto test = GENERATE(read_case{31, 0, 106}, read_case{27, 1, 98}, read_case{17, 1, 78});
    CAPTURE(test.n, test.group_n);
    const auto front = front_bindings();
    const auto setup = app::emit_k1_address_setup(front);

    instruction_machine machine;
    machine.write(front.entry.arg_type.range, 0x900); // Inline launch; high bits identify the TDM wave.
    machine.write(front.route.fields.a, 0x200000006);
    machine.write(front.route.fields.b, 0x30000000e);
    REQUIRE(machine.execute(setup.batch.prepad).empty());
    // Pad by one global read vector (4 or 8 halves); these bases borrow
    // from the high dword, which must change along with the low dword.
    CHECK(machine.read(front.route.fields.a) == 0x1fffffffe);
    CHECK(machine.read(front.route.fields.b) == 0x2fffffffe);

    machine.write(setup.partition.mapped.x.range, 0);
    machine.write(setup.partition.mapped.y.range, test.group_n);
    machine.write(front.route.fields.n, test.n);
    machine.write(front.route.fields.stride_a.part(0), 41);
    machine.write(front.route.fields.stride_b.part(0), 19);
    machine.write(setup.batch.reads[0].lane_tile, 3);
    machine.write(setup.batch.reads[0].lane_unroll, 5);
    machine.write(setup.batch.reads[1].lane_tile, 7);
    machine.write(setup.batch.reads[1].lane_unroll, 2);
    REQUIRE(machine.execute(setup.batch.a_tile).empty());
    REQUIRE(machine.execute(vector_instructions(setup.batch.b_descriptor_offsets)).empty());

    // With an 8-row subtile spacing, A addresses rows 3 and 11. The B edge
    // shifts backwards by up to seven elements; prepad keeps it addressable.
    REQUIRE(setup.batch.reads[0].lane_offset.range.width == 2);
    CHECK(machine.read(setup.batch.reads[0].lane_offset.range.part(0)) == 264);
    CHECK(machine.read(setup.batch.reads[0].lane_offset.range.part(1)) == 920);
    REQUIRE(setup.batch.reads[1].lane_offset.range.width == 1);
    CHECK(machine.read(setup.batch.reads[1].lane_offset.range) == test.expected_b);
    CHECK(setup.batch.reads[0].scalar_offsets.name.empty());
    CHECK(setup.batch.reads[1].scalar_offsets.name.empty());
}

TEST_CASE("K1 address setup skips raw pointer prepadding on the pointer array route",
          "[integration][k1][address-setup]") {
    const auto front = front_bindings();
    const auto setup = app::emit_k1_address_setup(front);
    instruction_machine machine;
    const auto pointer_array = static_cast<unsigned>(codegen::argument_form::pointer_array);
    machine.write(front.entry.arg_type.range, 0x900 | pointer_array);
    machine.write(front.route.fields.a, 0x200000006);
    machine.write(front.route.fields.b, 0x30000000e);
    REQUIRE(machine.execute(setup.batch.prepad).empty());
    CHECK(machine.read(front.route.fields.a) == 0x200000006);
    CHECK(machine.read(front.route.fields.b) == 0x30000000e);
}

TEST_CASE("K1 address setup offsets only the D descriptor by the FP32 workspace split pitch",
          "[integration][k1][address-setup]") {
    const auto front = front_bindings();
    const auto setup = app::emit_k1_address_setup(front);
    const auto& slice = setup.workspace;
    const auto& f = front.route.fields;
    const auto split = GENERATE(1u, 3u);
    CAPTURE(split);

    instruction_machine machine;
    machine.write(slice.partition.packed_gsu.range, 0x8000 | split);
    machine.write(slice.partition.index_pair.range.part(0), split - 1);
    machine.write(f.m, 17);
    machine.write(f.n, 27);
    machine.write(f.batch, 3);
    machine.write(f.stride_c.part(0), 64);
    machine.write(f.stride_c.part(1), 2048);
    machine.write(f.stride_d.part(0), 128);
    machine.write(f.stride_d.part(1), 4096);
    machine.write(sgpr(20, 2), 0x12340000);
    machine.write(sgpr(16, 2), 0xfffffffc);
    REQUIRE(machine.execute(slice.instructions).empty());

    // The ordinary path leaves both bases alone. The third split is two
    // FP32 planes beyond D's base, where a plane spans 5777 elements of C.
    CHECK(machine.read(sgpr(16, 2)) == (split == 1 ? 0xfffffffc : 0x10000b484));
    CHECK(machine.read(sgpr(20, 2)) == 0x12340000);
    CHECK(slice.element_bytes == 4);
    check_reg(slice.d_descriptor.range, sgpr(16, 4));
    check_reg(slice.c_descriptor.range, sgpr(20, 4));
}

TEST_CASE("K1 address setup rejects an A pointer with insufficient scalar registers",
          "[integration][k1][address-setup]") {
    using Catch::Matchers::Message;
    auto front = front_bindings();
    front.route.fields.a = sgpr(28);
    REQUIRE_THROWS_MATCHES(app::emit_k1_address_setup(front), std::invalid_argument,
        Message("batch transport register shape"));
}

TEST_CASE("K1 reduction stages two A reads and one B read with a single-wave LDS schedule",
          "[integration][k1][reduction-schedule]") {
    const auto front = front_bindings();
    const auto schedule = app::emit_k1_reduction_schedule(front, address_bindings());
    const program stage{schedule.staging};
    const auto& ops = stage.ops;
    const auto load_done = stage.label("label_NoBranch_0");
    check_op(ops.at(load_done), "s_waitcnt", {std::string{"vmcnt(0)"}});
    check_memory(ops.at(load_done + 1), "ds_write_b64", {vgpr(3), vgpr(18, 2)}, 0);
    check_memory(ops.at(load_done + 2), "ds_write_b64", {vgpr(3), vgpr(20, 2)}, 544);
    check_memory(ops.at(load_done + 3), "ds_write_b128", {vgpr(4), vgpr(22, 4)}, 0);
    check_op(ops.at(load_done + 4), "v_xor_b32", {vgpr(3), std::int64_t{4096}, vgpr(3)});
    check_op(ops.at(load_done + 5), "v_xor_b32", {vgpr(4), std::int64_t{4096}, vgpr(4)});

    const auto prefetch = stage.next("buffer_load_dwordx2", load_done);
    check_op(ops.at(prefetch - 2), "s_cmp_eq_u32", {sgpr(12), std::int64_t{1}});
    check_op(ops.at(prefetch - 1), "s_cbranch_scc1", {std::string{"label_skipPGR2_1"}});
    check_memory(ops.at(prefetch), "buffer_load_dwordx2", {vgpr(18, 2), vgpr(0), sgpr(48, 4), std::int64_t{0}}, 0, true);
    check_memory(ops.at(prefetch + 1), "buffer_load_dwordx2", {vgpr(20, 2), vgpr(1), sgpr(48, 4), std::int64_t{0}}, 0, true);
    check_memory(ops.at(prefetch + 2), "buffer_load_dwordx4", {vgpr(22, 4), vgpr(2), sgpr(52, 4), std::int64_t{0}}, 0, true);

    const auto open = stage.label("label_openLoopL");
    check_op(ops.at(open), "s_cmp_eq_u32", {sgpr(12), std::int64_t{1}});
    check_op(ops.at(open + 1), "s_cbranch_scc1", {std::string{"label_toPGR1"}});
    check_op(ops.at(open + 2), "s_cmp_le_u32", {sgpr(12), std::int64_t{2}});
    check_op(ops.at(open + 3), "s_cbranch_scc1", {std::string{"label_LoopEndL"}});
    const auto loop = stage.label("label_LoopBeginL");
    check_memory(ops.at(loop), "ds_read_b64", {vgpr(8, 2), vgpr(26)}, 32);
    check_memory(ops.at(loop + 1), "ds_read_u16", {vgpr(12), vgpr(5)}, 640);
    CHECK(std::none_of(ops.begin(), ops.end(), [](const auto& op) {
        return op.opcode() == "s_barrier" || op.opcode() == "s_setprio";
    }));
}

TEST_CASE("K1 reduction keeps A before B in the MFMA and drains the ordinary one-step loop",
          "[integration][k1][reduction-schedule]") {
    const auto front = front_bindings();
    const auto schedule = app::emit_k1_reduction_schedule(front, address_bindings());
    const program main{schedule.loop.main}, drain{schedule.no_load};
    const std::string acc = "acc[0:3]";
    const auto mac = main.next("v_mfma_f32_16x16x16_f16");
    check_op(main.ops.at(mac), "v_mfma_f32_16x16x16_f16", {acc, vgpr(6, 2), vgpr(10, 2), acc});
    const auto final_mac = drain.next("v_mfma_f32_16x16x16_f16");
    check_op(drain.ops.at(final_mac), "v_mfma_f32_16x16x16_f16", {acc, vgpr(6, 2), vgpr(10, 2), acc});
    CHECK(drain.label("label_GSU_3") == 0);
    CHECK(drain.label("label_OptNLL_End") == 0);
    CHECK(drain.label("label_toPGR1end_OrdNLL") == drain.ops.size());
    CHECK(drain.label("label_PrefetchGlobalLastIterEnd") == drain.ops.size());
    CHECK(std::none_of(drain.ops.begin(), drain.ops.end(), [](const auto& op) {
        return op.opcode().starts_with("buffer_load");
    }));
}

TEST_CASE("K1 prefix records the handoffs from address setup to prefetch and the unrolled reduction",
          "[integration][composition][k1][reduction-schedule]") {
    const auto front = front_bindings();
    const auto address = app::emit_k1_address_setup(front);
    const auto schedule = app::emit_k1_reduction_schedule(front, address);
    const auto layout = app::k1_reference_layout();

    std::ostringstream rendered;
    std::vector<app::k0_region> regions;
    app::k0_source source{rendered, &regions};
    app::append_k1_address_prefix(source, address, layout);
    app::append_k1_reduction_prefix(source, address, schedule);
    const auto text = rendered.str();
    const std::vector<std::string_view> expected{
        "prepad", "alpha_zero_guard", "begin_tile", "split_coordinates", "workgroup_mapping",
        "a_tile_addresses", "split_a_offset", "a_descriptor_and_b_tile", "split_b_offset",
        "b_descriptor_and_read_offsets", "read_increments", "full_step_count", "stagger_initialize",
        "initial_global_prefetch", "initial_advance", "end_tile", "shadow_init", "cd_descriptors",
        "workspace_descriptor", "reduction_prefetch_and_open_loop", "scheduled_main_loop_advance",
        "reduction_main_loop", "scheduled_no_load_advance", "reduction_no_load_and_optimized_guard",
    };
    std::vector<std::string_view> actual;
    std::size_t end = 0;
    for (const auto& region : regions) {
        CAPTURE(region.name);
        REQUIRE(region.begin == end);
        REQUIRE(region.end > region.begin);
        end = region.end;
        actual.push_back(region.name);
    }
    REQUIRE(actual == expected);
    CHECK(end == text.size());

    const auto prefetch = region_body(regions, text, "initial_global_prefetch");
    CHECK(prefetch.find("s_cbranch_scc1 label_ShadowInitStart") != std::string_view::npos);
    CHECK(prefetch.find("buffer_load_dwordx2") != std::string_view::npos);
    CHECK(prefetch.find("buffer_load_dwordx4") != std::string_view::npos);
    CHECK_FALSE(prefetch.find("s_setprio") != std::string_view::npos);
    CHECK(region_body(regions, text, "shadow_init").find("label_ShadowInitStart:") != std::string_view::npos);
    CHECK(region_body(regions, text, "workspace_descriptor").find("label_GSU_2:") != std::string_view::npos);
    CHECK(region_body(regions, text, "reduction_main_loop").find("v_mfma_f32_16x16x16_f16") != std::string_view::npos);
}
