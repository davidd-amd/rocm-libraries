// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "app/k0-front.hpp"
#include "app/k0-output-setup.hpp"
#include "app/k0-workspace.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {

namespace app = tensilelite::app;
namespace c = tensilelite::codegen;
using Catch::Matchers::Message;

constexpr c::register_operand scalar(unsigned first, unsigned width = 1)
{
    return c::make_scalar_register_operand(c::register_index{first}, c::register_count{width});
}

constexpr c::register_operand vector(unsigned first, unsigned width = 1)
{
    return c::make_vector_register_operand(c::register_index{first}, c::register_count{width});
}

void check_register(c::register_operand actual, c::register_operand expected)
{
    CHECK(actual.bank == expected.bank);
    CHECK(actual.first == expected.first);
    CHECK(actual.width == expected.width);
}

void check_alias(c::register_name actual, c::register_name expected)
{
    CHECK(actual.name == expected.name);
    check_register(actual.range, expected.range);
}

// The bindings start after entry and argument routing. None of the tests
// needs to emit either stage to supply those inputs.
constexpr c::kernel_entry_bindings entry{
    {"Kernarg", scalar(0, 2)}, {"Workgroups", scalar(2, 3)}, {"Mapping", scalar(11)},
    {"PackedStagger", scalar(10)}, {"PackedSplit", scalar(46)}, {"ArgumentType", scalar(5)},
    {"Serial", vector(26)}, scalar(20), scalar(21), scalar(23), scalar(60, 22),
};

constexpr c::routed_arguments route{
    {}, c::argument_form::inline_arguments,
    {
        .m = scalar(24), .n = scalar(25), .batch = scalar(26), .k = scalar(27),
        .a = scalar(28, 2), .b = scalar(30, 2), .c = scalar(40, 2), .d = scalar(38, 2),
        .stride_a = scalar(32, 2), .stride_b = scalar(34, 2),
        .stride_c = scalar(44, 2), .stride_d = scalar(42, 2),
        .alpha = scalar(36), .beta = scalar(37),
    },
    std::nullopt, std::nullopt,
};

constexpr c::raw_grid raw{{}, {"DecodedX", scalar(2)}, {"DecodedY", scalar(3)},
                         {"DecodedBatch", scalar(4)}};
constexpr c::register_name tiles_x{"TilesM", scalar(14)}, tiles_y{"TilesN", scalar(15)};
constexpr c::register_name free_sizes{"FreeSizes", scalar(24, 3)};

constexpr std::array reads{
    c::batch_read_registers{{"ReadA", scalar(48, 4)}, {"LimitA", scalar(56, 2)},
                            {"LaneA", vector(0)}, {"OffsetsA", scalar(66, 3)},
                            vector(6), vector(7)},
    c::batch_read_registers{{"ReadB", scalar(52, 4)}, {"LimitB", scalar(58, 2)},
                            {"LaneB", vector(1)}, {"OffsetsB", scalar(69, 3)},
                            vector(8), vector(9)},
};
constexpr std::array stores{
    c::batch_store_registers{{"StoreC", scalar(20, 4)}, {"ShiftC", scalar(8)}},
    c::batch_store_registers{{"StoreD", scalar(16, 4)}, {"ShiftD", scalar(9)}},
};
constexpr c::batch_address_registers batch_registers{
    scalar(16, 2), scalar(18, 2), scalar(20), vector(12), scalar(72, 2), scalar(74), scalar(75),
    reads, stores,
};

constexpr auto batch = [] {
    c::batch_address_inputs inputs{};
    inputs.extent_aliases = {"Rows", "Columns", "Reduction"};
    inputs.tensors = {{{"InputA", "LeadingA", "BatchA"}, {"InputB", "LeadingB", "BatchB"},
                       {"InputC", "LeadingC", "BatchC"}, {"OutputD", "LeadingD", "BatchD"}}};
    inputs.buffer_oob = {"OutOfBounds", 0xfffff000};
    inputs.srd_control = {"Flags", 0x20000};
    return inputs;
}();

