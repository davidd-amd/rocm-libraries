// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k1-bindings.hpp"
#include "app/k1-front-bindings.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <tuple>

namespace {
namespace app=tensilelite::app;
namespace c=tensilelite::codegen;
using Catch::Matchers::Message;

constexpr c::register_operand sgpr(unsigned first, unsigned width=1) {
    return c::make_scalar_register_operand(c::register_index{first}, c::register_count{width});
}
constexpr c::register_operand vgpr(unsigned first, unsigned width=1) {
    return c::make_vector_register_operand(c::register_index{first}, c::register_count{width});
}
constexpr auto range(c::register_operand operand) {
    return std::tuple{operand.bank, operand.first, operand.width};
}
constexpr auto binding(c::register_name name) {
    return std::tuple_cat(std::tuple{name.name}, range(name.range));
}

constexpr c::register_name c_descriptor{"sgprSrdC", sgpr(20, 4)};
constexpr c::register_name d_descriptor{"sgprSrdD", sgpr(16, 4)};
constexpr c::register_name split_count{"sgprGSU", sgpr(46)};
} // namespace

TEST_CASE("K1 entry binds the grouped launch header and single-wave resource contract",
          "[isolated-unit][k1][entry-binding]") {
    const auto [field, name, offset]=GENERATE(table<std::size_t, std::string_view, unsigned>({
        {0, "Gemm info", 0}, {1, "kernel info0", 4}, {2, "kernel info1", 8}, {3, "numWG", 12},
    }));
    CAPTURE(name);
    const auto& inputs=app::k1_entry_inputs;
    CHECK(inputs.header[field].argument.name==name);
    CHECK(inputs.header[field].offset==offset);
    CHECK(inputs.preload.dwords==11);
    CHECK_FALSE(inputs.store_priority);
    CHECK(inputs.lds_bytes==6528);
    const auto& regs=app::k1_entry_registers;
    CHECK(binding(regs.serial)==binding(c::register_name{"vgprSerial", vgpr(27)}));
    CHECK(range(regs.incoming_serial)==range(vgpr(0)));
    CHECK(range(regs.workgroups.range)==range(sgpr(2, 3)));
}

TEST_CASE("K1 front binding selects distinct LDS layouts for A and B",
          "[isolated-unit][k1][index-binding]") {
    c::kernel_entry_bindings entry{};
    entry.serial={"vgprSerial", vgpr(27)};
    SECTION("The LDS read and write coordinates are set for one wave") {
        const auto base=GENERATE(24u, 106u);
        entry.inline_payload=sgpr(base, 22);
        const auto [inputs, registers]=app::bind_k1_front_indices(entry);
        CHECK(binding(inputs.serial)==binding(entry.serial));
        CHECK(range(inputs.free_sizes.range)==range(sgpr(base, 3)));
        CHECK(inputs.wave_size==64);
        CHECK(inputs.waves_per_axis==std::array{1u, 1u});
        CHECK(inputs.macro_tile[0].value==16);
        CHECK(inputs.macro_tile[1].value==16);
        CHECK(range(registers.read[0].range)==range(vgpr(26)));
        CHECK(range(registers.read[1].range)==range(vgpr(5)));
        CHECK(range(registers.write[0].range)==range(vgpr(3)));
        CHECK(range(registers.write[1].range)==range(vgpr(4)));
        const auto& [a, b]=inputs.layouts;
        CHECK(a.unroll_major);
        CHECK(a.base_bytes==0);
        CHECK(a.global_read_width==4);
        CHECK(a.wave_write_repeats==2);
        CHECK(a.pad_interval==128);
        CHECK(a.pad_bytes==8);
        CHECK_FALSE(b.unroll_major);
        CHECK(b.base_bytes==1152);
        CHECK(b.global_read_width==8);
        CHECK(b.wave_write_repeats==1);
        CHECK(b.pad_interval==128);
        CHECK(b.pad_bytes==32);
    }
    SECTION("An inline payload that runs past the prototype scalar bank cannot provide an M extent") {
        entry.inline_payload=sgpr(107, 22);
        REQUIRE_THROWS_MATCHES(app::bind_k1_front_indices(entry), std::invalid_argument,
            Message("prototype register bound"));
    }
}

