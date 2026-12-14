// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "generation-request.hpp"
#include "app/k0-front.hpp"
#include "app/k0-grouped-wave-search.hpp"
#include "app/k0-ordinary-output.hpp"
#include "app/k0-reduction.hpp"
#include "app/k0-output-setup.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

namespace {
namespace app = tensilelite::app;
namespace c = tensilelite::codegen;
namespace k = tensilelite::kernel;
using Catch::Matchers::Message;
using c::make_scalar_register_operand;
using c::make_vector_register_operand;
using c::register_count;
using c::register_index;

TEST_CASE("Generation requests identify the solution configuration without generating assembly",
          "[isolated-unit][request]")
{
    SECTION("Supported requests select their declaration ABI and wave size")
    {
        const auto [solution, target, abi, tile_n] =
            GENERATE(table<std::string_view, std::string_view, c::launch_abi, unsigned>({
                {"k0", "gfx950", c::launch_abi::ordinary_offsets, 32},
                {"k1", "gfx950", c::launch_abi::grouped_external, 16},
                {"product-k0", "gfx950", c::launch_abi::ordinary_offsets, 32},
                {"k0-32x16", "gfx950", c::launch_abi::ordinary_offsets, 16},
                {"k0-gfx942", "gfx942", c::launch_abi::ordinary_offsets, 32},
                {"k0-gfx942-nt-d", "gfx942", c::launch_abi::ordinary_offsets, 32},
                {"k0-gfx90a", "gfx90a", c::launch_abi::ordinary_offsets, 32},
            }));
        CAPTURE(solution);
        const auto request = k::standalone_request(solution);
        CHECK(request.solution == solution);
        CHECK(request.target == target);
        CHECK(request.wavefront == 64);
        const auto& config = k::describe(request);
        CHECK(config.arguments == abi);
        CHECK(config.tile[1] == tile_n);
        CHECK(config.wavefront == 64);
    }
    SECTION("Unsupported identity, target or wavefront report the specific contract")
    {
        const auto [request, expected] = GENERATE(table<k::request, std::string_view>({
            {{"unknown", "gfx950", 64}, "unsupported request identifier: unknown"},
            {{"k0", "gfx942", 64}, "unsupported target: expected gfx950"},
            {{"product-k0", "gfx942", 64}, "unsupported target: expected gfx950"},
            {{"k0-gfx942", "gfx950", 64}, "unsupported target: expected gfx942"},
            {{"k0-gfx942", "gfx942:xnack-", 64}, "unsupported target: expected gfx942"},
            {{"k0-gfx942", "gfx942", 32}, "unsupported wavefront: expected 64"},
            {{"k1", "gfx950", 32}, "unsupported wavefront: expected 64"},
        }));
        CAPTURE(request.solution, request.target, request.wavefront);
        REQUIRE_THROWS_MATCHES(k::describe(request), std::invalid_argument, Message(std::string(expected)));
    }
}

TEST_CASE("Ordinary kernel profiles resolve to the captured tile and worker inputs",
          "[isolated-unit][request]")
{
    SECTION("The private binding and the standalone request select the same recipe")
    {
        using id = k::ordinary_profile_id;
        const auto [profile_id, name, tile_n, threads, lds, loop_clocks] =
            GENERATE(table<id, std::string_view, unsigned, unsigned, unsigned, unsigned>({
                {id::product_k0, "product-k0", 32, 256, 12672, 452},
                {id::k0_32x16, "k0-32x16", 16, 128, 7424, 456},
            }));
        CAPTURE(name);
        const auto& profile = k::describe(profile_id);
        CHECK(profile.name == name);
        CHECK(&k::describe({name, "gfx950", 64}) == &profile.configuration);
        CHECK(profile.configuration.tile[0] == 32);
        CHECK(profile.configuration.tile[1] == tile_n);
        CHECK(profile.configuration.depth_u == 32);
        CHECK(profile.configuration.workgroup.threads() == threads);
        CHECK(profile.configuration.lds_bytes == lds);
        CHECK(profile.math_clocks_unrolled_loop == loop_clocks);
        CHECK(profile.configuration.arguments == c::launch_abi::ordinary_offsets);
    }
    SECTION("The controlled gfx942 replays keep cache policy independent of product admission") {
        const auto [name, cache_policy] = GENERATE(table<std::string_view, c::d_store_cache_policy>({
            {"k0-gfx942", c::d_store_cache_policy::temporal},
            {"k0-gfx942-nt-d", c::d_store_cache_policy::non_temporal},
        }));
        CAPTURE(name);
        const auto* profile = k::replay_profile(name);
        REQUIRE(profile);
        CHECK_FALSE(profile->product_id);
        CHECK(profile->d_cache_policy == cache_policy);
        CHECK(profile->configuration.workgroup.threads() == 256);
        CHECK(profile->configuration.lds_bytes == 12672);
        const auto facts = k::detail::k0_worker_facts(profile->configuration, profile->math_clocks_unrolled_loop,
                                                   profile->target);
        CHECK(facts.cu_occupancy == 5);
        CHECK(facts.math_clocks_unrolled_loop == 412);
    }
    SECTION("The gfx90a replay stays outside product admission and has no cycle estimate") {
        const auto* profile = k::replay_profile("k0-gfx90a");
        REQUIRE(profile);
        CHECK_FALSE(profile->product_id);
        CHECK(profile->d_cache_policy == c::d_store_cache_policy::temporal);
        const auto facts = k::detail::k0_worker_facts(profile->configuration, profile->math_clocks_unrolled_loop,
                                                   profile->target);
        CHECK(facts.cu_occupancy == 5);
        CHECK(facts.math_clocks_unrolled_loop == 0);
    }
    SECTION("An unknown profile is rejected instead of falling back to product K0")
    {
        const auto invalid = GENERATE(static_cast<k::ordinary_profile_id>(-1),
                                      static_cast<k::ordinary_profile_id>(2));
        REQUIRE_THROWS_MATCHES(k::describe(invalid), std::invalid_argument,
                               Message("unsupported ordinary kernel profile"));
    }
}

TEST_CASE("Launch argument views expose the ABI's padding and end offset",
          "[isolated-unit][launch-arguments]")
{
    SECTION("The historical and grouped ABIs retain their distinct final fields")
    {
        const auto [abi, count, payload, segment, last_name, last_offset] =
            GENERATE(table<c::launch_abi, std::size_t, unsigned, unsigned, std::string_view, unsigned>({
                {c::launch_abi::ordinary_offsets, 33, 172, 176, "batchOffsetB", 164},
                {c::launch_abi::grouped_external, 29, 140, 144, "activationType", 136},
            }));
        const auto view = k::launch_arguments(abi);
        REQUIRE(view.slots.size() == count);
        CHECK(view.payload_bytes == payload);
        CHECK(view.segment_bytes == segment);
        CHECK(view.segment_alignment == 8);
        CHECK(view.slots.back().argument.name == last_name);
        CHECK(view.slots.back().offset == last_offset);
    }
    SECTION("An unknown ABI cannot be returned as a view of a different ABI")
    {
        REQUIRE_THROWS_MATCHES(k::launch_arguments(static_cast<c::launch_abi>(2)), std::invalid_argument,
                               Message("unsupported argument layout"));
    }
}

TEST_CASE("A configuration must launch one wave for each matrix wave in the tile",
          "[isolated-unit][request]") {
    auto config = app::ordinary_gfx950;
    REQUIRE(c::validate_configuration(config).empty());
    config.workgroup.x = 16; // 128 threads still align to wave64, but only two waves would run.
    CHECK(c::validate_configuration(config) == "matrix wave group");
}

TEST_CASE("Product K0 descriptor accounts for live registers and rounded accumulator placement",
          "[isolated-unit][product-descriptor]")
{
    // 28 is the first aligned scratch register after the reference kernel's v26.
    constexpr auto scratch = make_vector_register_operand(register_index{28}, register_count{25});
    SECTION("The descriptor keeps the caller's legal assembler export")
    {
        const auto descriptor = app::k0_product_descriptor(".K0$replay_7", scratch, 27, 76);
        CHECK(descriptor.symbol == ".K0$replay_7");
        CHECK(descriptor.registers.scalar == 76);
        CHECK(descriptor.registers.vector == 53); // Last live VGPR is v52.
        CHECK(descriptor.registers.accumulator_offset == 56);
        CHECK(descriptor.registers.accumulator_count == 4);
    }
    SECTION("An empty name, leading digit or embedded whitespace is rejected")
    {
        const auto symbol = GENERATE(std::string_view{""}, std::string_view{"0k0"}, std::string_view{"k0 x"});
        CAPTURE(symbol);
        REQUIRE_THROWS_MATCHES(app::k0_product_descriptor(symbol, scratch, 27, 76),
                               std::invalid_argument, Message("invalid product K0 export"));
    }
    SECTION("Scratch cannot cross the live register prefix or use a different bank")
    {
        const auto bad = GENERATE(
            make_vector_register_operand(register_index{24}, register_count{25}),
            make_vector_register_operand(register_index{29}, register_count{25}),
            make_scalar_register_operand(register_index{28}, register_count{25}));
        CAPTURE(bad.first, static_cast<unsigned>(bad.bank));
        REQUIRE_THROWS_MATCHES(app::k0_product_descriptor("k0", bad, 27, 76), std::invalid_argument,
                               Message("product K0 grouped scratch must follow the live VGPR range"));
    }
}

TEST_CASE("Product K0 grouped search fits whole chunks and their temporaries in a register budget",
          "[isolated-unit][product-scratch]")
{
    constexpr unsigned k0_vgpr_budget = 56;
    SECTION("The captured wide, narrow, and gfx942 budgets preserve their different chunk counts")
    {
        const auto [serial, budget, first, count] = GENERATE(table<unsigned, unsigned, unsigned, unsigned>({
            {26, 56, 28, 25},
            {30, 56, 32, 21},
            {26, 88, 28, 29},
        }));
        CAPTURE(serial, budget);
        const auto scratch = app::allocate_k0_wave_search_scratch(
            make_vector_register_operand(register_index{serial}), budget);
        CHECK(scratch.bank == c::operand_bank::vector);
        CHECK(scratch.first == first);
        CHECK(scratch.width == count);
    }
    SECTION("An exact fit admits a whole chunk and every temporary")
    {
        // The aligned window starts at v28. One chunk ends at v36, six end at v56.
        const auto [budget, count] = GENERATE(table<unsigned, unsigned>({{37, 9}, {57, 29}}));
        CAPTURE(budget);
        const auto scratch = app::allocate_k0_wave_search_scratch(
            make_vector_register_operand(register_index{26}), budget);
        CHECK(scratch.first == 28);
        CHECK(scratch.width == count);
        CHECK(scratch.first + scratch.width == budget);
    }
    SECTION("A budget with less than one aligned chunk cannot be used")
    {
        const auto [serial, budget] = GENERATE(table<unsigned, unsigned>({{26, 36}, {44, 56}, {26, 0}}));
        CAPTURE(serial, budget);
        REQUIRE_THROWS_MATCHES(
            app::allocate_k0_wave_search_scratch(make_vector_register_operand(register_index{serial}), budget),
            std::invalid_argument, Message("unsupported grouped search register window"));
    }
    SECTION("A larger hardware budget cannot address registers beyond the operand encoder")
    {
        constexpr unsigned hardware_budget = 140;
        // The operand encoder ends at v127 even when the hardware budget allows more.
        const auto scratch = app::allocate_k0_wave_search_scratch(
            make_vector_register_operand(register_index{115}), hardware_budget);
        CHECK(scratch.first == 116);
        CHECK(scratch.width == 9);
        REQUIRE_THROWS_MATCHES(
            app::allocate_k0_wave_search_scratch(make_vector_register_operand(register_index{123}), hardware_budget),
            std::invalid_argument, Message("unsupported grouped search register window"));
    }
    SECTION("The serial binding occupies exactly one vector register")
    {
        const auto reg = GENERATE(make_scalar_register_operand(register_index{26}),
            make_vector_register_operand(register_index{26}, register_count{2}));
        REQUIRE_THROWS_MATCHES(app::allocate_k0_wave_search_scratch(reg, k0_vgpr_budget), std::invalid_argument,
                               Message("grouped search serial register"));
    }
}

TEST_CASE("K0 inline routing rebases optional pointer-array offsets past the launch header",
          "[isolated-unit][ordinary-route]")
{
    // The K0 ABI begins in s24, immediately after the four dword header.
    constexpr auto entry = [] {
        c::kernel_entry_bindings value{};
        value.argument_base = {"sgprKernArgAddress", make_scalar_register_operand(register_index{0}, register_count{2})};
        value.inline_payload = make_scalar_register_operand(register_index{24}, register_count{22});
        return value;
    }();
    SECTION("Inline and pointer array routes agree on the live address and dimension registers")
    {
        const auto form = GENERATE(c::argument_form::inline_arguments, c::argument_form::pointer_array);
        const auto route = app::k0_ordinary_routed_arguments(entry, form);
        CHECK(route.fields.m.first == 24);
        CHECK(route.fields.k.first == 27);
        CHECK(route.fields.a.first == 28);
        CHECK(route.fields.a.width == 2);
        CHECK(route.fields.d.first == 38);
        CHECK(route.fields.c.first == 40);
        CHECK(route.fields.stride_c.first == 44);
        if (form == c::argument_form::pointer_array) {
            REQUIRE(route.pointer_array_offsets);
            // From the pinned ABI: offsets D, C, A and B are bytes 140, 148,
            // 156 and 164 in the launch segment, after a 16-byte header.
            CHECK(route.pointer_array_offsets->d.offset == 124);
            CHECK(route.pointer_array_offsets->c.offset == 132);
            CHECK(route.pointer_array_offsets->a.offset == 140);
            CHECK(route.pointer_array_offsets->b.offset == 148);
        } else {
            CHECK_FALSE(route.pointer_array_offsets);
        }
    }
    SECTION("A grouped form must go through record selection instead")
    {
        REQUIRE_THROWS_MATCHES(app::k0_ordinary_routed_arguments(entry, c::argument_form::grouped_packed),
                               std::invalid_argument, Message("expected an ordinary launch argument form"));
    }
}

TEST_CASE("K0 batch policy distinguishes historical and product flag encodings",
          "[isolated-unit][batch-policy]")
{
    c::kernel_entry_bindings entry{};
    entry.workgroups = {"sgprWorkGroup", make_scalar_register_operand(register_index{2}, register_count{3})};
    const auto [profile, split, arg_type] = GENERATE(
        table<app::k0_source_profile, c::split_argument_encoding, c::argument_type_bit_layout>({
            {app::k0_source_profile::historical, c::split_argument_encoding::version2, c::argument_type_bit_layout::tdm_wave_id},
            {app::k0_source_profile::product, c::split_argument_encoding::version3, c::argument_type_bit_layout::internal_flags},
        }));
    const auto inputs = profile == app::k0_source_profile::historical
                      ? app::k0_batch_inputs(entry) : app::k0_batch_inputs(entry, profile);
    CHECK(inputs.store_init_split_encoding == split);
    CHECK(inputs.argument_type_bits == arg_type);
    CHECK(inputs.batch_index.range.first == 4);
    CHECK(inputs.buffer_oob.value == 0xfffff000);
}

TEST_CASE("K0 worker facts report a resource-limited occupancy and fixed scheduling facts",
          "[isolated-unit][worker-facts]")
{
    auto config = app::ordinary_gfx950;
    SECTION("The captured resource budget reaches the wave64 occupancy cap")
    {
        const auto facts = k::detail::k0_worker_facts(config, 452);
        CHECK(facts.cu_occupancy == 8);
        CHECK(facts.prefetch_global_read == 2);
        CHECK(facts.math_clocks_unrolled_loop == 452);
        CHECK(facts.loop_iters == 2);
        CHECK(facts.macro_tile == std::array{32u, 32u, 32u});
        CHECK(facts.threads == 256);
    }
    SECTION("Padding before the accumulators lowers the VGPR-limited occupancy")
    {
        // The accumulators end at register 68, so eight wavefront allocations no longer fit.
        config.registers.accumulator_offset = 64;
        const auto facts = k::detail::k0_worker_facts(config, 450);
        CHECK(facts.cu_occupancy == 7);
        CHECK(facts.math_clocks_unrolled_loop == 450);
    }
}

TEST_CASE("K0 reduction uses the accumulator pool declared at entry",
          "[isolated-unit][k0-reduction-binding]")
{
    const auto allocation = app::allocate_k0_reduction_accumulators();
    // K0's captured reduction writes a[0:3], including the last live accumulator.
    CHECK(allocation.first == 0);
    CHECK(allocation.width == 4);
}

TEST_CASE("K0 output handoff preserves distinct C and D strides and the selected tile",
          "[isolated-unit][k0-output-binding]")
{
    c::routed_arguments route{};
    route.fields.alpha = make_scalar_register_operand(register_index{36});
    route.fields.beta = make_scalar_register_operand(register_index{37});
    route.fields.stride_c = make_scalar_register_operand(register_index{44}, register_count{2});
    route.fields.stride_d = make_scalar_register_operand(register_index{42}, register_count{2});
    app::k0_split_traversal traversal{};
    traversal.partition.mapped.x = {"sgprWorkGroup0", make_scalar_register_operand(register_index{2})};
    traversal.partition.mapped.y = {"sgprWorkGroup1", make_scalar_register_operand(register_index{3})};
    app::k0_output_setup setup{};
    setup.tile = {32, 16};
    setup.ordinary_staging.lds.bias = 128;
    setup.ordinary_staging.lds.scale = 640;

    const auto inputs = app::k0_output_variant_inputs(route, traversal, setup);
    CHECK(inputs.tile == std::array{32u, 16u});
    CHECK(inputs.stride_c_n.range.first == 44);
    CHECK(inputs.stride_c_n.range.width == 1);
    CHECK(inputs.stride_d_n.range.first == 42);
    CHECK(inputs.stride_d_n.range.width == 1);
    CHECK(inputs.alpha_pair.range.first == 36);
    CHECK(inputs.alpha_pair.range.width == 2);
    CHECK(inputs.beta.range.first == 37);
    CHECK(inputs.bias_lds == 128);
    CHECK(inputs.scale_lds == 640);
}

TEST_CASE("K0 source records half-open byte ranges and rejects empty recorded regions",
          "[isolated-unit][source-regions]")
{
    std::ostringstream out;
    out << "// prefix\n";
    std::vector<app::k0_region> regions;
    app::k0_source source(out, &regions);
    const auto emit = [](std::ostream& stream) { stream << "start:\n"; };
    SECTION("A region starts after existing text and ends after its emitted bytes")
    {
        source.write("TL-14d", "start", emit);
        source.append("TL-14d", "next", {{c::reference_label{"next"}}});
        REQUIRE(regions.size() == 2);
        CHECK(regions[0].name == "start");
        CHECK(regions[0].owner == "TL-14d");
        CHECK(regions[0].begin == 10);
        CHECK(regions[0].end == 17);
        CHECK(regions[1].begin == 17);
        CHECK(regions[1].end == 23);
        CHECK(out.str() == "// prefix\nstart:\nnext:\n");
    }
    SECTION("A zero-byte emitter cannot add a span")
    {
        REQUIRE_THROWS_MATCHES(source.write("TL-14d", "empty", [](std::ostream&) {}),
                               std::runtime_error, Message("K0 region produced no assembly: empty"));
        CHECK(regions.empty());
        CHECK(out.str() == "// prefix\n");
    }
    SECTION("An emitter without a region recorder still writes its text")
    {
        app::k0_source unrecorded(out, nullptr);
        unrecorded.write("TL-14d", "start", emit);
        CHECK(out.str() == "// prefix\nstart:\n");
    }
}

TEST_CASE("K0 route join distinguishes missing declarations from register disagreement",
          "[isolated-unit][route-join]")
{
    // Ordinary and grouped routes must all preserve the same physical M register.
    const auto m = make_scalar_register_operand(register_index{24});
    c::routed_argument_fields ordinary{};
    ordinary.m = m;
    auto packed = ordinary;
    auto external = ordinary;
    const c::kernel_assembly direct{{c::reference_alias{"sgprSizeI", m}}};
    SECTION("Direct and base-plus-offset declarations resolve to the same physical register")
    {
        const auto base = make_scalar_register_operand(register_index{23}, register_count{2});
        const c::kernel_assembly relative{{
            c::reference_alias{"sgprSizeI", c::register_offset{{"sgprSizesFree", base}, 1}},
        }};
        REQUIRE_NOTHROW(app::k0_front_detail::check_alias(direct, {"sgprSizeI", m}));
        REQUIRE_NOTHROW(app::k0_front_detail::check_alias(relative, {"sgprSizeI", m}));
    }
    SECTION("Even identical register indices cannot join across banks or widths")
    {
        const auto bad = GENERATE(
            make_vector_register_operand(register_index{24}),
            make_scalar_register_operand(register_index{24}, register_count{2}),
            make_scalar_register_operand(register_index{25}));
        CAPTURE(bad.first, bad.width, static_cast<unsigned>(bad.bank));
        packed.m = bad;
        REQUIRE_THROWS_MATCHES(app::k0_front_detail::check_route_join(direct, ordinary, packed, external),
                               std::invalid_argument, Message("K0 route join register disagreement: sgprSizeI"));
        packed.m = m;
        external.m = bad;
        REQUIRE_THROWS_MATCHES(app::k0_front_detail::check_route_join(direct, ordinary, packed, external),
                               std::invalid_argument, Message("K0 route join register disagreement: sgprSizeI"));
    }
    SECTION("A declaration with an integer value cannot stand in for a register")
    {
        const c::kernel_assembly invalid{{c::reference_alias{"sgprSizeI", c::reference_integer{24}}}};
        REQUIRE_THROWS_MATCHES(app::k0_front_detail::check_route_join(invalid, ordinary, packed, external),
                               std::invalid_argument, Message("K0 declaration does not match binding: sgprSizeI"));
    }
    SECTION("A matching-looking different declaration does not supply the required binding")
    {
        REQUIRE_THROWS_MATCHES(app::k0_front_detail::check_alias(direct, {"sgprSizeJ", m}),
                               std::invalid_argument, Message("K0 declaration missing binding: sgprSizeJ"));
    }
}
} // namespace