constexpr auto traversal = [] {
    app::k0_split_traversal split{};
    split.partition.coordinates.index_pair = {"SplitIndex", scalar(6, 2)};
    split.partition.coordinates.argument = {entry.gsu, c::split_argument_encoding::version3, false};
    split.partition.mapped = {{}, raw.x, raw.y, raw.batch};
    split.partition.loop.increments = {{{"StepA", scalar(64)}, {"StepB", scalar(65)}}};
    split.partition.stagger.wrap_target = {"WrapAt", scalar(47)};
    split.addresses.reads = reads;
    split.addresses.stores = stores;
    split.reduction.accumulators = {0, 4};
    return split;
}();

const c::reference_alias& find_alias(const c::kernel_assembly& assembly, std::string_view name)
{
    const auto has_name = [name](const auto& section) {
        const auto* alias = std::get_if<c::reference_alias>(&section);
        return alias && alias->name == name;
    };
    REQUIRE(std::ranges::count_if(assembly.sections, has_name) == 1);
    return std::get<c::reference_alias>(*std::ranges::find_if(assembly.sections, has_name));
}

TEST_CASE("K0 split binding preserves the decoded grid for local mapping and batch addressing",
          "[isolated-unit][k0-lowering]")
{
    const auto bindings = app::bind_k0_split_traversal(entry, route, raw, tiles_x, tiles_y,
                                                       batch_registers);
    SECTION("The normalizer uses version 3 GSU and divides by the N tile count")
    {
        check_alias(bindings.coordinates.tiles_y, tiles_y);
        check_alias(bindings.coordinates.argument.packed, entry.gsu);
        CHECK(bindings.coordinates.argument.encoding == c::split_argument_encoding::version3);
        CHECK_FALSE(bindings.coordinates.argument.adaptive_non_temporal);
        check_alias(bindings.coordinate_registers.normalized_y, raw.y);
        check_register(bindings.coordinate_registers.index_pair.range, scalar(6, 2));
        check_alias(bindings.coordinate_registers.element_shifts[0], stores[0].element_shift);
        check_alias(bindings.coordinate_registers.element_shifts[1], stores[1].element_shift);
    }
    SECTION("Mapping keeps X and Y in their decoded registers and leaves the batch unchanged")
    {
        check_alias(bindings.mapping.packed_wgm, entry.wgm);
        check_alias(bindings.mapping.tiles_x, tiles_x);
        check_alias(bindings.mapping.tiles_y, tiles_y);
        check_alias(bindings.map_registers.mapped_x, raw.x);
        check_alias(bindings.map_registers.mapped_y, raw.y);
        check_alias(bindings.batch.mapped_x, raw.x);
        check_alias(bindings.batch.mapped_y, raw.y);
        check_alias(bindings.batch.batch_index, raw.batch);
    }
}