TEST_CASE("K1 batch binding allocates two A offsets and one B offset in VGPRs",
          "[isolated-unit][k1][batch-binding]") {
    const auto regs=app::bind_k1_batch_registers();
    SECTION("The next emitter receives the lane offsets and unroll coordinates for each tensor") {
        const auto [tensor, descriptor, offset, tile, unroll]=
            GENERATE(table<unsigned, c::register_operand, c::register_operand, c::register_operand, c::register_operand>({
                {0, sgpr(48, 4), vgpr(0, 2), vgpr(12, 2), vgpr(15)},
                {1, sgpr(52, 4), vgpr(2), vgpr(14), vgpr(16)},
            }));
        CAPTURE(tensor);
        const auto& read=regs.reads[tensor];
        REQUIRE(read.vector_coordinates);
        CHECK(range(read.descriptor.range)==range(descriptor));
        CHECK(range(read.lane_offset.range)==range(offset));
        CHECK(range(read.vector_coordinates->tile)==range(tile));
        CHECK(range(read.vector_coordinates->unroll)==range(unroll));
        CHECK(read.scalar_offsets.name.empty());
    }
    SECTION("Edge and store scratch fit K1's 70 scalar register declaration") {
        REQUIRE(regs.vector_edge_scratch);
        CHECK(range(*regs.vector_edge_scratch)==range(vgpr(17)));
        CHECK(range(regs.vector_scratch)==range(vgpr(28)));
        CHECK(range(regs.store_scratch)==range(sgpr(66, 2)));
        CHECK(range(regs.store_coordinate)==range(sgpr(68)));
        CHECK(range(regs.store_guard)==range(sgpr(69)));
        CHECK(binding(regs.stores[0].descriptor)==binding(c_descriptor));
        CHECK(binding(regs.stores[1].descriptor)==binding(d_descriptor));
    }
}

TEST_CASE("K1 split traversal binds the decoded workgroup and the vector address policy",
          "[isolated-unit][k1][split-binding]") {
    const auto [group_base, stride_b]=GENERATE(table<unsigned, unsigned>({{2, 34}, {120, 126}}));
    CAPTURE(group_base, stride_b);
    const c::raw_grid raw{{}, {"group_m", sgpr(group_base)}, {"group_n", sgpr(group_base+1)}, {"batch", sgpr(group_base+2)}};
    c::kernel_entry_bindings entry{};
    entry.workgroups={"sgprWorkGroup0", sgpr(group_base, 3)};
    entry.gsu=split_count;
    entry.wgm={"wgm", sgpr(11)};
    entry.stagger={"stagger", sgpr(10)};
    const c::register_name tiles_x{"tiles_m", sgpr(14)}, tiles_y{"tiles_n", sgpr(15)};
    c::routed_argument_fields fields{};
    fields.k=sgpr(27);
    fields.stride_b=sgpr(stride_b, 2);
    c::batch_address_registers regs{};
    regs.split_offset=sgpr(16, 2);
    regs.stores[0].element_shift={"c_bytes", sgpr(8)};
    regs.stores[1].element_shift={"d_bytes", sgpr(9)};
    regs.reads[0].descriptor={"a", sgpr(48, 4)};
    regs.reads[1].descriptor={"b", sgpr(52, 4)};

    const auto plan=app::bind_k1_split_traversal(entry, fields, raw, tiles_x, tiles_y, regs);
    CHECK(binding(plan.coordinates.argument.packed)==binding(split_count));
    CHECK(plan.coordinates.argument.encoding==c::split_argument_encoding::version3);
    CHECK_FALSE(plan.coordinates.argument.adaptive_non_temporal);
    CHECK(binding(plan.coordinates.tiles_y)==binding(tiles_y));
    CHECK(binding(plan.coordinate_registers.normalized_y)==binding(raw.y));
    CHECK(binding(plan.coordinate_registers.element_shifts[1])==binding(regs.stores[1].element_shift));
    CHECK(binding(plan.mapping.packed_wgm)==binding(entry.wgm));
    CHECK(binding(plan.mapping.tiles_x)==binding(tiles_x));
    CHECK(binding(plan.batch.mapped_x)==binding(raw.x));
    CHECK(binding(plan.batch.mapped_y)==binding(raw.y));
    CHECK(binding(plan.batch.batch_index)==binding(raw.batch));
    CHECK(plan.batch.macro_tile_x==16);
    CHECK(plan.batch.macro_tile_y.value==16);
    // Four A halves and eight B halves must fit in the padding on each input.
    CHECK(plan.batch.prepad_bytes==std::array{8u, 16u});
    CHECK(plan.batch.pointer_array_without_offsets);
    CHECK(plan.batch.tile_step==std::array{8u, 0u});
    CHECK(plan.batch.edge_margin==std::array{0u, 8u});
    CHECK(range(plan.loop.size_k.range)==range(sgpr(27)));
    CHECK(range(plan.loop.stride_b.range)==range(sgpr(stride_b)));
    CHECK(plan.loop.depth_u==32);
    CHECK(plan.loop.input_element_bytes==2);
    CHECK(range(plan.loop_registers.offset)==range(sgpr(16, 2)));
    CHECK(binding(plan.stagger.packed)==binding(entry.stagger));
    CHECK(plan.stagger.prefetch_depth==2);
    CHECK(binding(plan.stagger.reads[1].descriptor)==binding(regs.reads[1].descriptor));
    CHECK(binding(plan.stagger.increments[1])==binding(c::register_name{"sgprGlobalReadIncsB", sgpr(65)}));
}