TEST_CASE("K0 split and stagger bindings follow the selected tile and source profile",
          "[isolated-unit][k0-lowering]")
{
    auto config = app::ordinary_gfx950;
    const auto n = GENERATE(16u, 32u);
    CAPTURE(n);
    config.tile[1] = n;
    config.wave_group[1] = n / 16;
    config.workgroup.x = n;
    const auto profile = GENERATE(app::k0_source_profile::historical, app::k0_source_profile::product);
    const bool product = profile == app::k0_source_profile::product;
    const auto bindings = app::bind_k0_split_traversal(entry, route, raw, tiles_x, tiles_y,
                                                       batch_registers, config, profile);

    SECTION("The source profile selects division and packed argument handling")
    {
        CHECK(bindings.coordinates.argument.arithmetic
              == (product ? c::uniform_division::full_width_u32 : c::uniform_division::historical_f32));
        CHECK(bindings.batch.store_init_split_encoding
              == (product ? c::split_argument_encoding::version3 : c::split_argument_encoding::version2));
        CHECK(bindings.batch.argument_type_bits
              == (product ? c::argument_type_bit_layout::internal_flags
                          : c::argument_type_bit_layout::tdm_wave_id));
        CHECK(bindings.stagger.decode
              == (product ? c::stagger_decode::preserve_packed : c::stagger_decode::historical_in_place));
    }
    SECTION("A shorter N tile uses twice as many A reads per lane and keeps B's step")
    {
        CHECK(bindings.batch.macro_tile_x == 32);
        CHECK(bindings.batch.macro_tile_y.value == n);
        CHECK(bindings.batch.scalar_offset_steps == std::array{n == 16 ? 4u : 8u, 8u});
        // The tail divide begins after the first six temporary VGPRs and
        // every A/B read offset. Four more A reads move its pair up by four.
        check_register(bindings.loop_registers.tail_division, vector(n == 16 ? 18 : 14, 2));
        check_register(bindings.loop_registers.tail_scratch, scalar(n == 16 ? 76 : 72, 3));
        check_register(bindings.stagger_registers.loop_scratch, scalar(n == 16 ? 76 : 72, 2));
    }
    SECTION("Split offsets use B's element stride and stagger reuses the same increments")
    {
        check_register(bindings.loop.size_k.range, route.fields.k);
        check_alias(bindings.loop.stride_b, {"sgprStrideBL", scalar(34)});
        CHECK(bindings.loop.depth_u == 32);
        CHECK(bindings.loop.input_element_bytes == 2);
        check_register(bindings.loop_registers.offset, batch_registers.split_offset);
        check_alias(bindings.stagger.packed, entry.stagger);
        check_alias(bindings.stagger.tiles_x, tiles_x);
        check_alias(bindings.stagger.increments[0], bindings.loop_registers.increments[0]);
        check_alias(bindings.stagger.increments[1], bindings.loop_registers.increments[1]);
        check_alias(bindings.stagger.reads[0].descriptor, reads[0].descriptor);
        check_alias(bindings.stagger.reads[1].shadow_limit, reads[1].shadow_limit);
        CHECK(bindings.stagger.prefetch_depth == 2);
    }
}

TEST_CASE("K0 split binding rejects a tile outside its ordinary reduction geometry",
          "[isolated-unit][k0-lowering]")
{
    auto config = app::ordinary_gfx950;
    config.tile[1] = GENERATE(0u, 15u, 17u, 33u);
    REQUIRE_THROWS_MATCHES(app::bind_k0_split_traversal(entry, route, raw, tiles_x, tiles_y,
                                                      batch_registers, config),
                           std::invalid_argument, Message("unsupported ordinary reduction geometry"));
}

TEST_CASE("K0 output setup binds ordinary and optimized exits to the same routed stores",
          "[isolated-unit][k0-lowering]")
{
    auto inputs = batch;
    inputs.argument_type_bits = c::argument_type_bit_layout::internal_flags;
    const auto bindings = app::bind_k0_output_setup(entry, route, traversal, inputs);
    const auto& ordinary = bindings.ordinary;
    const auto& optimized = bindings.optimized;
    SECTION("The epilogue reads its own argument ABI and keeps the C and D strides distinct")
    {
        check_alias(ordinary.argument_base, entry.argument_base);
        check_alias(ordinary.argument_type, entry.arg_type);
        check_alias(ordinary.packed_gsu, entry.gsu);
        check_alias(ordinary.coordinates.stride_c, {"LeadingC", scalar(44)});
        check_alias(ordinary.coordinates.stride_d, {"LeadingD", scalar(42)});
        check_alias(bindings.stores.stride_d, ordinary.coordinates.stride_d);
        check_alias(ordinary.store_descriptors[0], stores[0].descriptor);
        check_alias(optimized.store_descriptors[1], stores[1].descriptor);
        CHECK(ordinary.split_encoding == c::split_argument_encoding::version3);
        CHECK(optimized.argument_type_bits == c::argument_type_bit_layout::internal_flags);
        CHECK(ordinary.loads.ordinary[0].offset == 88);
        CHECK(ordinary.loads.ordinary[0].bytes == 32);
        CHECK(optimized.loads.external[3].offset == 192);
        CHECK(optimized.loads.external[3].bytes == 4);
    }
    SECTION("The ordinary split join and optimized no-load exit have separate branch targets")
    {
        CHECK(ordinary.labels.split_join == "label_GSU_4");
        CHECK(ordinary.labels.summation_end == "label_Summation_End_7");
        CHECK(optimized.labels.summation_end == "label_Summation_End_OptNLL");
        CHECK(ordinary.labels.external != optimized.labels.external);
        CHECK(bindings.ordinary_staging.labels.done != bindings.optimized_staging.labels.done);
        CHECK(std::ranges::find(ordinary.retired_read_aliases, reads[0].descriptor.name)
              != ordinary.retired_read_aliases.end());
        CHECK(std::ranges::find(ordinary.retired_read_aliases, traversal.partition.loop.increments[1].name)
              != ordinary.retired_read_aliases.end());
        CHECK(std::ranges::find(ordinary.retired_read_aliases, stores[1].descriptor.name)
              == ordinary.retired_read_aliases.end());
    }
}

TEST_CASE("K0 bias and scale planes follow workgroup size and need a barrier across waves",
          "[isolated-unit][k0-lowering]")
{
    const auto [threads, plane_bytes, barrier] = GENERATE(table<unsigned, unsigned, bool>({
        {64, 256, false}, {128, 512, true}, {256, 1024, true},
    }));
    CAPTURE(threads);
    auto config = app::ordinary_gfx950;
    config.workgroup.x = threads / 8;
    config.epilogue_lds_base = 4096;
    const auto bindings = app::bind_k0_output_setup(entry, route, traversal, batch, config);
    CHECK(bindings.ordinary_staging.lds.bias == 0);
    CHECK(bindings.ordinary_staging.lds.scale == plane_bytes);
    CHECK(bindings.ordinary_staging.lds.base == 4096);
    CHECK(bindings.ordinary_staging.workgroup_barrier == barrier);
    CHECK(bindings.optimized_staging.lds.scale == plane_bytes);
    CHECK(bindings.optimized_staging.workgroup_barrier == barrier);
    check_alias(bindings.optimized_staging.batch, raw.batch);
    check_alias(bindings.optimized_staging.size_m, {"Rows", scalar(24)});
}

TEST_CASE("K0 workspace binds partials to the C layout and keeps the final D stride separate",
          "[isolated-unit][k0-lowering]")
{
    const auto n = GENERATE(16u, 32u);
    const std::array tile{32u, n};
    constexpr c::output_lanes lanes{vector(0), vector(1), vector(2), vector(3)};
    const auto bindings = n == 32
        ? app::bind_k0_workspace(traversal, route, batch, tiles_x, tiles_y, free_sizes, lanes)
        : app::bind_k0_workspace(traversal, route, batch, tiles_x, tiles_y, free_sizes, lanes, tile);
    SECTION("Split partials use the chosen coordinate, index, stride and FP32 size")
    {
        check_alias(bindings.partition.packed_gsu, entry.gsu);
        check_alias(bindings.partition.index_pair, {"SplitIndex", scalar(6, 2)});
        check_alias(bindings.partition.x, raw.x);
        check_alias(bindings.partition.y, raw.y);
        check_alias(bindings.partition.batch, raw.batch);
        check_alias(bindings.layout.free_sizes, free_sizes);
        check_alias(bindings.layout.c_descriptor, stores[0].descriptor);
        check_alias(bindings.layout.d_descriptor, stores[1].descriptor);
        check_alias(bindings.layout.stride_c_n, {"LeadingC", scalar(44)});
        check_alias(bindings.layout.stride_c_batch, {"BatchC", scalar(45)});
        CHECK(bindings.layout.element_bytes == 4);
    }
    SECTION("The store uses the two bounds and retains each lane's separate C and D row")
    {
        check_alias(bindings.stores.m, {"Rows", scalar(24)});
        check_alias(bindings.stores.n, {"Columns", scalar(25)});
        check_alias(bindings.stores.tiles_x, tiles_x);
        check_alias(bindings.stores.tiles_y, tiles_y);
        check_alias(bindings.stores.stride_c_n, bindings.layout.stride_c_n);
        check_alias(bindings.stores.stride_d_n, {"LeadingD", scalar(42)});
        CHECK(bindings.stores.tile == std::array{32u, n});
        CHECK(bindings.stores.buffer_oob.value == 0xfffff000);
        check_register(bindings.registers.lane.c_row, lanes.c_row);
        check_register(bindings.registers.lane.d_row, lanes.d_row);
    }
}