TEST_CASE("K1 workspace binding uses the C strides to describe FP32 split planes",
          "[isolated-unit][k1][workspace-binding]") {
    c::kernel_entry_bindings entry{};
    entry.inline_payload=sgpr(24, 22);
    c::routed_argument_fields fields{};
    fields.stride_d=sgpr(42, 2);
    const c::batch_tensor_names names{"sgprAddressC", "sgprStrideC1J", "sgprStrideCK"};
    const std::array<c::batch_store_registers, 2> stores{{
        {c_descriptor, {"sgprGSULog2BpeC", sgpr(8)}}, {d_descriptor, {"sgprGSULog2BpeD", sgpr(9)}}}};
    SECTION("The descriptors remain distinct and the C stride pair supplies both pitches") {
        const auto first=GENERATE(44u, 126u);
        fields.stride_c=sgpr(first, 2);
        const auto layout=app::bind_k1_workspace(entry, fields, names, stores);
        CHECK(binding(layout.c_descriptor)==binding(c_descriptor));
        CHECK(binding(layout.d_descriptor)==binding(d_descriptor));
        CHECK(range(layout.free_sizes.range)==range(sgpr(24, 3)));
        CHECK(binding(layout.stride_c_n)==binding(c::register_name{"sgprStrideC1J", sgpr(first)}));
        CHECK(binding(layout.stride_c_batch)==binding(c::register_name{"sgprStrideCK", sgpr(first+1)}));
        CHECK(layout.element_bytes==4);
        CHECK(layout.split_one=="label_GSU_2");
        CHECK(layout.retired_aliases==std::array<std::string_view, 2>{"sgprGSULog2BpeC", "sgprAddressC"});
    }
    SECTION("One scalar register cannot represent both strides") {
        fields.stride_c=sgpr(44);
        REQUIRE_THROWS_MATCHES(app::bind_k1_workspace(entry, fields, names, stores),
            std::out_of_range, Message("register component"));
    }
}