TEST_CASE("K0 ordinary routing decodes the entry payload and defers offsets only for pointer arrays",
          "[isolated-unit][k0-lowering]")
{
    const auto [form, first_word] = GENERATE(table<c::argument_form, unsigned>({
        {c::argument_form::inline_arguments, 0},
        {c::argument_form::pointer_array, 106},  // Last full payload in the register bank.
    }));
    const auto routed_at = [first_word] {
        auto bindings = entry;
        bindings.inline_payload = scalar(first_word, 22);
        return bindings;
    }();
    const auto args = app::k0_ordinary_routed_arguments(routed_at, form);
    CHECK(args.form == form);
    CHECK_FALSE(args.grouped);
    check_register(args.fields.m, scalar(first_word));
    check_register(args.fields.k, scalar(first_word + 3));
    check_register(args.fields.a, scalar(first_word + 4, 2));
    check_register(args.fields.d, scalar(first_word + 14, 2));
    check_register(args.fields.c, scalar(first_word + 16, 2));
    check_register(args.fields.stride_d, scalar(first_word + 18, 2));
    check_register(args.fields.stride_c, scalar(first_word + 20, 2));
    if (form == c::argument_form::inline_arguments)
    {
        CHECK_FALSE(args.pointer_array_offsets);
    }
    else
    {
        REQUIRE(args.pointer_array_offsets);
        const auto& offsets = *args.pointer_array_offsets;
        check_alias(offsets.argument_base, entry.argument_base);
        // Kernarg has already advanced past the 16-byte header. Offsets
        // begin at absolute byte 140 and hold one 64-bit value per tensor.
        CHECK(offsets.d.offset == 124);
        CHECK(offsets.c.offset == 132);
        CHECK(offsets.a.offset == 140);
        CHECK(offsets.b.offset == 148);
        CHECK(offsets.d.argument.type == c::argument_type::u64);
    }
}

TEST_CASE("K0 ordinary routing rejects grouped forms and malformed inline payloads",
          "[isolated-unit][k0-lowering]")
{
    auto bindings = entry;
    auto form = c::argument_form::inline_arguments;
    const char* diagnostic = nullptr;
    SECTION("A grouped form must use its own record")
    {
        form = GENERATE(c::argument_form::grouped_packed, c::argument_form::external);
        diagnostic = "expected an ordinary launch argument form";
    }
    SECTION("All 22 words must be present")
    {
        bindings.inline_payload = scalar(24, 21);
        diagnostic = "kernel entry scalar binding";
    }
    SECTION("The entire payload must fit in the register bank")
    {
        bindings.inline_payload = scalar(107, 22);
        diagnostic = "prototype register bound";
    }
    REQUIRE_THROWS_MATCHES(app::k0_ordinary_routed_arguments(bindings, form), std::invalid_argument,
                           Message(diagnostic));
}

TEST_CASE("K0 batch declarations keep tensor pointers, strides and descriptor roles distinct",
          "[isolated-unit][k0-lowering]")
{
    auto args = route;
    const bool pointer_array = GENERATE(false, true);
    if (pointer_array)
        args.pointer_array_offsets = c::pointer_array_offset_table{entry.argument_base, {}, {}, {}, {}};
    auto inputs = batch;
    inputs.arg_type = entry.arg_type;
    inputs.gsu = entry.gsu;
    inputs.mapped_x = raw.x;
    inputs.mapped_y = raw.y;
    inputs.batch_index = raw.batch;
    inputs.reduction_guard_alias = "EffectiveReduction";
    inputs.unit_strides = {{{"UnitA", 1}, {"UnitB", 1}}};
    inputs.macro_tile_y = {"TileN", 16};
    inputs.buffer_limit = {"Limit", 0xffffffff};
    const auto aliases = app::k0_batch_aliases(args, inputs, batch_registers);

    SECTION("Every tensor declares its own pointer and both stride words")
    {
        const auto [pointer_name, pointer, stride_name, leading, batch_name, batch_stride] =
            GENERATE(table<std::string_view, unsigned, std::string_view, unsigned, std::string_view, unsigned>({
                {"InputA", 28, "LeadingA", 32, "BatchA", 33},
                {"InputB", 30, "LeadingB", 34, "BatchB", 35},
                {"InputC", 40, "LeadingC", 44, "BatchC", 45},
                {"OutputD", 38, "LeadingD", 42, "BatchD", 43},
            }));
        check_register(std::get<c::register_operand>(find_alias(aliases, pointer_name).assignment),
                       scalar(pointer, 2));
        check_register(std::get<c::register_operand>(find_alias(aliases, stride_name).assignment),
                       scalar(leading));
        check_register(std::get<c::register_operand>(find_alias(aliases, batch_name).assignment),
                       scalar(batch_stride));
    }
    SECTION("Register declarations preserve the reduction guard and buffer descriptor limits")
    {
        check_register(std::get<c::register_operand>(find_alias(aliases, "EffectiveReduction").assignment),
                       route.fields.k);
        check_register(std::get<c::register_operand>(find_alias(aliases, "StoreC").assignment),
                       stores[0].descriptor.range);
        check_register(std::get<c::register_operand>(find_alias(aliases, "OffsetsB").assignment),
                       reads[1].scalar_offsets.range);
        CHECK(std::get<c::reference_integer>(find_alias(aliases, "TileN").assignment).value == 16);
        CHECK(std::get<c::reference_integer>(find_alias(aliases, "Limit").assignment).value == 0xffffffff);
        CHECK(std::get<c::reference_integer>(find_alias(aliases, "OutOfBounds").assignment).value == 0xfffff000);
    }
    SECTION("Only pointer arrays need the live kernarg base after routing")
    {
        const auto found = std::ranges::count_if(aliases.sections, [](const auto& section) {
            const auto* alias = std::get_if<c::reference_alias>(&section);
            return alias && alias->name == entry.argument_base.name;
        });
        CHECK(found == (pointer_array ? 1 : 0));
        if (pointer_array)
            check_register(std::get<c::register_operand>(
                               find_alias(aliases, entry.argument_base.name).assignment),
                           entry.argument_base.range);
    }
}

TEST_CASE("K0 reduction uses one LDS and staging layout across prefetch, main loop and tail",
          "[isolated-unit][k0-lowering]")
{
    const auto [n, a_loads, scratch, b_second, buffer_select, a_pitch, b_pitch] =
        GENERATE(table<unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned>({
            {16, 8, 76, 576, 4096, 272, 288},
            {32, 4, 72, 1152, 8192, 544, 576},
        }));
    CAPTURE(n);
    auto config = app::ordinary_gfx950;
    config.tile[1] = n;
    config.wave_group[1] = n / 16;
    config.workgroup.x = n;
    auto tensor_reads = reads;
    tensor_reads[0].scalar_offsets.range = scalar(66, a_loads - 1);
    tensor_reads[1].scalar_offsets.range = scalar(65 + a_loads, 3);
    // Distinct current and saved loop counters are passed by the split path.
    constexpr c::register_name remaining{"Remaining", scalar(12)}, saved{"Saved", scalar(13)};
    constexpr c::accumulator_range acc{4, 4};
    const auto b = app::bind_k0_reduction(entry, route, tensor_reads, acc, remaining, saved, config);
    SECTION("The SGPR offsets and VGPR staging width follow A and B's load counts")
    {
        check_register(b.prefetch.staging[0].range, vector(18, a_loads));
        check_register(b.prefetch.staging[1].range, vector(18 + a_loads, 4));
        check_alias(b.loop.staging[1], b.prefetch.staging[1]);
        check_alias(b.loop.reads[0].scalar_offsets, tensor_reads[0].scalar_offsets);
        check_alias(b.tail.reads[1].scalar_offsets, tensor_reads[1].scalar_offsets);
        check_register(b.prefetch.branch_pc, scalar(scratch, 2));
        check_register(b.tail.mask, scalar(scratch, 2));
        check_register(b.tail.shift, scalar(scratch + 2));
    }
    SECTION("All three phases agree on the start of the second LDS buffer")
    {
        CHECK(b.prefetch_layout.second_read_base == std::array{32u, b_second});
        CHECK(b.prefetch_layout.buffer_select_bit == buffer_select);
        CHECK(b.loop.buffer_select_bit == buffer_select);
        CHECK(b.tail_layout.buffer_select_bit == buffer_select);
        CHECK(b.prefetch_layout.local_write_pitch == std::array{a_pitch, b_pitch});
        CHECK(b.loop.local_write_pitch == std::array{a_pitch, b_pitch});
        CHECK(b.tail_layout.local_write_pitch == std::array{a_pitch, b_pitch});
        check_alias(b.tail.local_read[0], b.loop.read_address[0]);
        check_alias(b.prefetch.local_write[1], b.loop.write_address[1]);
    }
    SECTION("The active count and the original count retain separate roles after the no-load loop")
    {
        check_alias(b.prefetch.full_steps, remaining);
        check_alias(b.loop.loop_counter, remaining);
        check_alias(b.tail.loop_counter, remaining);
        check_alias(b.tail.original_loop_counter, saved);
        check_alias(b.tail.size_l, {"sgprSizeL", route.fields.k});
        CHECK(b.tail.accumulator.first == 4);
        CHECK(b.tail.accumulator.width == 4);
        CHECK(b.loop.matrix_order == c::matrix_layout_order::ba);
    }
}