TEST_CASE("K1 reduction binding connects the live inputs to its one wave MFMA pipeline",
          "[isolated-unit][k1][reduction-binding]") {
    const auto [m, k, counter]=GENERATE(table<unsigned, unsigned, unsigned>({{24, 27, 12}, {125, 126, 127}}));
    CAPTURE(m, k, counter);
    c::routed_argument_fields fields{};
    fields.m=sgpr(m);
    fields.n=sgpr(25);
    fields.k=sgpr(k);
    fields.alpha=sgpr(36);
    fields.beta=sgpr(37);
    const c::mapped_tile mapped{{}, {"mapped_m", sgpr(2)}, {"mapped_n", sgpr(3)}, {"batch", sgpr(4)}};
    const c::register_name tiles_x{"tiles_m", sgpr(14)}, tiles_y{"tiles_n", sgpr(15)};
    const c::register_name remaining{"remaining", sgpr(counter)};
    std::array<c::batch_read_registers, 2> reads{};
    reads[0].descriptor={"a_desc", sgpr(48, 4)};
    reads[1].descriptor={"b_desc", sgpr(52, 4)};
    const auto loop=app::bind_k1_reduction_loop(fields, split_count, tiles_x, tiles_y, mapped, reads, remaining);
    CHECK(binding(loop.loop_counter)==binding(remaining));
    CHECK(binding(loop.gsu)==binding(split_count));
    CHECK(binding(loop.m)==binding(c::register_name{"sgprSizeI", sgpr(m)}));
    CHECK(binding(loop.k)==binding(c::register_name{"sgprSizesSum", sgpr(k)}));
    CHECK(binding(loop.beta)==binding(c::register_name{"sgprBeta", sgpr(37)}));
    CHECK(binding(loop.tile_count_y)==binding(tiles_y));
    CHECK(binding(loop.mapped_y)==binding(mapped.y));
    CHECK(binding(loop.reads[0].descriptor)==binding(reads[0].descriptor));
    CHECK(binding(loop.reads[1].descriptor)==binding(reads[1].descriptor));
    CHECK(range(loop.staging[0].range)==range(vgpr(18, 4)));
    CHECK(range(loop.staging[1].range)==range(vgpr(22, 4)));
    CHECK(range(loop.operands[0].a.range)==range(vgpr(6, 2)));
    CHECK(range(loop.operands[1].b_high.range)==range(vgpr(16, 2)));
    CHECK(loop.matrix_order==c::matrix_layout_order::ab);
    CHECK(loop.mfma==c::mfma_shape{16, 16, 16, 1});
    CHECK(loop.tile==std::array{16u, 16u});
    CHECK(loop.workgroup_threads==64);
    CHECK_FALSE(loop.emit_priority);
}

TEST_CASE("K1 prefetch uses the same backing registers and LDS geometry as the main loop",
          "[isolated-unit][k1][prefetch-binding]") {
    c::reduction_main_loop_registers loop{};
    SECTION("Prefetch retains the two pipeline phases and the current loop count") {
        loop.staging[0]={"a_payload", vgpr(18, 4)};
        loop.loop_counter={"remaining", sgpr(31)};
        loop.operands[0]={{"a0", vgpr(6, 2)}, {"b0", vgpr(10, 2)}, {"high0", vgpr(14, 2)}};
        loop.operands[1]={{"a1", vgpr(8, 2)}, {"b1", vgpr(12, 2)}, {"high1", vgpr(16, 2)}};
        const auto regs=app::bind_k1_prefetch_registers(loop);
        CHECK(binding(regs.full_steps)==binding(loop.loop_counter));
        CHECK(binding(regs.staging[0])==binding(loop.staging[0]));
        CHECK(binding(regs.a_values[0])==binding(c::register_name{"a0", vgpr(6, 2)}));
        CHECK(binding(regs.b_values[1])==binding(c::register_name{"b1", vgpr(12, 2)}));
        CHECK(binding(regs.b_high[0])==binding(c::register_name{"high0", vgpr(14, 2)}));
        CHECK(binding(regs.b_high[1])==binding(c::register_name{"high1", vgpr(16, 2)}));
        CHECK(range(regs.branch_pc)==range(sgpr(66, 2)));
        CHECK(range(regs.branch_offset)==range(sgpr(68)));
    }
    SECTION("Both LDS tensors preserve their strides in elements and bytes") {
        loop.local_reads={{16, 256}, {32, 640}, 32, {16, 16}};
        loop.local_write_pitch={544, 0};
        loop.buffer_select_bit=0x1000;
        loop.workgroup_threads=64;
        loop.emit_priority=false;
        const auto layout=app::bind_k1_prefetch_layout(loop);
        CHECK(layout.step_elements==std::array{16u, 256u});
        CHECK(layout.second_read_base==std::array{32u, 640u});
        CHECK(layout.local_write_pitch==std::array{544u, 0u});
        CHECK(layout.b_read_pitch==32);
        CHECK(layout.tile==std::array{16u, 16u});
        CHECK(layout.buffer_select_bit==0x1000);
        CHECK(layout.workgroup_threads==64);
        CHECK_FALSE(layout.emit_priority);
    }
}