TEST_CASE("K0 reduction aliases retain the symbolic operands used by the prefetch and tail",
          "[isolated-unit][k0-lowering]")
{
    const auto b = app::bind_k0_reduction(entry, route, reads, {0, 4});
    const auto aliases = app::k0_reduction_aliases(b);
    check_register(std::get<c::register_operand>(find_alias(aliases, "sgprSizesSum").assignment),
                   scalar(27));
    check_register(std::get<c::register_operand>(find_alias(aliases, "sgprSizeL").assignment),
                   scalar(27));
    check_register(std::get<c::register_operand>(find_alias(aliases, "vgprValuB_X1_I0_D1").assignment),
                   vector(16, 2));
    check_register(std::get<c::register_operand>(find_alias(aliases, "vgprLocalWriteAddrB").assignment),
                   vector(3));
    check_register(std::get<c::register_operand>(find_alias(aliases, "OffsetsA").assignment),
                   scalar(66, 3));
    CHECK(std::get<c::reference_integer>(find_alias(aliases, "MT0").assignment).value == 32);
    CHECK(std::get<c::reference_integer>(find_alias(aliases, "MT1").assignment).value == 32);
}

TEST_CASE("K0 front uses compatible arithmetic for tile counting and grid decoding",
          "[isolated-unit][k0-lowering]")
{
    auto entered = entry;
    entered.workgroups.range = scalar(60, 3);
    c::reduction_index_inputs inputs{};
    inputs.free_sizes = free_sizes;
    c::reduction_index_registers index_registers{};
    index_registers.tile_count = {tiles_x, tiles_y};
    const auto [profile, tile_count, divide] =
        GENERATE(table<app::k0_source_profile, c::static_tile_count, c::uniform_division>({
            {app::k0_source_profile::historical, c::static_tile_count::historical_f32,
             c::uniform_division::historical_f32},
            {app::k0_source_profile::product, c::static_tile_count::scalar_pow2,
             c::uniform_division::full_width_u32},
        }));
    const auto b = app::bind_k0_front_grid(entered, inputs, index_registers, profile);
    CHECK(b.indices.tile_count == tile_count);
    CHECK(b.grid.arithmetic == divide);
    check_alias(b.indices.free_sizes, free_sizes);
    check_alias(b.grid.flattened, {"sgprWorkGroup0", scalar(60)});
    check_alias(b.grid.tiles_x, tiles_x);
    check_alias(b.grid.tiles_y, tiles_y);
    check_alias(b.grid.packed_gsu, entered.gsu);
    // Remapping must update the very same flattened ID the decoder reads.
    check_alias(b.xcc.flattened, b.grid.flattened);
    check_alias(b.registers.raw_x, b.grid.flattened);
    check_register(b.registers.raw_y.range, scalar(61));
    check_register(b.registers.batch.range, scalar(62));
    check_alias(b.xcc.packed_wgm, entered.wgm);
    check_register(b.xcc.workgroup_count, entered.workgroup_count);
}

TEST_CASE("K0 front puts entry serial after staging and agrees with the launch descriptor",
          "[isolated-unit][k0-lowering]")
{
    auto config = app::ordinary_gfx950;
    constexpr auto symbol = "k0_narrow";
    SECTION("Narrowing N increases A's staging range by four registers")
    {
        config.tile[1] = 16;
        config.workgroup.x = 16;
        config.wave_group[1] = 1;
        config.lds_bytes = 7424;
        const auto b = app::bind_k0_front_entry(config, symbol);
        check_register(b.registers.serial.range, vector(30));
        CHECK(b.descriptor.symbol == symbol);
        CHECK(b.descriptor.max_workgroup_size == 128);
        CHECK(b.descriptor.group_segment_bytes == 7424);
        CHECK(b.inputs.lds_bytes == b.descriptor.group_segment_bytes);
        CHECK(b.inputs.preload.hardware_entry_offset == 256);
    }
    SECTION("The gfx942 replay uses its own target in the launch descriptor") {
        constexpr c::amdgpu_target target{"gfx942"};
        config.registers = {76, 57, 64, 4}; // Captured six-chunk scratch footprint.
        const auto b = app::bind_k0_front_entry(config, symbol, target);
        CHECK(b.descriptor.target.processor() == target.processor());
        CHECK(b.descriptor.wavefront == 64);
        CHECK(b.descriptor.registers.vector == 57);
        CHECK(b.descriptor.registers.accumulator_offset == 64);
    }
    SECTION("A non-wave64 configuration cannot supply the reference entry bindings")
    {
        config.wavefront = 32;
        REQUIRE_THROWS_MATCHES(app::bind_k0_front_entry(config, symbol), std::invalid_argument,
                               Message("unsupported ordinary reduction geometry"));
    }
}

TEST_CASE("K0 route join validates every field against the shared declaration",
          "[isolated-unit][k0-lowering]")
{
    const auto& ordinary = route.fields;
    const auto relative = [](std::string_view name, c::register_name base, unsigned offset) {
        return c::reference_alias{name, c::register_offset{base, offset}};
    };
    const c::kernel_assembly declarations{{
        relative("sgprSizeI", free_sizes, 0), relative("sgprSizeJ", free_sizes, 1),
        relative("sgprSizeK", free_sizes, 2), c::reference_alias{"sgprSizesSum", scalar(27)},
        c::reference_alias{"sgprAddressA", scalar(28, 2)}, c::reference_alias{"sgprAddressB", scalar(30, 2)},
        c::reference_alias{"sgprAddressC", scalar(40, 2)}, c::reference_alias{"sgprAddressD", scalar(38, 2)},
        c::reference_alias{"sgprStridesA", scalar(32, 2)}, c::reference_alias{"sgprStridesB", scalar(34, 2)},
        c::reference_alias{"sgprStridesC", scalar(44, 2)}, c::reference_alias{"sgprStridesD", scalar(42, 2)},
        c::reference_alias{"sgprAlpha", scalar(36)}, c::reference_alias{"sgprBeta", scalar(37)},
    }};
    SECTION("All routes may join if they agree on the relative and absolute aliases")
    {
        REQUIRE_NOTHROW(app::k0_front_detail::check_route_join(declarations, ordinary, ordinary, ordinary));
    }
    SECTION("An external beta in the alpha slot would corrupt the final output path")
    {
        auto external = ordinary;
        external.beta = scalar(36);
        REQUIRE_THROWS_MATCHES(app::k0_front_detail::check_route_join(declarations, ordinary, ordinary, external),
                               std::invalid_argument, Message("K0 route join register disagreement: sgprBeta"));
    }
}

} // namespace