TEST_CASE("K1 output binding validates descriptor aliases before starting emission",
          "[isolated-unit][k1][output-binding]") {
    constexpr c::accumulator_range accumulators{0, 4};
    SECTION("The C and D descriptors are kept in order and the epilogue reads the captured ABI") {
        const auto setup=app::bind_k1_output(c_descriptor, d_descriptor, split_count, accumulators);
        CHECK(binding(setup.store_descriptors[0])==binding(c_descriptor));
        CHECK(binding(setup.store_descriptors[1])==binding(d_descriptor));
        CHECK(setup.accumulators.first==0);
        CHECK(setup.accumulators.width==4);
        CHECK(range(setup.lanes.n)==range(vgpr(1)));
        CHECK(binding(setup.epilogue.scale)==binding(c::register_name{"sgprAddressScaleAlphaVec", sgpr(48, 2)}));
        CHECK(binding(setup.epilogue.bias)==binding(c::register_name{"sgprAddressBias", sgpr(50, 2)}));
        CHECK(range(setup.epilogue.activation_type.range)==range(sgpr(56)));
    }
    SECTION("An unrelated descriptor, wrong bank or wrong C register range is rejected") {
        const auto [c_srd, d_srd, gsu]=GENERATE(table<c::register_name, c::register_name, c::register_name>({
            {{"wrongC", sgpr(20, 4)}, d_descriptor, split_count},
            {{"sgprSrdC", vgpr(20, 4)}, d_descriptor, split_count},
            {{"sgprSrdC", sgpr(24, 4)}, d_descriptor, split_count},
            {{"sgprSrdC", sgpr(20, 2)}, d_descriptor, split_count},
            {c_descriptor, {"wrongD", sgpr(16, 4)}, split_count},
            {c_descriptor, d_descriptor, {"wrongGSU", sgpr(46)}},
        }));
        REQUIRE_THROWS_MATCHES(app::bind_k1_output(c_srd, d_srd, gsu, accumulators),
            std::invalid_argument, Message("K1 output descriptor bindings"));
    }
}

TEST_CASE("K1 store binding retains the relocated LDS planes and packed alpha-beta pair",
          "[isolated-unit][k1][store-binding]") {
    const c::output_lanes lanes{vgpr(0), vgpr(1), vgpr(2), vgpr(3)};
    const auto [lds, accumulators]=GENERATE(table<c::output_lds_offsets, c::accumulator_range>({
        {{0, 256, 1280}, {0, 4}}, {{16, 512, 4096}, {124, 4}},
    }));
    const auto params=app::k1_output_inputs(lanes, lds, accumulators);
    CHECK(params.lds.bias==lds.bias);
    CHECK(params.lds.scale==lds.scale);
    CHECK(params.lds.base==lds.base);
    CHECK(params.accumulators.first==accumulators.first);
    CHECK(params.accumulators.width==4);
    CHECK(range(params.lanes.c_row)==range(vgpr(2)));
    CHECK(range(params.lanes.d_row)==range(vgpr(3)));
    CHECK(params.tile==std::array{16u, 16u});
    CHECK(binding(params.srd_c)==binding(c_descriptor));
    CHECK(binding(params.remap.srd_d)==binding(d_descriptor));
    CHECK(range(params.alpha.range)==range(sgpr(36, 2)));
    CHECK(range(params.beta.range)==range(sgpr(37)));
    CHECK(range(params.values.range)==range(vgpr(0, 44)));
}
